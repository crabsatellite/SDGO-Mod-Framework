#include "pipeline.h"
#include "world_device.h"
#include "materials.h"
#include "lights.h"
#include <DirectXPackedVector.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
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
        Require(argc>=2&&argc<=5,"expected shader directory");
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
        WorldFrame f;f.dt=.016f;f.sun[0]=.36f;f.sun[1]=.72f;f.sun[2]=.59f;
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
        // A faded building is drawn without depth. It keeps its shadow when it
        // stood there before, and an unknown see-through plate gets none.
        // What the camera does not see casts a shadow but has no surface.
        float front=0;  // see-through layers marked in the middle of the plate
        float shade=0;  // how much of the plate's middle the sun sees covered
        auto single=[&](bool solid,float x,bool offscreen,float yaw,float alpha=1) {
            world.Begin();
            auto view=f.view;
            const float c=std::cos(yaw),s=std::sin(yaw);
            view._11=c;view._31=-s;view._13=s;view._33=c;
            auto frame=f;frame.view=view;frame.water=nullptr;frame.rain=0;
            d->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0);
            Require(SUCCEEDED(d->BeginScene()),"begin caster");
            auto model=Identity();model._41=x;model._43=250;
            d->SetTransform(D3DTS_VIEW,&view);d->SetTransform(D3DTS_PROJECTION,&f.projection);d->SetTransform(D3DTS_WORLD,&model);
            d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);
            d->SetRenderState(D3DRS_ZENABLE,TRUE);d->SetRenderState(D3DRS_ZWRITEENABLE,solid);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE,!solid || alpha<1);
            d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
            D3DMATERIAL9 paint{};paint.Diffuse={1,1,1,solid?alpha:.4f};d->SetMaterial(&paint);
            d->SetTexture(0,nullptr);d->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1);
            d->SetStreamSource(0,flat.Get(),0,sizeof(Vertex));d->SetIndices(ib.Get());
            auto call=DrawCall::Make(D3DPT_TRIANGLELIST,0,0,4,0,2);call.offscreen=offscreen;
            world.Record(call);world.Render(frame);
            auto stats=world.Stats(true);
            // The depth the sun sees through the middle of the plate.
            world.Bind();
            float depth0=1,m[16]{};
            Com<IDirect3DBaseTexture9> bound;Com<IDirect3DTexture9> atlas;
            Com<IDirect3DSurface9> surface,copy;D3DSURFACE_DESC info{};D3DLOCKED_RECT lock{};
            d->GetPixelShaderConstantF(32,m,4);d->GetTexture(7,&bound);
            Require(bound && SUCCEEDED(bound.As(&atlas)) && SUCCEEDED(atlas->GetSurfaceLevel(0,&surface)),"shadow maps");
            surface->GetDesc(&info);Require(info.Width==info.Height*2,"two shadow maps");
            const float wx=x,wy=30,wz=250;
            const float p[]={wx*view._11+wy*view._21+wz*view._31+view._41,wx*view._12+wy*view._22+wz*view._32+view._42,
                             wx*view._13+wy*view._23+wz*view._33+view._43,1};
            float q[3]{};for(int i=0;i<3;++i)for(int k=0;k<4;++k)q[i]+=p[k]*m[k*4+i];
            Require(std::abs(q[0])<.9f && std::abs(q[1])<.9f,"caster outside the near map");
            Require(SUCCEEDED(d->CreateOffscreenPlainSurface(info.Width,info.Height,info.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) &&
                SUCCEEDED(d->GetRenderTargetData(surface.Get(),copy.Get())) && SUCCEEDED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)),"shadow readback");
            const int px=int((.5f+.5f*q[0])*info.Height),py=int((.5f-.5f*q[1])*info.Height);
            depth0=reinterpret_cast<const float*>(static_cast<const BYTE*>(lock.pBits)+py*lock.Pitch)[px];
            shade=0;
            for(int y=-4;y<4;++y)for(int k=-4;k<4;++k)
                shade+=std::abs(reinterpret_cast<const float*>(static_cast<const BYTE*>(lock.pBits)+(py+y)*lock.Pitch)[px+k]-q[2])<.01f?1/64.f:0;
            copy->UnlockRect();
            {
                Com<IDirect3DBaseTexture9> base;Com<IDirect3DTexture9> paint;Com<IDirect3DSurface9> top,image;D3DSURFACE_DESC size{};D3DLOCKED_RECT view2{};
                d->GetTexture(6,&base);Require(base && SUCCEEDED(base.As(&paint)) && SUCCEEDED(paint->GetSurfaceLevel(0,&top)),"surface colours");
                top->GetDesc(&size);
                Require(SUCCEEDED(d->CreateOffscreenPlainSurface(size.Width,size.Height,size.Format,D3DPOOL_SYSTEMMEM,&image,nullptr)) &&
                    SUCCEEDED(d->GetRenderTargetData(top.Get(),image.Get())) && SUCCEEDED(image->LockRect(&view2,nullptr,D3DLOCK_READONLY)),"surface readback");
                front=0;
                for(UINT y=0;y<size.Height;++y)for(UINT i=0;i<size.Width;++i)
                    front=std::max(front,DirectX::PackedVector::XMConvertHalfToFloat(reinterpret_cast<const WORD*>(static_cast<const BYTE*>(view2.pBits)+y*view2.Pitch)[i*4+3]));
                image->UnlockRect();
            }
            const bool covered=std::abs(depth0-q[2])<.002f;
            d->SetDepthStencilSurface(nullptr);d->SetRenderTarget(0,back.Get());d->SetDepthStencilSurface(depth.Get());
            for(DWORD i=0;i<16;++i)d->SetTexture(i,nullptr);
            Require(SUCCEEDED(d->EndScene()),"end caster");world.Finish();
            return std::pair{covered,stats};
        };
        Require(!single(false,700,false,0).first,"an unknown transparent plate cast a shadow");
        for(int i=0;i<62;++i)Require(single(true,0,false,0).first,"solid building lost its shadow");
        {
            const auto [covered,stats]=single(false,0,false,0);
            Require(covered && stats.faded==1 && stats.surfaceSamples==0,"faded building lost its shadow");
        }
        // Effects carry invisible plates, and units fade in and out.
        for(DWORD stage=0;stage<1;++stage) {
            d->SetTextureStageState(stage,D3DTSS_ALPHAOP,D3DTOP_MODULATE);
            d->SetTextureStageState(stage,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);d->SetTextureStageState(stage,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
        }
        single(true,500,false,0,0);Require(shade==0,"an invisible plate cast a shadow");
        single(true,500,false,0,.25f);const float faint=shade;
        single(true,500,false,0,.75f);const float strong=shade;
        std::cout<<"fading shadow "<<faint<<' '<<strong<<"\n";
        Require(faint>.1f && faint<.4f && strong>.6f && strong<.9f,"a fading shape's shadow must fade with it");
        single(true,0,false,0,.25f);Require(front>3,"a see-through shape was not marked");
        single(true,0,false,0,.75f);Require(front<2,"a mostly solid shape was taken for see-through");
        single(true,500,false,0);Require(shade>.98f,"a solid plate lost its shadow");
        single(true,0,false,0,.25f);Require(shade>.98f,"a building the camera looks through lost its shadow");
        for(const float yaw:{0.f,.7f,1.6f,3.1f,4.4f}) {
            const auto [covered,stats]=single(true,300,true,yaw);
            Require(covered && stats.offscreen==1 && stats.surfaceSamples==0 && !stats.materialDraws,"shadow depends on the view direction");
        }
        for(DWORD i=0;i<16;++i)d->SetTexture(i,nullptr);
        d->SetStreamSource(0,nullptr,0,0);flat.Reset();
        std::cout<<"prop normals repaired, see-through props kept out, shadows independent of the view\n";
        {
            LightTracker lights{{60,.05f,.05f,.28f}};
            auto level=[&]{return lights.Tracks().empty()?0.f:lights.Tracks()[0].level;};
            const std::vector<SceneLight> flash{{{0,0,0},100,{1,.5f,.2f},.2f}},moved{{{30,0,0},100,{1,.5f,.2f},.2f}};
            lights.Update(flash,.016f);Require(level()>0 && level()<.5f,"flash starts at full power");
            for(int i=0;i<5;++i)lights.Update(i&1?flash:moved,.016f);
            Require(lights.Tracks().size()==1 && level()==1,"moving flash lost its identity");
            float last=level();
            for(int i=0;i<40;++i){lights.Update({},.016f);Require(last-level()<.08f,"flash ended at once");last=level();}
            Require(lights.Tracks().empty(),"flash never ended");
            Steady<int> hour;const auto same=[](int a,int b){return a==b;};
            hour.Update(1,0,.6f,same);
            for(int i=0;i<200;++i)Require(hour.Update(i%7?1:2,.016f,.6f,same)==1,"a single frame changed the hour");
            int frames=0;while(hour.Update(2,.016f,.6f,same)!=2)++frames;
            Require(frames>30 && frames<45,"a lasting change must be accepted");
        }
        // A material pack refines one picture by content. The relief must bend
        // the normals, the reference must keep the original colour, and the
        // files must load without a visible stall or a device-loss leak.
        {
            namespace fs=std::filesystem;
            const auto root=fs::temp_directory_path()/("sdgo-materials-"+std::to_string(GetCurrentProcessId()));
            Com<IDirect3DTexture9> picture;
            Require(SUCCEEDED(d->CreateTexture(64,64,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&picture,nullptr)),"picture");
            D3DLOCKED_RECT px{};
            Require(SUCCEEDED(picture->LockRect(0,&px,nullptr,0)),"picture lock");
            for(int y=0;y<64;++y)for(int x=0;x<64;++x)reinterpret_cast<DWORD*>(static_cast<BYTE*>(px.pBits)+y*px.Pitch)[x]=argc==5?0xffc8c8c8:0xff808080;
            const auto key=FingerprintPixels(64,64,D3DFMT_A8R8G8B8,static_cast<BYTE*>(px.pBits),UINT(px.Pitch));
            picture->UnlockRect(0);
            auto save=[&](const char* kind,DWORD code,std::vector<BYTE> block) {
                std::vector<BYTE> file(128);DWORD h[32]{};
                h[0]=0x20534444;h[1]=124;h[2]=0x1007;h[3]=h[4]=16;h[7]=1;h[19]=32;h[20]=4;h[21]=code;h[27]=0x1000;
                std::memcpy(file.data(),h,128);
                for(int i=0;i<16;++i)file.insert(file.end(),block.begin(),block.end());
                char name[64];sprintf_s(name,"%016llx.%s.dds",static_cast<unsigned long long>(key),kind);
                fs::create_directories(root/"pack");
                std::ofstream(root/"pack"/name,std::ios::binary).write(reinterpret_cast<char*>(file.data()),std::streamsize(file.size()));
                return file;
            };
            // Pure red paint; normal x=+.6 (alpha 204), y=0, roughness 1/2, metal 1.
            if(argc!=5)save("color",D3DFMT_DXT1,{0x00,0xf8,0x00,0xf8,0,0,0,0});
            const auto file=save("surface",D3DFMT_DXT5,{BYTE(argc==5?128:204),BYTE(argc==5?128:204),0,0,0,0,0,0, 0x1f,0x84,0x1f,0x84,0,0,0,0});
            DdsImage image;
            Require(ParseDds(file.data(),file.size(),image) && image.width==16 && image.levels==1,"valid material");
            Require(!ParseDds(file.data(),file.size()-1,image) && !ParseDds(file.data(),100,image),"truncated material");
            auto broken=file;broken[84]='X';Require(!ParseDds(broken.data(),broken.size(),image),"unknown material layout");
            MaterialOptions options;options.enabled=true;options.root=root;
            World rich;
            Require(rich.Create(d.Get(),compiler,argv[1],960,540,[](auto msg){std::cout<<msg<<'\n';},options),"refined world");
            capture=&rich;f.space=false;f.water=nullptr;f.lamps=nullptr;
            auto sample=[&](IDirect3DTexture9* texture) {
                Com<IDirect3DSurface9> surface,copy;D3DSURFACE_DESC info{};D3DLOCKED_RECT lock{};
                Require(texture && SUCCEEDED(texture->GetSurfaceLevel(0,&surface)),"target");surface->GetDesc(&info);
                Require(SUCCEEDED(d->CreateOffscreenPlainSurface(info.Width,info.Height,info.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) &&
                    SUCCEEDED(d->GetRenderTargetData(surface.Get(),copy.Get())) && SUCCEEDED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)),"target readback");
                std::array<float,4> v{};
                const auto* row=reinterpret_cast<const WORD*>(static_cast<const BYTE*>(lock.pBits)+lock.Pitch*(info.Height/2))+info.Width/2*4;
                for(int i=0;i<4;++i){const int e=(row[i]>>10)&31;v[i]=(row[i]&0x8000?-1.f:1.f)*(e?std::ldexp(1.f+(row[i]&1023)/1024.f,e-15):0.f);}
                copy->UnlockRect();return v;
            };
            std::array<float,4> before{},after{},paint{},stock{};
            for(int frame=0;frame<200;++frame) {
                rich.Begin();
                Require(facade.Begin(&renderer,d.Get(),Record),"acquire refined");
                auto r=renderer.device;
                r->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0);
                Require(SUCCEEDED(r->BeginScene()),"begin refined");
                auto model=Identity();model._43=250;
                r->SetTransform(D3DTS_VIEW,&f.view);r->SetTransform(D3DTS_PROJECTION,&f.projection);r->SetTransform(D3DTS_WORLD,&model);
                r->SetVertexShader(nullptr);r->SetPixelShader(nullptr);
                r->SetRenderState(D3DRS_ZENABLE,TRUE);r->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
                r->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
                D3DMATERIAL9 white{};white.Diffuse={1,1,1,1};r->SetMaterial(&white);
                r->SetTexture(0,picture.Get());
                r->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1);
                r->SetStreamSource(0,vb.Get(),0,sizeof(Vertex));r->SetIndices(ib.Get());
                Require(SUCCEEDED(r->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2)),"refined mesh");
                facade.End();rich.Render(f);rich.Bind();
                const bool ready=rich.Stats(false).refined>0;
                if(!frame || ready) {
                    Com<IDirect3DBaseTexture9> bound;Com<IDirect3DTexture9> t;
                    d->GetTexture(5,&bound);bound.As(&t);(ready?after:before)=sample(t.Get());
                    d->GetTexture(6,&bound);bound.As(&t);paint=sample(t.Get());stock=sample(rich.Reference());
                }
                d->SetDepthStencilSurface(nullptr);d->SetRenderTarget(0,back.Get());d->SetDepthStencilSurface(depth.Get());
                for(DWORD i=0;i<16;++i)d->SetTexture(i,nullptr);
                Require(SUCCEEDED(d->EndScene()),"end refined");rich.Finish();
                if(ready)break;
                Sleep(2);
            }
            std::cout<<"normal "<<before[0]<<','<<before[1]<<','<<before[2]<<" -> "<<after[0]<<','<<after[1]<<','<<after[2]
                <<" paint "<<paint[0]<<','<<paint[1]<<" gloss "<<paint[3]<<" stock "<<stock[0]<<','<<stock[1]<<" metal "<<stock[3]<<'\n';
            Require(argc==5||std::abs(before[0])<.3f && after[0]>before[0]+.35f,"relief did not follow the picture's own axis");
            Require(argc==5||paint[0]>.8f && paint[1]<.1f,"refined colour missing");
            Require(argc==5||std::abs(stock[0]-.5f)<.02f && std::abs(stock[1]-.5f)<.02f && stock[3]>.9f,"original colour lost");
            const auto usage=rich.Stats(true);
            Require(usage.materialsReady==1,"resident material count");
            // Five kinds of blow on one armour plate. They must carve it, keep
            // glowing for a while, and leave a plate that is not a unit alone.
            {
                UnitDamage unit;
                Part plate;plate.node=3;plate.low={-80,0,-1};plate.high={80,65,1};
                plate.world={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,250,1};
                unit.Health(1000,1000);
                const Point3 forward{0,0,1};
                unit.Add({WoundKind::Slash,{-62,14,250},{-18,50,250},forward,3.f},{plate},1);
                unit.Add({WoundKind::Melt,{5,48,250},{5,48,250},forward,5.f},{plate},1);
                unit.Add({WoundKind::Blast,{22,22,250},{22,22,250},forward,12.f},{plate},1);
                unit.Add({WoundKind::Chip,{58,46,250},{58,46,250},forward,3.5f},{plate},1);
                unit.Add({WoundKind::Scuff,{58,18,250},{58,18,250},forward,8.f},{plate},1);
                Part elsewhere=plate;elsewhere.node=9;elsewhere.world[12]=4000;
                PartDamage state;unit.Add({WoundKind::Melt,{5,48,250},{5,48,250},forward,5.f},{elsewhere},1);
                unit.Describe(9,1,state);Require(state.state[0]==0 && state.state[2]==1,"distant part was wounded");
                unit.Describe(3,1,state);Require(state.state[0]==5,"wounds on the plate");
                Require(Heat(WoundKind::Slash,12)>.1f && Heat(WoundKind::Slash,90)<.01f,"a sabre cut must smoulder, then cool");
                PartDamage worn;unit.Health(250,1000);unit.Describe(3,1.2f,worn);
                Require(worn.state[1]>.74f && worn.state[1]<.76f,"wear follows health");
                // Smoke first, sparks close to the end, and only from open wounds.
                Require(SmokeRate(.5f)==0 && SmokeRate(.6f)>0 && SmokeRate(.9f)>SmokeRate(.6f),"smoke starts past half the health");
                Require(SparkRate(.6f)==0 && SparkRate(.9f)>0,"sparks start near destruction");
                unsigned opened=0;Leak leak;
                for(unsigned pick=0;pick<6;++pick)if(unit.Open(pick,{plate},2,leak)) {
                    ++opened;
                    Require(leak.kind!=WoundKind::Chip && leak.kind!=WoundKind::Scuff,"paint marks must not leak");
                    Require(std::abs(leak.at.z-250)<1 && leak.away.z<-.9f && std::abs(leak.age-1)<.01f,"a leak points out of the armour");
                }
                Require(opened==6 && !unit.Open(0,{elsewhere},2,leak),"open wounds on this plate only");
                UnitDamage light;light.Add({WoundKind::Scuff,{58,18,250},{58,18,250},forward,8.f},{plate},1);
                Require(!light.Open(0,{plate},2,leak),"a scuff never opens the armour");
                light.Add({WoundKind::Chip,{58,46,250},{58,46,250},forward,3.5f},{plate},1);
                Require(light.Open(0,{plate},2,leak) && leak.kind==WoundKind::Chip,"bullet holes leak without deeper wounds");
                // Optional preview: <raw image> <seconds after the hit> <health>.
                if(argc==5){unit.Health(_wtoi(argv[4]),1000);unit.Describe(3,1+float(_wtof(argv[3])),worn);}
                f.part=[&](const float* world,bool)->const PartDamage*{return world[14]==250?&worn:nullptr;};
                std::vector<std::array<float,4>> images[3];UINT width=0,height=0;
                rich.Begin();Require(facade.Begin(&renderer,d.Get(),Record),"acquire wounded");
                auto r=renderer.device;r->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0);
                Require(SUCCEEDED(r->BeginScene()),"begin wounded");
                auto model=Identity();model._43=250;
                auto view=f.view;view._42=-32;view._43=-170;
                f.view=view;
                r->SetTransform(D3DTS_VIEW,&f.view);r->SetTransform(D3DTS_PROJECTION,&f.projection);r->SetTransform(D3DTS_WORLD,&model);
                r->SetVertexShader(nullptr);r->SetPixelShader(nullptr);
                r->SetRenderState(D3DRS_ZENABLE,TRUE);r->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);r->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
                r->SetTexture(0,picture.Get());r->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1);
                r->SetStreamSource(0,vb.Get(),0,sizeof(Vertex));r->SetIndices(ib.Get());
                Require(SUCCEEDED(r->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2)),"wounded mesh");
                facade.End();rich.Render(f);rich.Bind();
                Require(rich.Stats(false).unitParts==1 && rich.Stats(false).wounded==1,"part lookup");
                int slot=0;
                for(auto* target:{static_cast<IDirect3DTexture9*>(nullptr),static_cast<IDirect3DTexture9*>(nullptr),rich.Reference()}) {
                    Com<IDirect3DBaseTexture9> bound;Com<IDirect3DTexture9> t(target);
                    if(!t){d->GetTexture(5+slot,&bound);bound.As(&t);}
                    Com<IDirect3DSurface9> surface,copy;D3DSURFACE_DESC info{};D3DLOCKED_RECT lock{};
                    t->GetSurfaceLevel(0,&surface);surface->GetDesc(&info);width=info.Width;height=info.Height;
                    Require(SUCCEEDED(d->CreateOffscreenPlainSurface(width,height,info.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) &&
                        SUCCEEDED(d->GetRenderTargetData(surface.Get(),copy.Get())) && SUCCEEDED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)),"wound readback");
                    for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){
                        const auto* p=reinterpret_cast<const WORD*>(static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch)+x*4;std::array<float,4> v{};
                        for(int i=0;i<4;++i){const int e=(p[i]>>10)&31;v[i]=(p[i]&0x8000?-1.f:1.f)*(e?std::ldexp(1.f+(p[i]&1023)/1024.f,e-15):0.f);}
                        images[slot].push_back(v);
                    }
                    copy->UnlockRect();++slot;
                }
                size_t hot=0,burnt=0,bent=0;
                for(size_t i=0;i<images[0].size();++i){hot+=images[2][i][3]>1.4f;burnt+=images[0][i][3]>1&&images[1][i][0]<.2f;bent+=images[0][i][3]>1&&std::abs(images[0][i][1])>.35f;}
                std::cout<<"wounds hot="<<hot<<" burnt="<<burnt<<" bent="<<bent<<'\n';
                Require((argc==5||hot>800) && burnt>4000 && bent>800,"wounds left no visible trace");
                if(argc>2){std::ofstream raw(argv[2],std::ios::binary);raw.write(reinterpret_cast<const char*>(&width),4);raw.write(reinterpret_cast<const char*>(&height),4);
                    for(auto& picked:images)raw.write(reinterpret_cast<const char*>(picked.data()),std::streamsize(picked.size()*16));}
                d->SetDepthStencilSurface(nullptr);d->SetRenderTarget(0,back.Get());d->SetDepthStencilSurface(depth.Get());
                for(DWORD i=0;i<16;++i)d->SetTexture(i,nullptr);
                Require(SUCCEEDED(d->EndScene()),"end wounded");rich.Finish();f.part=nullptr;
                unit.Health(0,1000);unit.Health(1000,1000);Require(unit.Empty(),"respawn kept old wounds");
            }
            d->SetTexture(0,nullptr);picture.Reset();rich.Reset();capture=&world;
            std::error_code ec;fs::remove_all(root,ec);
        }
        back.Reset();depth.Reset();world.Reset();vb.Reset();ib.Reset();
        Require(SUCCEEDED(d->Reset(&pp)),"release before reset");
        d.Reset();api.Reset();FreeLibrary(compiler);DestroyWindow(window);
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    return 0;
}
