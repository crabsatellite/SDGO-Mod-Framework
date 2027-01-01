#include "pipeline.h"
#include <wincodec.h>
#include <d3dcommon.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <vector>

using namespace sdgo::graphics;
namespace fs = std::filesystem;
void Check(bool condition, const char* what) { if (!condition) throw std::runtime_error(what); }
void HR(HRESULT result, const char* what) { if (FAILED(result)) throw std::runtime_error(std::string(what) + ": " + std::to_string(result)); }
struct Vec { float x,y,z; };
Vec Normalize(Vec v) { const float n=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); return {v.x/n,v.y/n,v.z/n}; }
Vec Cross(Vec a, Vec b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
float Dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
D3DMATRIX View(float yaw) {
    const Vec eye={std::sin(yaw)*300,125,-std::cos(yaw)*300};
    const Vec forward=Normalize({-eye.x,30-eye.y,-eye.z}),right=Normalize(Cross({0,1,0},forward)),up=Cross(forward,right);
    D3DMATRIX m = {};
    m.m[0][0]=right.x;m.m[1][0]=right.y;m.m[2][0]=right.z;m.m[3][0]=-Dot(right,eye);
    m.m[0][1]=up.x;m.m[1][1]=up.y;m.m[2][1]=up.z;m.m[3][1]=-Dot(up,eye);
    m.m[0][2]=forward.x;m.m[1][2]=forward.y;m.m[2][2]=forward.z;m.m[3][2]=-Dot(forward,eye);m.m[3][3]=1;
    return m;
}
D3DMATRIX Projection(UINT w, UINT h) {
    D3DMATRIX m = {}; const float nearZ=1,farZ=2500;
    m.m[1][1]=1/std::tan(.55f);m.m[0][0]=m.m[1][1]*h/w;
    m.m[2][2]=farZ/(farZ-nearZ);m.m[2][3]=1;m.m[3][2]=-nearZ*farZ/(farZ-nearZ);return m;
}
void Rect(IDirect3DDevice9* d,float x,float y,float w,float h,DWORD color,float z=0,bool writeDepth=false) {
    struct V {float x,y,z,rhw;DWORD c;};
    const V v[]={{x-.5f,y-.5f,z,1,color},{x+w-.5f,y-.5f,z,1,color},{x-.5f,y+h-.5f,z,1,color},{x+w-.5f,y+h-.5f,z,1,color}};
    d->SetPixelShader(nullptr);d->SetVertexShader(nullptr);d->SetTexture(0,nullptr);
    d->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,z>0?D3DZB_TRUE:D3DZB_FALSE);d->SetRenderState(D3DRS_ZWRITEENABLE,writeDepth);
    d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    HR(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,v,sizeof(V)),"rectangle draw");
}
void Box(IDirect3DDevice9* d, Vec center, Vec scale, DWORD color) {
    struct V {Vec p,n;DWORD color;}; std::vector<V> vertices;
    const Vec normals[]={{0,0,-1},{0,0,1},{-1,0,0},{1,0,0},{0,1,0},{0,-1,0}};
    const Vec corners[][4]={{{-1,-1,-1},{-1,1,-1},{1,-1,-1},{1,1,-1}},{{1,-1,1},{1,1,1},{-1,-1,1},{-1,1,1}},{{-1,-1,1},{-1,1,1},{-1,-1,-1},{-1,1,-1}},{{1,-1,-1},{1,1,-1},{1,-1,1},{1,1,1}},{{-1,1,-1},{-1,1,1},{1,1,-1},{1,1,1}},{{-1,-1,1},{-1,-1,-1},{1,-1,1},{1,-1,-1}}};
    for(int f=0;f<6;f++) for(int i:{0,1,2,2,1,3}) {
        const Vec p=corners[f][i];vertices.push_back({{center.x+p.x*scale.x,center.y+p.y*scale.y,center.z+p.z*scale.z},normals[f],color});
    }
    d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);d->SetTexture(0,nullptr);
    d->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE);d->SetRenderState(D3DRS_LIGHTING,TRUE);
    d->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);d->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);d->SetRenderState(D3DRS_COLORVERTEX,TRUE);
    d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE,D3DMCS_COLOR1);d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE,D3DMCS_COLOR1);
    d->SetRenderState(D3DRS_SPECULARMATERIALSOURCE,D3DMCS_MATERIAL);d->SetRenderState(D3DRS_AMBIENT,0x00505050);
    d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    D3DLIGHT9 light={};light.Type=D3DLIGHT_DIRECTIONAL;light.Direction={-.45f,-.65f,.5f};light.Diffuse={.9f,.87f,.8f,1};
    d->SetLight(0,&light);d->LightEnable(0,TRUE);
    D3DMATERIAL9 material={};material.Diffuse={1,1,1,1};material.Ambient={1,1,1,1};material.Specular={.65f,.65f,.65f,1};material.Power=24;
    d->SetMaterial(&material);d->SetRenderState(D3DRS_SPECULARENABLE,TRUE);
    HR(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST,12,vertices.data(),sizeof(V)),"box draw");
}
struct Picture {UINT w,h;std::vector<DWORD> pixels;};
Picture Capture(IDirect3DDevice9* d) {
    Com<IDirect3DSurface9> back,read;D3DSURFACE_DESC desc={};
    HR(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back),"get backbuffer");back->GetDesc(&desc);
    HR(d->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&read,nullptr),"readback allocation");
    HR(d->GetRenderTargetData(back.Get(),read.Get()),"readback");
    Picture picture{desc.Width,desc.Height,{}};picture.pixels.resize(static_cast<size_t>(picture.w)*picture.h);
    D3DLOCKED_RECT locked={};HR(read->LockRect(&locked,nullptr,D3DLOCK_READONLY),"readback lock");
    for(UINT y=0;y<picture.h;y++) {
        const auto row=reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(locked.pBits)+y*locked.Pitch);
        for(UINT x=0;x<picture.w;x++) picture.pixels[static_cast<size_t>(y)*picture.w+x]=row[x]|0xff000000;
    }
    read->UnlockRect();return picture;
}
void Save(const Picture& p,const fs::path& path) {
    Com<IWICImagingFactory> factory;Com<IWICStream> stream;Com<IWICBitmapEncoder> encoder;Com<IWICBitmapFrameEncode> frame;
    HR(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"WIC factory");
    HR(factory->CreateStream(&stream),"WIC stream");HR(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE),"PNG file");
    HR(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder),"PNG encoder");HR(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),"encoder init");
    HR(encoder->CreateNewFrame(&frame,nullptr),"PNG frame");HR(frame->Initialize(nullptr),"frame init");HR(frame->SetSize(p.w,p.h),"PNG dimensions");
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;HR(frame->SetPixelFormat(&format),"PNG format");
    HR(frame->WritePixels(p.h,p.w*4,static_cast<UINT>(p.pixels.size()*4),reinterpret_cast<BYTE*>(const_cast<DWORD*>(p.pixels.data()))),"PNG pixels");
    HR(frame->Commit(),"frame commit");HR(encoder->Commit(),"PNG commit");
}
// The contact ray only sees the picture, where nothing has a known thickness.
// A unit near the camera must not darken ground that lies far behind it.
void ContactFixture(IDirect3DDevice9* d,const fs::path& shader) {
    constexpr int w=320,h=180; constexpr float nearZ=1,farZ=2500,tallY=.61f,tallX=tallY*w/h;
    const float px=farZ/(farZ-nearZ),py=-nearZ*farZ/(farZ-nearZ);
    const auto compiler=LoadLibraryW(L"d3dcompiler_47.dll");Check(compiler!=nullptr,"shader compiler");
    const auto compile=reinterpret_cast<HRESULT(WINAPI*)(LPCVOID,SIZE_T,LPCSTR,const void*,void*,LPCSTR,LPCSTR,UINT,UINT,ID3DBlob**,ID3DBlob**)>(GetProcAddress(compiler,"D3DCompile"));
    std::ifstream file(shader,std::ios::binary);const std::string text{std::istreambuf_iterator<char>(file),{}};
    Com<ID3DBlob> code,errors;HR(compile(text.data(),text.size(),"occlusion",nullptr,nullptr,"main","ps_3_0",1<<12,0,&code,&errors),"contact shader");
    Com<IDirect3DPixelShader9> ps;HR(d->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&ps),"contact program");
    // A plate 80 wide standing on level ground, 300 in front of the camera.
    std::vector<Vec> points(w*h);Com<IDirect3DTexture9> depth,target;
    HR(d->CreateTexture(w,h,1,D3DUSAGE_DYNAMIC,D3DFMT_R32F,D3DPOOL_DEFAULT,&depth,nullptr),"contact depth");
    D3DLOCKED_RECT lock{};HR(depth->LockRect(0,&lock,nullptr,0),"contact depth lock");
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        const float rx=((x+.5f)/w*2-1)*tallX,ry=(1-(y+.5f)/h*2)*tallY;
        float z=ry<0?std::min(-100/ry,farZ):farZ;
        if(std::abs(rx*300)<40 && ry*300>-100 && ry*300<40)z=300;
        points[y*w+x]={rx*z,ry*z,z};
        reinterpret_cast<float*>(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch)[x]=z<farZ?px+py/z:1.f;
    }
    depth->UnlockRect(0);
    HR(d->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&target,nullptr),"contact target");
    Com<IDirect3DSurface9> surface,before,zbefore,read;target->GetSurfaceLevel(0,&surface);
    d->GetRenderTarget(0,&before);d->GetDepthStencilSurface(&zbefore);
    HR(d->CreateOffscreenPlainSurface(w,h,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr),"contact readback");
    for(const Vec sun:{Vec{-.8f,.5f,-.33f},Vec{.8f,.4f,-.45f},Vec{-.55f,.35f,-.76f}}) {
        HR(d->SetRenderTarget(0,surface.Get()),"contact bind");d->SetDepthStencilSurface(nullptr);
        HR(d->BeginScene(),"contact begin");
        struct V{float x,y,z,rhw,u,v;};const V quad[]={{-.5f,-.5f,0,1,0,0},{w-.5f,-.5f,0,1,1,0},{-.5f,h-.5f,0,1,0,1},{w-.5f,h-.5f,0,1,1,1}};
        const auto key=Normalize(sun);
        const float size[]={1.f/w,1.f/h,w,h},frame[]={0,0,1,0},projection[]={px,py,tallX,tallY},ao[]={58,0,0,0},light[]={key.x,key.y,key.z,0},manual[]={0,1,1,0};
        d->SetPixelShaderConstantF(0,size,1);d->SetPixelShaderConstantF(1,frame,1);d->SetPixelShaderConstantF(2,projection,1);
        d->SetPixelShaderConstantF(12,ao,1);d->SetPixelShaderConstantF(15,light,1);d->SetPixelShaderConstantF(30,manual,1);
        d->SetVertexShader(nullptr);d->SetPixelShader(ps.Get());d->SetTexture(2,depth.Get());d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
        for(const auto state:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER})d->SetSamplerState(2,state,D3DTEXF_POINT);
        d->SetSamplerState(2,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);d->SetSamplerState(2,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
        d->SetRenderState(D3DRS_ZENABLE,FALSE);d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);d->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
        HR(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(V)),"contact draw");HR(d->EndScene(),"contact end");
        HR(d->GetRenderTargetData(surface.Get(),read.Get()),"contact copy");HR(read->LockRect(&lock,nullptr,D3DLOCK_READONLY),"contact lock");
        int touching=0,stray=0;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            const auto& p=points[y*w+x];
            if(p.z>=farZ || std::abs(p.y+100)>.5f)continue;
            const int lit=(reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch)[x]>>8)&255;
            if(lit>=230)continue;
            const float away=std::hypot(std::max(0.f,std::abs(p.x)-40),p.z-300);
            (away<45?touching:stray)++;
        }
        read->UnlockRect();std::cout<<"contact shadow near="<<touching<<" stray="<<stray<<'\n';
        Check(stray==0,"a near unit threw a contact shadow on distant ground");
        Check(touching>0,"no contact shadow where the unit stands");
    }
    d->SetPixelShader(nullptr);d->SetTexture(2,nullptr);d->SetRenderTarget(0,before.Get());d->SetDepthStencilSurface(zbefore.Get());
    FreeLibrary(compiler);
}
Picture Render(IDirect3DDevice9* d,Pipeline* pipeline,UINT w,UINT h,float yaw=0,bool offscreen=false,bool skyOnly=false,bool keepOffscreen=false,bool padded=false,bool space=false,bool distanceCards=false,const TerrainKey* terrain=nullptr) {
    Com<IDirect3DSurface9> initialDepth,paddedDepth;d->GetDepthStencilSurface(&initialDepth);
    HR(d->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0xff526e8b,1,0),"clear");
    if(pipeline) pipeline->Begin(d);
    Com<IDirect3DTexture9> offscreenTexture;Com<IDirect3DSurface9> offscreenSurface,back;
    if(offscreen) {
        if(padded) {
            HR(d->CreateDepthStencilSurface(w*2,h*2,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&paddedDepth,nullptr),"padded native depth");
            HR(d->SetDepthStencilSurface(nullptr),"detach original depth");
        }
        HR(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back),"offscreen backbuffer");
        HR(d->CreateTexture(padded?w*2:w,padded?h*2:h,1,D3DUSAGE_RENDERTARGET,D3DFMT_X8R8G8B8,D3DPOOL_DEFAULT,&offscreenTexture,nullptr),"offscreen texture");
        HR(offscreenTexture->GetSurfaceLevel(0,&offscreenSurface),"offscreen surface");
        HR(d->SetRenderTarget(0,offscreenSurface.Get()),"offscreen bind");
        if(padded) {
            HR(d->SetDepthStencilSurface(paddedDepth.Get()),"bind padded native depth");
            const D3DVIEWPORT9 viewport={0,0,w,h,0,1};HR(d->SetViewport(&viewport),"native padded viewport");
        }
        if(pipeline)pipeline->BeforeDepthClear();
        HR(d->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xff526e8b,1,0),"offscreen clear");
    }
    HR(d->BeginScene(),"begin scene");
    auto view=View(yaw),projection=Projection(w,h);D3DMATRIX world={};for(int i=0;i<4;i++)world.m[i][i]=1;
    d->SetTransform(D3DTS_WORLD,&world);d->SetTransform(D3DTS_VIEW,&view);d->SetTransform(D3DTS_PROJECTION,&projection);
    if(pipeline) {
        pipeline->Observe(space,terrain);
        auto backdrop = projection;
        backdrop.m[2][2]=200000.f/199000.f;
        backdrop.m[3][2]=-1000.f*backdrop.m[2][2];
        HR(d->SetTransform(D3DTS_PROJECTION,&backdrop),"far frustum");
        pipeline->MarkScene();
        pipeline->BeforeDepthClear();
        HR(d->Clear(0,nullptr,D3DCLEAR_ZBUFFER,0,1,0),"between frusta");
        HR(d->SetTransform(D3DTS_PROJECTION,&projection),"playable frustum");
        pipeline->MarkScene();
        if(terrain)pipeline->Background();
    }
    Box(d,{0,-4,0},{260,4,260},0xff8d9399);
    Box(d,{0,38,0},{24,38,19},0xffe5e8e5);Box(d,{-33,35,-1},{8,29,10},0xff8aafcf);Box(d,{33,35,-1},{8,29,10},0xffb83d32);
    Box(d,{0,86,0},{15,10,13},0xffeef1e9);Box(d,{-13,8,-4},{10,8,23},0xff2b4c79);Box(d,{13,8,-4},{10,8,23},0xff2b4c79);
    Box(d,{-100,36,75},{26,36,24},0xff8c989e);Box(d,{95,65,140},{26,65,25},0xffb2bab7);
    if(distanceCards) {
        auto depth=[&](float z){return projection._33+projection._43/z;};
        // Adjacent patches with identical albedo, one close and one far.
        // The odd boundary puts a half-resolution atmospheric texel across them.
        Rect(d,340,64,141,92,0xff181818,depth(300),true);
        Rect(d,481,64,139,92,0xff181818,depth(1950),true);
    }
    const DWORD states[]={D3DRS_LIGHTING,D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_ALPHABLENDENABLE,D3DRS_CULLMODE};
    DWORD before[5]={};for(int i=0;i<5;i++)d->GetRenderState(static_cast<D3DRENDERSTATETYPE>(states[i]),&before[i]);
    D3DVIEWPORT9 beforeVP={};d->GetViewport(&beforeVP);
    if(pipeline) {
        if(!terrain)Check(pipeline->Sky()!=space,"wrong atmospheric sky selection");
        if(offscreen && !keepOffscreen) {
            HR(d->EndScene(),"offscreen end");
            HR(d->StretchRect(offscreenSurface.Get(),nullptr,back.Get(),nullptr,D3DTEXF_NONE),"native offscreen resolve");
            HR(d->SetRenderTarget(0,back.Get()),"native backbuffer restore");
            HR(d->BeginScene(),"offscreen resume");
        }
        if (padded && pipeline->DepthAvailable()) Check(pipeline->Readable(),"padded depth not readable");
        Check(pipeline->BeforeUI()!=skyOnly,"unexpected post-processing execution");
        Check(!pipeline->BeforeUI(),"scene processed twice");
        for(int i=0;i<5;i++){DWORD actual=0;d->GetRenderState(static_cast<D3DRENDERSTATETYPE>(states[i]),&actual);Check(actual==before[i],"render state leaked into game");}
        D3DVIEWPORT9 afterVP={};d->GetViewport(&afterVP);Check(!std::memcmp(&beforeVP,&afterVP,sizeof(beforeVP)),"viewport leaked");
    }
    Rect(d,20,20,240,28,0xffff23a2);Rect(d,27,28,115,3,0xffffffff);
    Rect(d,w*.5f-8,h*.5f,17,1,0xffffffff);Rect(d,w*.5f,h*.5f-8,1,17,0xffffffff);
    if(pipeline)pipeline->End();HR(d->EndScene(),"end scene");
    if(offscreen && keepOffscreen) {
        const RECT rect={0,0,static_cast<LONG>(w),static_cast<LONG>(h)};
        HR(d->StretchRect(offscreenSurface.Get(),&rect,back.Get(),nullptr,D3DTEXF_NONE),"post-HUD offscreen resolve");
        HR(d->SetRenderTarget(0,back.Get()),"post-HUD target restore");
    }
    if(padded)HR(d->SetDepthStencilSurface(initialDepth.Get()),"restore native depth after padded frame");
    return Capture(d);
}
void EnvironmentFixture(IDirect3DDevice9* d, Pack pack,const fs::path& output) {
    Profile options{};
    options.number=55;options.interval=30;options.dynamic=1;options.chance=0;
    options.weather=unsigned(Weather::Rain);
    Check(options.Valid(),"valid settings rejected");
    auto evaluate=[&](float t){return Evaluate(options,0xff6a89ca,false,Hour::Day,Weather::Auto,7,t);};
    Check(evaluate(0).rain==1 && evaluate(29).rain==1,"opening rain missing");
    Check(std::abs(evaluate(36).rain-.5f)<.001f && evaluate(43).rain==0,"rain transition discontinuity");
    options.weather=unsigned(Weather::Random);options.chance=100;options.hour=unsigned(Hour::Random);
    Check(evaluate(0).rain==1 && evaluate(1).air.hour==evaluate(43).air.hour,"random choice unstable within a round");
    options.zone=unsigned(Zone::Polar);
    Check(evaluate(0).snow==1 && evaluate(0).rain==0,"polar precipitation");
    options.zone=unsigned(Zone::Submerged);
    Check(!options.CanSky() && evaluate(0).wind==0 && evaluate(0).snow==0,"underwater precipitation");
    options.zone=unsigned(Zone::Indoor);
    Check(!options.CanSky() && evaluate(0).wind==0 && evaluate(0).rain==0,"indoor ambience");
    options.zone=0;
    Check(!Evaluate(options,0,true,Hour::Day,Weather::Rain,2,10).customPrecipitation,"space rain leak");
    options.height=.01f;Check(!options.Valid(),"invalid cloud height");
    // Match a terrain with no native sky callback against a real cache row.
    const auto state=output/L"fixture"/L"local-state"/L"lighting";
    fs::create_directories(state);
    pack.directory=output/L"fixture"/L"mods"/L"native_display"/L"packs"/L"cinematic-high";
    fs::create_directories(pack.directory);
    TerrainKey key{};
    key.width=key.height=32;key.dx=key.dz=4;
    D3DLIGHT9 sun={};sun.Type=D3DLIGHT_DIRECTIONAL;sun.Direction={0,-1,0};sun.Diffuse={1,1,1,1};
    auto run=[&](SkyMode mode){
        options={};options.flags=4;options.sky=unsigned(mode);options.weather=unsigned(Weather::Clear);
        if(mode==SkyMode::Custom)options.flags|=1;
        const DWORD meta[]={1,32,32,0xff446688,0xffffffff,0,0,0,0};
        const float spec[21]={4,4,0,1,0};
        std::ofstream stream(state/L"environment.bin",std::ios::binary);
        stream.write("SDGOENV6",8);stream.write(reinterpret_cast<const char*>(meta),sizeof(meta));
        stream.write(reinterpret_cast<const char*>(spec),sizeof(spec));
        stream.write(reinterpret_cast<const char*>(&options),sizeof(options));
        stream.close();Check(bool(stream),"write sample environment");
        Pipeline pipeline;
        Check(pipeline.Configure(pack,{},{}),"configure missing sky fixture");
        HR(d->SetRenderState(D3DRS_FOGCOLOR,0xff446688),"sky fixture fog");
        HR(d->SetLight(0,&sun),"sky fixture light");
        auto pic=Render(d,&pipeline,960,540,0,false,false,false,false,false,false,&key);
        Check(pipeline.Skies()==(mode==SkyMode::Native?0:1),"independent sky count");
        pipeline.Lost();return pic;
    };
    const auto native=run(SkyMode::Native),generated=run(SkyMode::Dynamic);
    Check(native.pixels[80*960+480]!=generated.pixels[80*960+480],"missing sky remained blank");
    Check(native.pixels[35*960+50]==generated.pixels[35*960+50],"background affected the HUD");
    fs::copy_file(output/L"panorama-fixture.png",state/L"sky.png",fs::copy_options::overwrite_existing);
    const auto custom=run(SkyMode::Custom);
    Check(custom.pixels[80*960+480]!=generated.pixels[80*960+480],"custom panorama not sampled");
    Save(native,output/L"native-background.png");Save(generated,output/L"independent-background.png");
    Save(custom,output/L"custom-background.png");
    std::cout<<"Validated missing sky, custom panorama, weather transitions and scene protection.\n";
}
int wmain(int argc,wchar_t** argv) {
    try {
        std::cout << std::unitbuf;
        Check(argc==3,"expected packs and output directories");fs::create_directories(argv[2]);
        HR(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"COM init");
        const HWND window=CreateWindowExW(0,L"STATIC",L"SDGO shader GPU fixture",WS_OVERLAPPED,0,0,1280,720,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        Check(window!=nullptr,"hidden test window creation failed");
        Com<IDirect3D9> api;api.Attach(Direct3DCreate9(D3D_SDK_VERSION));Check(api!=nullptr,"Direct3D9 unavailable");
        D3DADAPTER_IDENTIFIER9 adapter={};api->GetAdapterIdentifier(0,0,&adapter);std::cout<<"GPU: "<<adapter.Description<<'\n';
        D3DPRESENT_PARAMETERS present={};present.Windowed=TRUE;present.hDeviceWindow=window;present.SwapEffect=D3DSWAPEFFECT_DISCARD;
        present.BackBufferWidth=960;present.BackBufferHeight=540;present.BackBufferFormat=D3DFMT_X8R8G8B8;
        present.EnableAutoDepthStencil=TRUE;present.AutoDepthStencilFormat=D3DFMT_D24S8;present.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
        Com<IDirect3DDevice9> device;HR(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING,&present,&device),"hardware D3D9 device");
        const auto baseline=Render(device.Get(),nullptr,960,540);Save(baseline,fs::path(argv[2])/L"baseline.png");
        Pack pack;std::string error;Check(LoadPack(argv[1],"cinematic-high",pack,error),error.c_str());
        Pipeline pipeline;pipeline.Configure(pack,{},[](const std::string& message){std::cout<<message<<'\n';});
        const auto enhanced=Render(device.Get(),&pipeline,960,540);Save(enhanced,fs::path(argv[2])/L"cinematic-high.png");
        for(UINT y=20;y<48;y++)for(UINT x=20;x<260;x++) Check(baseline.pixels[y*960+x]==enhanced.pixels[y*960+x],"HUD was changed by effects");
        Check(baseline.pixels[320*960+480]!=enhanced.pixels[320*960+480],"world output unchanged");
        // Foreground geometry retains depth occlusion; sky must not paint over the model.
        Check(enhanced.pixels[280*960+480]!=enhanced.pixels[80*960+480],"sky covered foreground");
        Check(Classify(0xff1d243a,false,Hour::Auto,Weather::Auto).hour==Hour::Night,"dark fog was lit like day");
        Check(Classify(0xffd99057,false,Hour::Auto,Weather::Auto).hour==Hour::Dusk,"sunset lost");
        const auto orbital=Classify(0xffe4e6ea,true,Hour::Day,Weather::Rain);
        Check(orbital.space && orbital.haze==0 && orbital.cover==0,"orbital fog/cloud leak");
        pipeline.SetClimate(Hour::Night,Weather::Clear);
        const auto night=Render(device.Get(),&pipeline,960,540);
        Check(night.pixels[80*960+480]!=enhanced.pixels[80*960+480],"no night transition");
        for(auto weather:{Weather::Rain,Weather::Snow,Weather::Fog,Weather::Cloudy}) {
            pipeline.SetClimate(Hour::Dawn,weather);
            const auto frame=Render(device.Get(),&pipeline,960,540);
            Check(frame.pixels!=night.pixels,"weather did not change the scene");
            Check(frame.pixels[35*960+50]==baseline.pixels[35*960+50],"weather affected the HUD");
        }
        const auto skies=pipeline.Skies();
        Render(device.Get(),&pipeline,960,540,0,false,false,false,false,true);
        Check(pipeline.Skies()==skies,"orbital sky replaced");
        pipeline.SetClimate(Hour::Day,Weather::Clear);
        D3DLIGHT9 lamp{};
        lamp.Type=D3DLIGHT_POINT;
        lamp.Position={0,45,-36};
        lamp.Range=225;
        lamp.Diffuse={1,.1f,.05f,1};
        lamp.Attenuation0=1;
        HR(device->SetLight(1,&lamp),"install point light");
        HR(device->LightEnable(1,TRUE),"enable point light");
        const auto lit=Render(device.Get(),&pipeline,960,540);
        HR(device->LightEnable(1,FALSE),"disable point light");
        const auto unlit=Render(device.Get(),&pipeline,960,540);
        if(pipeline.Readable()) Check(lit.pixels[320*960+480]!=unlit.pixels[320*960+480],"point light did not reach geometry");
        const auto turned=Render(device.Get(),&pipeline,960,540,.85f);Save(turned,fs::path(argv[2])/L"camera-turned.png");
        Check(turned.pixels[80*960+480]!=enhanced.pixels[80*960+480],"sky did not respond to camera rotation");
        const auto offscreen=Render(device.Get(),&pipeline,960,540,0,true);Save(offscreen,fs::path(argv[2])/L"offscreen.png");
        const auto nativeOffscreen=Render(device.Get(),&pipeline,960,540,0,true,false,true);Save(nativeOffscreen,fs::path(argv[2])/L"native-offscreen.png");
        Check(nativeOffscreen.pixels[35*960+50]==baseline.pixels[35*960+50],"offscreen UI was changed");
        Render(device.Get(),&pipeline,960,540,0,true,false,true,true);
        pipeline.Lost();present.BackBufferWidth=1280;present.BackBufferHeight=720;HR(device->Reset(&present),"native device reset");
        const auto resized=Render(device.Get(),&pipeline,1280,720);Save(resized,fs::path(argv[2])/L"resized.png");
        Check(pipeline.Processed()==14 && pipeline.Skies()==13,"incorrect successful frame totals");
        pipeline.Lost();Options fallback;fallback.depth=false;pipeline.Configure(pack,fallback,[](const std::string& m){std::cout<<m<<'\n';});
        Render(device.Get(),&pipeline,1280,720);pipeline.Lost();
        present.BackBufferWidth=960;present.BackBufferHeight=540;HR(device->Reset(&present),"second device reset");
        Pack skyPack=pack;skyPack.passes.clear();pipeline.Configure(skyPack,{},[](const std::string& m){std::cout<<m<<'\n';});
        const auto skyOnly=Render(device.Get(),&pipeline,960,540,0,false,true);
        size_t compared=0;
        for(UINT y=100;y<520;y++)for(UINT x=5;x<955;x++) {
            const DWORD pixel=baseline.pixels[y*960+x];
            if(pixel!=0xff526e8b && pixel!=0xffffffff) {
                Check(pixel==skyOnly.pixels[y*960+x],"sky replacement changed foreground geometry pixels");++compared;
            }
        }
        Check(compared>10000,"foreground occlusion check lacked sufficient geometry");
        pipeline.Lost();
        auto cards=[&](Weather weather) {
            Options options;options.hour=Hour::Day;options.weather=weather;
            pipeline.Configure(pack,options,[](const std::string& m){std::cout<<m<<'\n';});
            auto sample=Render(device.Get(),&pipeline,960,540,0,false,false,false,false,false,true);
            const bool readable=pipeline.Readable();
            pipeline.Lost();
            auto green=[&](int x){return int((sample.pixels[109*960+x]>>8)&255);};
            std::cout<<"distance cards "<<int(weather)<<" near "<<green(412)<<" edge "<<green(478)<<" far "<<green(550)<<" readable "<<readable<<'\n';
            if(readable) {
                Check(green(412)<42,"near armour has a grey veil");
                Check(std::abs(green(478)-green(412))<12,"distant haze leaked across a depth edge");
                if(weather==Weather::Clear)Check(green(550)<52,"excessive clear-air extinction");
                if(weather==Weather::Fog)Check(green(550)>green(412)+25,"fog preset lost distance separation");
            }
        };
        cards(Weather::Clear);cards(Weather::Fog);
        Picture panorama{32,16,{}};panorama.pixels.resize(512);
        for(UINT y=0;y<16;y++)for(UINT x=0;x<32;x++)panorama.pixels[y*32+x]=x<16?0xff2788e4:0xffe4a127;
        const auto panoramaFile=fs::absolute(fs::path(argv[2])/L"panorama-fixture.png");Save(panorama,panoramaFile);
        skyPack.skyTexture=panoramaFile;pipeline.Configure(skyPack,{},[](const std::string& m){std::cout<<m<<'\n';});
        Render(device.Get(),&pipeline,960,540,0,false,true);pipeline.Lost();
        EnvironmentFixture(device.Get(),pack,fs::absolute(fs::path(argv[2])));
        ContactFixture(device.Get(),fs::path(argv[1])/L"cinematic-high"/L"occlusion.hlsl");
        std::cout<<"GPU fixture passed: real ps_3_0 compilation, graph execution, foreground occlusion, camera sky, unchanged HUD, state restoration, reset/resize and no-depth fallback.\n";
        device.Reset();api.Reset();DestroyWindow(window);CoUninitialize();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
