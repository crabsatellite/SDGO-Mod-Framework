#include "pipeline.h"
#include "world_device.h"
#include <algorithm>
#include <array>
#include <iterator>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sdgo::graphics;
namespace {
void Require(bool status,const char* label) { if(!status)throw std::runtime_error(label); }
struct TestRenderer { DWORD guard0=17,guard1=31; IDirect3DDevice9* device{}; };
static_assert(offsetof(TestRenderer,device)==8);
World* capture=nullptr;
HRESULT Record(IDirect3DDevice9* d,const DrawCall& call) {capture->Record(call);return call.Draw(d);}
struct Vertex { float x,y,z,nx,ny,nz,u,v; };
D3DMATRIX Identity() {
    D3DMATRIX m{};
    for(int i=0;i<4;i++)m.m[i][i]=1;
    return m;
}
}
int wmain(int argc,wchar_t** argv) {
    try {
        Require(argc==2,"expected shader directory");
        auto window=CreateWindowExW(0,L"STATIC",L"Lighting test",WS_OVERLAPPED,0,0,960,540,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        Require(window!=nullptr,"hidden window");
        Com<IDirect3D9> api;api.Attach(Direct3DCreate9(D3D_SDK_VERSION));
        Require(!!api,"Direct3D 9");
        Com<IDirect3DDevice9> d;
        D3DPRESENT_PARAMETERS pp{};
        pp.Windowed=TRUE;pp.hDeviceWindow=window;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;
        pp.BackBufferWidth=960;pp.BackBufferHeight=540;pp.BackBufferFormat=D3DFMT_X8R8G8B8;
        pp.EnableAutoDepthStencil=TRUE;pp.AutoDepthStencilFormat=D3DFMT_D24S8;
        Require(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&d)),"device");
        const auto compiler=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        Require(compiler!=nullptr,"shader compiler");
        World world;
        Require(world.Create(d.Get(),compiler,argv[1],960,540,[](auto msg){std::cout<<msg<<'\n';}),"world buffers");
        capture=&world;
        WorldDevice facade;
        TestRenderer renderer;
        renderer.device=d.Get();
        Com<IDirect3DVertexBuffer9> vb;
        Com<IDirect3DIndexBuffer9> ib;
        const Vertex vertices[]={{-80,0,0,0,0,-1,0,0},{80,0,0,0,0,-1,1,0},
                                 {-80,65,0,0,0,-1,0,1},{80,65,0,0,0,-1,1,1}};
        const WORD indices[]={0,1,2,2,1,3};
        Require(SUCCEEDED(d->CreateVertexBuffer(sizeof(vertices),0,0,D3DPOOL_MANAGED,&vb,nullptr)),"vertex resource");
        Require(SUCCEEDED(d->CreateIndexBuffer(sizeof(indices),0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr)),"index resource");
        void* mem=nullptr;
        Require(SUCCEEDED(vb->Lock(0,0,&mem,0)),"vertex lock");
        std::memcpy(mem,vertices,sizeof(vertices));vb->Unlock();
        Require(SUCCEEDED(ib->Lock(0,0,&mem,0)),"index lock");
        std::memcpy(mem,indices,sizeof(indices));ib->Unlock();
        WorldFrame f;f.sun[0]=.36f;f.sun[1]=.72f;f.sun[2]=.59f;
        f.view=Identity();f.view._42=-40;
        f.projection._11=.88f;f.projection._22=1.53f;
        f.projection._33=1.001f;f.projection._34=1;f.projection._43=-1.001f;
        std::vector<Water> water{{0,0,300,300,285,0,1}};
        std::vector<SceneLight> lamps{{{0,40,175},150,{1,.48f,.23f},1}};
        f.water=&water;f.lamps=&lamps;f.rain=1;
        Com<IDirect3DSurface9> back,depth;
        d->GetRenderTarget(0,&back);d->GetDepthStencilSurface(&depth);
        for(bool space:{false,true}) {
            world.Begin();f.space=space;
            Require(facade.Begin(&renderer,d.Get(),Record),"acquire");
            Require(!facade.Begin(&renderer,d.Get(),Record),"no nested device");
            auto r=renderer.device;
            Require(SUCCEEDED(r->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0)),"clear");
            Require(SUCCEEDED(r->BeginScene()),"begin");
            auto model=Identity();model._43=250;model._23=.9f;
            r->SetTransform(D3DTS_VIEW,&f.view);r->SetTransform(D3DTS_PROJECTION,&f.projection);
            r->SetTransform(D3DTS_WORLD,&model);
            r->SetVertexShader(nullptr);r->SetPixelShader(nullptr);
            r->SetRenderState(D3DRS_ZENABLE,TRUE);r->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
            r->SetRenderState(D3DRS_LIGHTING,FALSE);r->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
            r->SetTexture(0,nullptr);
            r->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1);
            r->SetStreamSource(0,vb.Get(),0,sizeof(Vertex));r->SetIndices(ib.Get());
            Require(SUCCEEDED(r->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2)),"mesh");
            r->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);r->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
            r->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);r->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
            Require(SUCCEEDED(r->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2)),"thruster");
            facade.End();Require(renderer.device==d.Get()&&renderer.guard0==17&&renderer.guard1==31,"native device restored");
            world.Render(f);
            d->SetDepthStencilSurface(nullptr);
            d->SetRenderTarget(0,back.Get());d->SetDepthStencilSurface(depth.Get());
            Require(SUCCEEDED(d->EndScene()),"end");
            world.Finish();
            auto s=world.Stats(true);
            Require(s.meshes==1 && s.effects==1 && s.nearLights==2 && s.shadowDraws==1,"emission classification");
            Require(s.surfaceSamples>10 && s.shadowSamples>0,"material or shadow target empty");
            Require(space?!s.shelterDraws:(s.shelterDraws==1 && s.shelterSamples>0),"precipitation occluder");
            if(space) Require(!s.waterPlanes && !s.mirrorDraws && !s.mirrorSamples,"orbital reflection leak");
            else Require(s.waterSamples>0 && s.mirrorSamples>0 && s.mirrorDraws==1,"missing pool or mirrored object");
            std::cout<<"material "<<s.surfaceSamples<<" shadow "<<s.shadowSamples<<" water "<<s.waterSamples<<" reflected "<<s.mirrorSamples<<'\n';
        }
        // Map props often store one constant normal for every wall and road.
        // A vertical quad that claims to face up must be lit as a wall. A
        // see-through building in front of the camera casts a shadow but
        // must not become a solid surface.
        Com<IDirect3DVertexBuffer9> flat;
        std::array<Vertex,4> wrong{};std::copy(std::begin(vertices),std::end(vertices),wrong.begin());
        for(auto& v:wrong){v.nx=0;v.ny=1;v.nz=0;}
        Require(SUCCEEDED(d->CreateVertexBuffer(sizeof(vertices),0,0,D3DPOOL_MANAGED,&flat,nullptr)),"constant normal resource");
        Require(SUCCEEDED(flat->Lock(0,0,&mem,0)),"constant normal lock");
        std::memcpy(mem,wrong.data(),sizeof(vertices));flat->Unlock();
        f.space=false;
        for(const bool faded:{false,true}) {
            world.Begin();
            Require(facade.Begin(&renderer,d.Get(),Record),"acquire prop");
            auto r=renderer.device;
            r->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0);
            Require(SUCCEEDED(r->BeginScene()),"begin prop");
            auto model=Identity();model._43=250;
            r->SetTransform(D3DTS_VIEW,&f.view);r->SetTransform(D3DTS_PROJECTION,&f.projection);
            r->SetTransform(D3DTS_WORLD,&model);
            r->SetVertexShader(nullptr);r->SetPixelShader(nullptr);
            r->SetRenderState(D3DRS_ZENABLE,TRUE);r->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
            r->SetRenderState(D3DRS_ALPHABLENDENABLE,faded);
            r->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);r->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
            D3DMATERIAL9 paint{};paint.Diffuse={1,1,1,faded?.4f:1.f};r->SetMaterial(&paint);
            r->SetTexture(0,nullptr);
            r->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1);
            r->SetStreamSource(0,flat.Get(),0,sizeof(Vertex));r->SetIndices(ib.Get());
            Require(SUCCEEDED(r->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2)),"prop mesh");
            facade.End();world.Render(f);
            const auto s=world.Stats(true);
            Require(s.shadowSamples>0,"prop shadow missing");
            Require(faded?s.surfaceSamples==0:s.surfaceSamples>10,"see-through building entered the surface buffer");
            if(!faded) {
                world.Bind();
                Com<IDirect3DBaseTexture9> bound;Com<IDirect3DTexture9> normals;
                Com<IDirect3DSurface9> surface,copy;D3DSURFACE_DESC info{};D3DLOCKED_RECT lock{};
                d->GetTexture(5,&bound);
                Require(bound && SUCCEEDED(bound.As(&normals)) && SUCCEEDED(normals->GetSurfaceLevel(0,&surface)),"normal target");
                surface->GetDesc(&info);
                Require(SUCCEEDED(d->CreateOffscreenPlainSurface(info.Width,info.Height,info.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) &&
                    SUCCEEDED(d->GetRenderTargetData(surface.Get(),copy.Get())) &&
                    SUCCEEDED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)),"normal readback");
                const auto* px=reinterpret_cast<const WORD*>(static_cast<const BYTE*>(lock.pBits)+lock.Pitch*(info.Height/2))+info.Width/2*4;
                // Half floats: magnitude above .97 along the view axis, almost none upwards.
                const bool facing=(px[2]&0x7fff)>0x3bc0 && (px[1]&0x7fff)<0x3000;
                copy->UnlockRect();
                Require(facing,"constant prop normal was not repaired");
            }
            d->SetDepthStencilSurface(nullptr);
            d->SetRenderTarget(0,back.Get());d->SetDepthStencilSurface(depth.Get());
            Require(SUCCEEDED(d->EndScene()),"end prop");
            world.Finish();
        }
        for(DWORD i=0;i<16;++i)d->SetTexture(i,nullptr);
        d->SetStreamSource(0,nullptr,0,0);flat.Reset();
        std::cout<<"prop normals repaired, see-through props kept out\n";
        back.Reset();depth.Reset();world.Reset();vb.Reset();ib.Reset();
        Require(SUCCEEDED(d->Reset(&pp)),"release before reset");
        d.Reset();api.Reset();FreeLibrary(compiler);DestroyWindow(window);
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    return 0;
}
