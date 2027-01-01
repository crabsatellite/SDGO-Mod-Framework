#include "world.h"
#include "materials.h"
#include "terrain.h"
#include "lights.h"
#include "world_device.h"
#include <DirectXMath.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <type_traits>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace sdgo::graphics {
using namespace DirectX;
namespace {
template<class T> using Ref=Microsoft::WRL::ComPtr<T>;
using CompileFn=HRESULT(WINAPI*)(LPCVOID,SIZE_T,LPCSTR,const D3D_SHADER_MACRO*,ID3DInclude*,
                                 LPCSTR,LPCSTR,UINT,UINT,ID3DBlob**,ID3DBlob**);
// Two square maps side by side, both centred on the camera itself. Turning
// the camera leaves them in place, so a shadow never ends with the view.
constexpr UINT kShadow=2048;
constexpr float kNear=1500.f, kFar=5000.f; // half widths, world units
constexpr float kDepth=9500.f;
constexpr unsigned kMaxBatches=16384;
constexpr unsigned kLocalLights=20;

XMMATRIX Matrix(const D3DMATRIX& m) {
    XMFLOAT4X4 f; std::memcpy(&f,&m,sizeof(f)); return XMLoadFloat4x4(&f);
}
XMFLOAT4X4 Store(FXMMATRIX m) { XMFLOAT4X4 f;XMStoreFloat4x4(&f,m);return f; }
void VertexMatrix(IDirect3DDevice9* device,UINT slot,FXMMATRIX m) {
    const auto r=Store(m);
    device->SetVertexShaderConstantF(slot,&r._11,4);
}
struct Attachment {
    Ref<IDirect3DTexture9> texture;
    Ref<IDirect3DSurface9> surface;
    bool Make(IDirect3DDevice9* d,UINT w,UINT h,D3DFORMAT type) {
        return SUCCEEDED(d->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,type,D3DPOOL_DEFAULT,&texture,nullptr)) &&
               SUCCEEDED(texture->GetSurfaceLevel(0,&surface));
    }
};
struct Mesh {
    DrawCall call{};
    IDirect3DVertexBuffer9* vertices{};
    IDirect3DIndexBuffer9* indices{};
    IDirect3DBaseTexture9* texture{};
    UINT stride{}, offset{};
    XMFLOAT4X4 world{}, normal{};
    float params[8]{};
    bool translucent{}, offscreen{}, faded{}, veil{};
    bool settled=true;  // stood solid at this place before
    float opacity=1;    // how much of it the game shows
    float centre[3]{}, radius=-1.f; // unknown when negative
};
// One solid piece of the map or of a unit, at one place.
struct Piece {
    const void* vertices{}; INT base{}; UINT start{}, count{}; float at[3]{};
    bool operator==(const Piece& o) const { return !std::memcmp(this,&o,sizeof o); }
};
struct PieceHash {
    std::size_t operator()(const Piece& p) const {
        std::uint32_t w[sizeof(Piece)/4],h=2166136261u; std::memcpy(w,&p,sizeof p);
        for(auto v:w)h=(h^v)*16777619u;
        return h^(h>>15);
    }
};
static_assert(sizeof(Piece)%4==0);
struct Extent { INT base; UINT first,count; float centre[3],radius; };
struct Point { float p[4]{}, c[4]{}; };
struct Disc { float x,y,z; };
struct Radiance {
    SceneLight light;
    float weight;
};
bool Finite(const XMFLOAT4X4& m) {
    for (const auto& row:m.m) for(float v:row) if (!std::isfinite(v)) return false;
    return std::abs(m._14)<.002f && std::abs(m._24)<.002f &&
           std::abs(m._34)<.002f && std::abs(m._44-1.f)<.025f;
}
}

struct World::Impl {
    IDirect3DDevice9* d{};
    UINT width{},height{};
    Materials materials;
    MaterialOptions refine;
    Ref<IDirect3DTexture9> grain;
    Attachment reference;
    Attachment normal,base,shadow,water,mirror,shelter;
    static constexpr UINT kShelter=768;
    Ref<IDirect3DSurface9> zbuffer,shadowZ,mirrorZ;
    Ref<IDirect3DVertexDeclaration9> declaration;
    Ref<IDirect3DTexture9> white;
    Ref<IDirect3DVertexBuffer9> terrainVertices;
    Ref<IDirect3DIndexBuffer9> terrainIndices;
    UINT groundVertices{},groundTriangles{};
    bool flatTerrain=false;
    float flatLevel=0;
    bool examined=false;
    Ref<IDirect3DVertexShader9> geometryVS,shadowVS,waterVS,mirrorVS;
    Ref<IDirect3DPixelShader9> surfacePS,geometryPS,shadowPS,waterPS,mirrorPS,veilPS;
    WorldStats stats{};
    struct Held {
        Ref<IUnknown> item;
        unsigned frame;
        std::vector<Extent> extents;
    };
    unsigned frame=0;
    std::unordered_map<IUnknown*,Held> held;
    template<typename T> bool Hold(T* item) {
        if (!item)return true;
        auto found=held.find(item);
        if(found!=held.end()){found->second.frame=frame;return true;}
        if(held.size()>=12288)return false;
        held.emplace(item,Held{Ref<IUnknown>(item),frame,{}});
        return true;
    }
    void Trim() {
        ++frame;measured=0;Forget();
        if(frame%4==0) {
            unsigned deleted=0;
            for(auto it=held.begin();it!=held.end() && deleted<128;) {
                if(frame-it->second.frame>8) { it=held.erase(it); ++deleted; }
                else ++it;
            }
        }
    }
    // The game fades a building out when it stands in front of the camera and
    // then draws it without depth. It is still there and keeps its shadow.
    struct Presence { unsigned first,last; };
    std::unordered_map<Piece,Presence,PieceHash> solid;
    void Forget() {
        // Moving parts leave a new place behind every frame. Drop those soon, or
        // they crowd out the buildings.
        if(frame%32)return;
        for(auto it=solid.begin();it!=solid.end();) {
            const unsigned gone=frame-it->second.last;
            it=gone>1200||(gone>4 && it->second.last-it->second.first<60)?solid.erase(it):std::next(it);
        }
    }
    // Local bounds of a draw, read once from static geometry.
    unsigned measured=0;
    const Extent* Measure(const Mesh& m) {
        auto it=held.find(m.vertices);
        if(it==held.end())return nullptr;
        const INT origin=m.call.base;const UINT first=m.call.minVertex,count=m.call.vertices;
        for(const auto& e:it->second.extents)if(e.base==origin && e.first==first && e.count==count)return &e;
        if(measured>=96 || it->second.extents.size()>=64)return nullptr;
        D3DVERTEXBUFFER_DESC info{};
        const size_t start=size_t(m.offset)+(INT64(origin)+first)*INT64(m.stride),bytes=size_t(count)*m.stride;
        if(!count || INT64(origin)+first<0 || FAILED(m.vertices->GetDesc(&info)) || info.Pool!=D3DPOOL_MANAGED ||
           (info.Usage&D3DUSAGE_DYNAMIC) || start+bytes>info.Size)return nullptr;
        void* data=nullptr;
        if(FAILED(m.vertices->Lock(UINT(start),UINT(bytes),&data,D3DLOCK_READONLY|D3DLOCK_NOSYSLOCK)) || !data)return nullptr;
        ++measured;
        float low[3]={1e30f,1e30f,1e30f},high[3]={-1e30f,-1e30f,-1e30f};
        for(UINT v=0;v<count;++v){
            float p[3];std::memcpy(p,static_cast<const BYTE*>(data)+size_t(v)*m.stride,12);
            for(int k=0;k<3;++k){low[k]=std::min(low[k],p[k]);high[k]=std::max(high[k],p[k]);}
        }
        m.vertices->Unlock();
        Extent e{origin,first,count,{},0};float size=0;
        for(int k=0;k<3;++k){e.centre[k]=(low[k]+high[k])*.5f;size+=(high[k]-low[k])*(high[k]-low[k]);}
        e.radius=std::sqrt(size)*.55f;
        if(!std::isfinite(e.radius+e.centre[0]+e.centre[1]+e.centre[2]))return nullptr;
        it->second.extents.push_back(e);
        return &it->second.extents.back();
    }
    void Place(Mesh& m) {
        const auto* e=Measure(m);
        if(!e)return;
        const auto& w=m.world;
        float scale=0;
        for(int i=0;i<3;++i)scale=std::max(scale,w.m[i][0]*w.m[i][0]+w.m[i][1]*w.m[i][1]+w.m[i][2]*w.m[i][2]);
        for(int k=0;k<3;++k)m.centre[k]=e->centre[0]*w.m[0][k]+e->centre[1]*w.m[1][k]+e->centre[2]*w.m[2][k]+w.m[3][k];
        m.radius=e->radius*std::sqrt(scale);
    }
    std::vector<Mesh> meshes;
    std::vector<SceneLight> effects;
    LightTracker flashes{{60.f,.05f,.05f,.28f}};
    std::vector<Radiance> ranking;
    std::vector<Disc> pool;
    std::array<Point,kLocalLights> lights{};
    XMFLOAT4X4 screenToShadow{},screenToRoof{};
    float cascade[4]{};
    float cameraPos[4]{};
    bool ready{};
    float mirrorHeight{};
    Logger logger;
    bool Init(IDirect3DDevice9* dev,HMODULE compiler,const std::filesystem::path& path,UINT w,UINT h,const Logger& log,const MaterialOptions& options) {
        d=dev;width=w;height=h;logger=log;
        D3DCAPS9 caps{};
        if (FAILED(d->GetDeviceCaps(&caps)) || caps.NumSimultaneousRTs<2 || caps.VertexShaderVersion<D3DVS_VERSION(3,0))return false;
        auto compile=reinterpret_cast<CompileFn>(GetProcAddress(compiler,"D3DCompile"));
        if (!compile) return false;
        auto file=path/L"geometry.hlsl";
        std::error_code ec;
        if(std::filesystem::file_size(file,ec)>(1<<20) || ec)return false;
        std::ifstream stream(file,std::ios::binary);
        std::string code((std::istreambuf_iterator<char>(stream)),{});
        auto build=[&](const char* entry,auto& shader) {
            constexpr bool vertex=std::is_same_v<std::decay_t<decltype(shader)>,Ref<IDirect3DVertexShader9>>;
            Ref<ID3DBlob> result,errors;
            if (FAILED(compile(code.data(),code.size(),"geometry.hlsl",nullptr,nullptr,entry,
                vertex?"vs_3_0":"ps_3_0",D3DCOMPILE_OPTIMIZATION_LEVEL1,0,&result,&errors))) {
                if(log && errors)log(std::string("geometry compile ")+entry+" "+static_cast<const char*>(errors->GetBufferPointer()));
                return false;
            }
            const auto bytes=static_cast<const DWORD*>(result->GetBufferPointer());
            if constexpr(vertex)return SUCCEEDED(d->CreateVertexShader(bytes,&shader));
            else return SUCCEEDED(d->CreatePixelShader(bytes,&shader));
        };
        if(!build("GeometryVS",geometryVS)||!build("GeometryPS",geometryPS)||!build("CasterVS",shadowVS)||
           !build("CasterPS",shadowPS)||!build("WaterVS",waterVS)||!build("WaterPS",waterPS)||
           !build("MirrorVS",mirrorVS)||!build("MirrorPS",mirrorPS))return false;
        if(!build("VeilPS",veilPS))veilPS.Reset();
        const D3DVERTEXELEMENT9 fields[]={
            {0,0,D3DDECLTYPE_FLOAT3,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
            {0,12,D3DDECLTYPE_FLOAT3,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_NORMAL,0},
            {0,24,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
        if(FAILED(d->CreateVertexDeclaration(fields,&declaration))||
            !normal.Make(d,w,h,D3DFMT_A16B16G16R16F)||!base.Make(d,w,h,D3DFMT_A16B16G16R16F)||
            !mirror.Make(d,w/2,h/2,D3DFMT_A8R8G8B8)||
            !shelter.Make(d,kShelter,kShelter,D3DFMT_R32F)||
            FAILED(d->CreateDepthStencilSurface(w/2,h/2,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&mirrorZ,nullptr))||
            !shadow.Make(d,kShadow*2,kShadow,D3DFMT_R32F)||!water.Make(d,w,h,D3DFMT_R32F)||
            FAILED(d->CreateDepthStencilSurface(w,h,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&zbuffer,nullptr))||
            FAILED(d->CreateDepthStencilSurface(kShadow*2,kShadow,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&shadowZ,nullptr))||
            FAILED(d->CreateTexture(1,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&white,nullptr)))return false;
        D3DLOCKED_RECT lock{};
        if(FAILED(white->LockRect(0,&lock,nullptr,0)))return false;
        *static_cast<DWORD*>(lock.pBits)=0xffffffff;white->UnlockRect(0);
        if(options.enabled && caps.NumSimultaneousRTs>=3) {
            // Materials are optional. Without them the plain surface pass remains.
            if(build("SurfacePS",surfacePS) && reference.Make(d,w,h,D3DFMT_A16B16G16R16F) && CreateGrain(d,&grain)) {
                refine=options;
                materials.Open(options.root,options.budget,options.trace,log);
            } else { surfacePS.Reset();reference={};grain.Reset();if(log)log("materials unavailable; plain surfaces retained"); }
        }
        meshes.reserve(3072); effects.reserve(256);ranking.reserve(1024);pool.reserve(256);
        return true;
    }

    static bool CopyGrid(float* into, const float* grid, size_t elements) {
        __try { std::memcpy(into,grid,elements*sizeof(float)); return true; }
        __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    void Terrain(const TerrainKey& key) {
        if (examined || !key.grid)return;
        examined=true;
        const UINT w=key.width,h=key.height;
        if (!w||!h||w>1024||h>1024||key.dx<=0||key.dz<=0)return;
        std::vector<float> data((w+1)*(h+1));
        if(!CopyGrid(data.data(),key.grid,data.size()))return;
        for (float v:data)if(!std::isfinite(v)||std::abs(v)>1e6f)return;
        const auto minmax=std::minmax_element(data.begin(),data.end());
        flatTerrain=(*minmax.second-*minmax.first)<6.f;
        flatLevel=(*minmax.second+*minmax.first)*.5f;
        struct Vertex { XMFLOAT3 p,n; float u,v; };
        std::vector<Vertex> vertices(data.size());
        std::vector<DWORD> triangles;triangles.reserve(w*h*6);
        for(UINT z=0;z<=h;z++)for(UINT x=0;x<=w;x++) {
            const UINT i=z*(w+1)+x;
            float a=data[x?i-1:i],b=data[x<w?i+1:i];
            float c=data[z?i-(w+1):i],e=data[z<h?i+w+1:i];
            auto& vert=vertices[i];
            vert.p={key.dx*(float(x)-w*.5f),data[i],key.dz*(h*.5f-float(z))};
            XMStoreFloat3(&vert.n,XMVector3Normalize(XMVectorSet((a-b)/key.dx,2.f,(e-c)/key.dz,0)));
            vert.u=float(x)/w;vert.v=float(z)/h;
            if(x<w && z<h)triangles.insert(triangles.end(),{i,i+1,i+w+1,i+1,i+w+2,i+w+1});
        }
        const UINT vb=UINT(vertices.size()*sizeof(Vertex)),ib=UINT(triangles.size()*sizeof(DWORD));
        if(FAILED(d->CreateVertexBuffer(vb,D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&terrainVertices,nullptr))||
           FAILED(d->CreateIndexBuffer(ib,D3DUSAGE_WRITEONLY,D3DFMT_INDEX32,D3DPOOL_DEFAULT,&terrainIndices,nullptr)))return;
        void* dest=nullptr;
        if(FAILED(terrainVertices->Lock(0,vb,&dest,0)))return;
        std::memcpy(dest,vertices.data(),vb);terrainVertices->Unlock();
        if(FAILED(terrainIndices->Lock(0,ib,&dest,0)))return;
        std::memcpy(dest,triangles.data(),ib);terrainIndices->Unlock();
        groundVertices=UINT(vertices.size());groundTriangles=UINT(triangles.size()/3);
        if(logger)logger("terrain surface: vertices="+std::to_string(groundVertices)+
                         " caster-triangles="+std::to_string(groundTriangles));
    }
    // Some native draws leave the previous object's world transform installed.
    // Their vertex program receives the transposed object-to-clip matrix at c0.
    // Check the perspective row first, then invert the camera matrix.
    bool Transform(XMFLOAT4X4& transform,bool& programmable,const Bindings& state) const {
        D3DMATRIX vp{},view{};
        if(FAILED(d->GetTransform(D3DTS_PROJECTION,&vp))||vp._34!=1 || vp._43>=0 || vp._43 < -300.f)return false;
        programmable=state.vs;
        if(!state.knownVS) {
            Ref<IDirect3DVertexShader9> shader;
            if(FAILED(d->GetVertexShader(&shader)))return false;
            programmable=shader!=nullptr;
        }
        if (!programmable) {
            D3DMATRIX wm{};
            if(FAILED(d->GetTransform(D3DTS_WORLD,&wm)))return false;
            transform=Store(Matrix(wm));
        } else {
            XMFLOAT4X4 constants;
            if(FAILED(d->GetVertexShaderConstantF(0,&constants._11,4))||
               FAILED(d->GetTransform(D3DTS_VIEW,&view)))return false;
            const XMMATRIX wvp=XMMatrixTranspose(XMLoadFloat4x4(&constants));
            const XMMATRIX recovered=XMMatrixMultiply(wvp,XMMatrixInverse(nullptr,Matrix(view)*Matrix(vp)));
            transform=Store(recovered);
        }
        if(!Finite(transform))return false;
        transform._14=transform._24=transform._34=0;transform._44=1;
        return true;
    }
    void Collect(const DrawCall& call) {
        ++stats.submitted;
        if(call.count==0 || call.type<D3DPT_TRIANGLELIST || call.type>D3DPT_TRIANGLEFAN)return;
        DWORD enabled=0,zw=0,blend=0,dest=0;
        d->GetRenderState(D3DRS_ZENABLE,&enabled);
        d->GetRenderState(D3DRS_ZWRITEENABLE,&zw);
        d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend);
        if(blend)d->GetRenderState(D3DRS_DESTBLEND,&dest);
        const bool additive=blend && dest==D3DBLEND_ONE;
        // Anything drawn without depth is an effect, unless it is a faded
        // building that was solid at the same place before.
        const bool faded=!zw && blend && !additive && !call.moving && call.indexed && !call.data && !solid.empty();
        if (!enabled||(!zw&&!additive&&!faded&&!call.moving)||(call.offscreen&&additive))return;
        DWORD fvf=0;
        d->GetFVF(&fvf);
        if ((fvf&D3DFVF_POSITION_MASK)==D3DFVF_XYZRHW)return;
        bool vs=false;
        XMFLOAT4X4 transform{};
        if (!Transform(transform,vs,call.state)) { ++stats.skipped;return; }
        if(additive) {
            ++stats.effects;
            if (effects.size()>=384)return;
            float x=transform._41,y=transform._42,z=transform._43;
            D3DMATERIAL9 m{};d->GetMaterial(&m);
            float r=m.Emissive.r,g=m.Emissive.g,b=m.Emissive.b;
            if (r+g+b<.1f) { r=m.Diffuse.r;g=m.Diffuse.g;b=m.Diffuse.b; }
            if(call.data && fvf==0x142 && call.stride==24 && call.vertices && call.vertices<=512 && call.minVertex==0) {
                // Immediate-mode effect billboards carry the actual vertex colour.
                const BYTE* bytes=static_cast<const BYTE*>(call.data);
                XMVECTOR sum=XMVectorZero();
                for(UINT v=0;v<call.vertices;++v) {
                    XMFLOAT3 pos;
                    std::memcpy(&pos,bytes+v*24,12);
                    sum=XMVectorAdd(sum,XMLoadFloat3(&pos));
                }
                XMFLOAT3 at;
                XMStoreFloat3(&at,XMVector3TransformCoord(XMVectorScale(sum,1.f/call.vertices),XMLoadFloat4x4(&transform)));
                x=at.x;y=at.y;z=at.z;
                DWORD diffuse=0;
                std::memcpy(&diffuse,bytes+12,4);
                r=float((diffuse>>16)&255)/255;g=float((diffuse>>8)&255)/255;b=float(diffuse&255)/255;
            }
            if(!std::isfinite(x+y+z+r+g+b) || std::abs(x)+std::abs(y)+std::abs(z)<.01f)return;
            if(std::max({r,g,b})-std::min({r,g,b})<.12f) {r=.46f;g=.51f;b=.62f;}
            const float power=call.count<=4?.065f:.20f;
            effects.push_back({{x,y,z},call.count>64?365.f:186.f,{r,g,b},power});
            return;
        }
        if(!call.indexed || call.data || meshes.size()>=kMaxBatches)return;
        if(fvf && fvf!=0x112)return;
        Mesh m;
        const Bindings& state=call.state;
        m.vertices=state.vb;m.indices=state.ib;m.stride=state.stride;m.offset=state.offset;
        Ref<IDirect3DVertexBuffer9> vb;Ref<IDirect3DIndexBuffer9> ib;
        if(!m.vertices){
            if(FAILED(d->GetStreamSource(0,&vb,&m.offset,&m.stride)))return;
            m.vertices=vb.Get();
        }
        if(!m.indices){
            if(FAILED(d->GetIndices(&ib))) return;
            m.indices=ib.Get();
        }
        if(!m.vertices || !m.indices || (m.stride!=32 && m.stride!=44))return;
        if(!fvf) {
            Ref<IDirect3DVertexDeclaration9> current;
            auto* decl=state.decl;
            if(!decl) {
                if(FAILED(d->GetVertexDeclaration(&current)))return;
                decl=current.Get();
            }
            D3DVERTEXELEMENT9 fields[MAXD3DDECLLENGTH+1]{};
            UINT n=MAXD3DDECLLENGTH+1;
            if(!decl || FAILED(decl->GetDeclaration(fields,&n)) || n<4 ||
               fields[0].Type!=D3DDECLTYPE_FLOAT3 || fields[0].Usage!=D3DDECLUSAGE_POSITION || fields[0].Offset ||
               fields[1].Type!=D3DDECLTYPE_FLOAT3 || fields[1].Usage!=D3DDECLUSAGE_NORMAL || fields[1].Offset!=12 ||
               fields[2].Usage!=D3DDECLUSAGE_TEXCOORD || fields[2].Offset!=24 || fields[2].Type!=D3DDECLTYPE_FLOAT2 ||
               fields[0].Stream || fields[1].Stream || fields[2].Stream)return;
        }
        m.call=call; m.world=transform;m.offscreen=call.offscreen;m.faded=faded;
        const Piece piece{m.vertices,call.base,call.start,call.count,{transform._41,transform._42,transform._43}};
        if(faded) {
            const auto known=solid.find(piece);
            if(known==solid.end() || known->second.last-known->second.first<60)return;
            known->second.last=frame;
            m.translucent=true;
        }
        XMVECTOR det;
        const auto inverse=XMMatrixInverse(&det,XMLoadFloat4x4(&transform));
        if(!(std::abs(XMVectorGetX(det))>1e-9f))return;
        m.normal=Store(XMMatrixTranspose(inverse));
        Ref<IDirect3DBaseTexture9> texture;
        if(state.hasTexture) m.texture=state.tex;
        else { d->GetTexture(0,&texture);m.texture=texture.Get(); }
        if (m.texture && m.texture->GetType()!=D3DRTYPE_TEXTURE)return;
        D3DMATERIAL9 mat{};d->GetMaterial(&mat);
        auto tint=mat.Diffuse;
        if(!std::isfinite(tint.r+tint.g+tint.b) || tint.r+tint.g+tint.b<.02f)tint={1,1,1,1};
        m.params[0]=std::clamp(tint.r,.08f,1.f);m.params[1]=std::clamp(tint.g,.08f,1.f);
        m.params[2]=std::clamp(tint.b,.08f,1.f);m.params[3]=blend?.36f:.01f;
        // Buildings between the camera and the player are drawn see-through.
        // They still cast shadows, but must not enter the solid surface buffer.
        if(blend) {
            float opacity=mat.Diffuse.a;
            bool painted=vs;    // whether the material decides how much shows
            for(DWORD stage=0;stage<2;++stage) {
                DWORD op=0,first=0,second=0,factor=0;
                d->GetTextureStageState(stage,D3DTSS_ALPHAOP,&op);
                if(op==D3DTOP_DISABLE)break;
                d->GetTextureStageState(stage,D3DTSS_ALPHAARG1,&first);
                d->GetTextureStageState(stage,D3DTSS_ALPHAARG2,&second);
                const bool uses=(first&D3DTA_SELECTMASK)==D3DTA_TFACTOR || (op!=D3DTOP_SELECTARG1 && (second&D3DTA_SELECTMASK)==D3DTA_TFACTOR);
                const auto paints=[&](DWORD arg){arg&=D3DTA_SELECTMASK;return arg==D3DTA_DIFFUSE || (!stage && arg==D3DTA_CURRENT);};
                painted=painted || (op!=D3DTOP_SELECTARG2 && paints(first)) || (op!=D3DTOP_SELECTARG1 && paints(second));
                if(uses && SUCCEEDED(d->GetRenderState(D3DRS_TEXTUREFACTOR,&factor)))
                    { opacity=std::min(opacity,float(factor>>24)/255.f);m.opacity=std::min(m.opacity,float(factor>>24)/255.f); }
            }
            m.translucent=m.translucent || opacity<.5f;
            m.veil=zw && m.translucent && !call.offscreen && !call.moving;
            if(painted)m.opacity=std::min(m.opacity,mat.Diffuse.a);
            if(m.opacity<.97f && !call.moving) {
                const auto known=solid.find(piece);
                m.settled=known!=solid.end() && known->second.last-known->second.first>=60;
                if(m.settled)known->second.last=frame;
            }
        }
        m.params[4]=std::clamp(mat.Power/96.f+.20f,.16f,.86f);
        if(vs)++stats.actorShaders;
        if(!Hold(m.vertices)||!Hold(m.indices)||!Hold(m.texture))return;
        if(!m.translucent && !call.moving) {
            if(const auto known=solid.find(piece);known!=solid.end())known->second.last=frame;
            else if(solid.size()<32768)solid.emplace(piece,Presence{frame,frame});
        }
        Place(m);
        if(m.offscreen)++stats.offscreen;
        if(m.faded)++stats.faded;
        meshes.push_back(std::move(m));
        ++stats.meshes;
    }

    void Lighting(const WorldFrame& f, FXMMATRIX view, CXMMATRIX inv) {
        const auto e=Store(inv);
        cameraPos[0]=e._41;cameraPos[1]=e._42;cameraPos[2]=e._43;cameraPos[3]=f.dt;
        ranking.clear();
        auto add=[&](const SceneLight& light) {
            auto pos=XMVectorSet(light.xyz[0],light.xyz[1],light.xyz[2],1);
            auto point=XMVector3TransformCoord(pos,view);
            if(XMVectorGetZ(point)<-light.radius)return;
            float dist=XMVectorGetX(XMVector3LengthSq(point));
            ranking.push_back({light,light.strength*light.radius*light.radius/(10000.f+dist)});
        };
        flashes.Update(effects,f.dt);
        for(const auto& t:flashes.Tracks()) {
            auto light=t.light;light.strength*=t.level;add(light);
        }
        if(f.lamps)for(auto& l:*f.lamps)add(l);
        std::sort(ranking.begin(),ranking.end(),[](auto& a,auto& b){return a.weight>b.weight;});
        lights={};
        // The last places go to lights of almost equal weight. Dim those, so
        // that two lights trading places never changes the picture at once.
        const float cut=ranking.size()>kLocalLights?ranking[kLocalLights].weight:0.f;
        for(auto& l:ranking) {
            auto& s=l.light;
            if(cut>0)s.strength*=std::clamp((l.weight/cut-1.f)*3.f,0.f,1.f);
            XMFLOAT3 point;
            XMStoreFloat3(&point,XMVector3TransformCoord(XMVectorSet(s.xyz[0],s.xyz[1],s.xyz[2],1),view));
            bool exists=false;
            for(UINT j=0;j<stats.nearLights;++j) {
                float* p=lights[j].p;
                float a=point.x-p[0],b=point.y-p[1],c=point.z-p[2];
                if(a*a+b*b+c*c<4.f){exists=true;break;}
            }
            if(exists)continue;
            auto& row=lights[stats.nearLights++];
            row={{point.x,point.y,point.z,1.f/s.radius},{s.rgb[0],s.rgb[1],s.rgb[2],s.strength}};
            if(stats.nearLights==kLocalLights)break;
        }
    }
    void Pass(const WorldFrame& f) {
        const XMMATRIX view=Matrix(f.view), inv=XMMatrixInverse(nullptr,view);
        const XMVECTOR sun=XMVector3Normalize(XMVectorSet(f.sun[0],f.sun[1],f.sun[2],0));
        const XMVECTOR up=std::abs(f.sun[1])>.985f?XMVectorSet(0,0,1,0):XMVectorSet(0,1,0,0);
        const auto rotation=XMMatrixLookToLH(XMVectorZero(),XMVectorNegate(sun),up);
        XMFLOAT3 eye,centres[2];
        XMStoreFloat3(&eye,XMVector3TransformCoord(XMVector3TransformCoord(XMVectorZero(),inv),rotation));
        XMMATRIX solar[2];
        constexpr float half[]={kNear,kFar};
        for(int i=0;i<2;++i) {
            const float texel=half[i]*2/kShadow;
            centres[i]={std::round(eye.x/texel)*texel,std::round(eye.y/texel)*texel,std::round(eye.z/8.f)*8.f};
            solar[i]=rotation*XMMatrixTranslation(-centres[i].x,-centres[i].y,-centres[i].z)*
                XMMatrixOrthographicLH(half[i]*2,half[i]*2,-kDepth,kDepth);
        }
        screenToShadow=Store(inv*solar[0]);
        cascade[0]=kNear/kFar;cascade[1]=(centres[0].x-centres[1].x)/kFar;
        cascade[2]=(centres[0].y-centres[1].y)/kFar;cascade[3]=kNear/(2*kDepth);
        // Which of the two maps need this mesh. The near map is used up to
        // 97 per cent of its width, so anything well inside it can skip the other.
        auto casts=[&](const Mesh& m,int map) {
            if(m.radius<0)return true;
            XMFLOAT3 p;XMStoreFloat3(&p,XMVector3TransformCoord(XMVectorSet(m.centre[0],m.centre[1],m.centre[2],1),rotation));
            const float x=std::abs(p.x-centres[map].x),y=std::abs(p.y-centres[map].y);
            if(std::max(x,y)>half[map]+m.radius)return false;
            return map==0 || std::max(std::abs(p.x-centres[0].x),std::abs(p.y-centres[0].y))+m.radius>kNear*.84f;
        };
        Lighting(f,view,inv);
        d->SetDepthStencilSurface(nullptr);
        for(DWORD i=1;i<4;++i)d->SetRenderTarget(i,nullptr);
        for(DWORD i=0;i<16;++i)d->SetTexture(i,nullptr);
        d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
        d->SetRenderState(D3DRS_COLORWRITEENABLE1,15);
        d->SetRenderState(D3DRS_COLORWRITEENABLE2,15);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
        d->SetRenderState(D3DRS_ZENABLE,TRUE);d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
        d->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
        d->SetRenderState(D3DRS_STENCILENABLE,FALSE); d->SetRenderState(D3DRS_FOGENABLE,FALSE);
        d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);d->SetRenderState(D3DRS_CLIPPLANEENABLE,0);
        d->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID); d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
        d->SetRenderState(D3DRS_DEPTHBIAS,0); d->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS,0);
        d->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
        d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
        d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
        d->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR);
        d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP);
        d->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP);
        d->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
        const bool refined=surfacePS!=nullptr;
        if(refined)for(DWORD i=0;i<4;++i) {
            d->SetSamplerState(i,D3DSAMP_MINFILTER,D3DTEXF_ANISOTROPIC);
            d->SetSamplerState(i,D3DSAMP_MAXANISOTROPY,8);
            d->SetSamplerState(i,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
            d->SetSamplerState(i,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR);
            d->SetSamplerState(i,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP);
            d->SetSamplerState(i,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP);
            d->SetSamplerState(i,D3DSAMP_SRGBTEXTURE,FALSE);
        }
        d->SetStreamSourceFreq(0,1);
        VertexMatrix(d,8,view); VertexMatrix(d,12,Matrix(f.projection));VertexMatrix(d,16,solar[0]);
        if (FAILED(d->SetVertexDeclaration(declaration.Get())))return;
        float nearest=std::numeric_limits<float>::max();
        bool reflect=false;
        if (f.water && !f.space) for(const auto& q:*f.water) {
            if(q.level>cameraPos[1])continue;
            const float dx=cameraPos[0]-q.x,dz=cameraPos[2]-q.z;
            const float rx=std::max(0.f,std::abs(dx*q.dirZ-dz*q.dirX)-q.extentX);
            const float rz=std::max(0.f,std::abs(dx*q.dirX+dz*q.dirZ)-q.extentZ);
            const float distance=rx*rx+rz*rz+std::pow((cameraPos[1]-q.level)*.26f,2.f);
            if(distance<nearest && distance<4500.f*4500.f) {
                mirrorHeight=q.level;nearest=distance;reflect=true;
            }
        }
        // Dry geometry remains matte. A wet flat terrain can use the
        // mirrored camera even where no native lake plane was declared.
        if(!f.space && flatTerrain && cameraPos[1]>flatLevel && f.wetness>.08f && nearest>640000.f) {
            reflect=true; mirrorHeight=flatLevel;
        }
        float reflection[]={mirrorHeight,0,0,0};
        d->SetVertexShaderConstantF(20,reflection,1);
        float sunDirection[]={f.sun[0],f.sun[1],f.sun[2],f.night?.23f:1.f};
        d->SetPixelShaderConstantF(26,sunDirection,1);
        const bool precipitation=!f.space && (f.rain>0 || f.wetness>.01f || f.snow);
        // Near shadow, far shadow, surfaces, mirror, roofs.
        for(int pass=0;pass<5;++pass) {
            const bool roof=pass==4,sunlit=pass<2,casting=sunlit || roof,mirroring=pass==3;
            if((mirroring&&!reflect)||(roof&&!precipitation)||(sunlit && !f.castShadows))continue;
            if(sunlit)VertexMatrix(d,16,solar[pass]);
            if(roof){
                // Vertical orthographic depth, independent of the sun. Snap to
                // a texel to keep rainfall stable while the camera moves.
                constexpr float cell=5.f;
                const auto top=XMMatrixLookToLH(XMVectorSet(std::round(cameraPos[0]/cell)*cell,
                    cameraPos[1],std::round(cameraPos[2]/cell)*cell,1),
                    XMVectorSet(0,-1,0,0),XMVectorSet(0,0,1,0))*
                    XMMatrixOrthographicLH(kShelter*cell,kShelter*cell,-9500.f,9500.f);
                screenToRoof=Store(inv*top);VertexMatrix(d,16,top);
            }
            d->SetDepthStencilSurface(nullptr);
            d->SetRenderTarget(1,nullptr);d->SetRenderTarget(2,nullptr);
            auto* rt=roof?shelter.surface.Get():casting?shadow.surface.Get():mirroring?mirror.surface.Get():normal.surface.Get();
            auto* ds=casting?shadowZ.Get():mirroring?mirrorZ.Get():zbuffer.Get();
            if(FAILED(d->SetRenderTarget(0,rt)) ||
               (pass==2 && (FAILED(d->SetRenderTarget(1,base.surface.Get())) ||
                    (refined && FAILED(d->SetRenderTarget(2,reference.surface.Get()))))) ||
               FAILED(d->SetDepthStencilSurface(ds)))return;
            const UINT size=roof?kShelter:kShadow;
            const D3DVIEWPORT9 vp{pass==1?kShadow:0,0,casting?size:mirroring?width/2:width,casting?size:mirroring?height/2:height,0,1};
            d->SetViewport(&vp);
            if(FAILED(d->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,casting?0xffffffff:0,1,0)))return;
            d->SetVertexShader(casting?shadowVS.Get():mirroring?mirrorVS.Get():geometryVS.Get());
            d->SetPixelShader(casting?shadowPS.Get():mirroring?mirrorPS.Get():refined?surfacePS.Get():geometryPS.Get());
            const bool detailed=refined && pass==2;
            constexpr float intact[4]{};
            if(detailed)d->SetTexture(3,grain.Get());
            if(groundTriangles && !mirroring && !roof) {
                VertexMatrix(d,0,XMMatrixIdentity()); VertexMatrix(d,4,XMMatrixIdentity());
                const float params[]={0,0,0,0,-1,0,0,0};
                d->SetPixelShaderConstantF(24,params,2);d->SetTexture(0,white.Get());
                if(detailed){d->SetPixelShaderConstantF(100,intact,1);const float plain[]={0,0,0,0,0,.55f,0,0};d->SetPixelShaderConstantF(27,plain,2);d->SetTexture(1,white.Get());d->SetTexture(2,white.Get());}
                d->SetStreamSource(0,terrainVertices.Get(),0,32);d->SetIndices(terrainIndices.Get());
                if(SUCCEEDED(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,groundVertices,0,groundTriangles))){
                    if(casting)++stats.shadowDraws;
                    else ++stats.materialDraws;
                }
            }
            for(auto& m:meshes) {
                if((m.translucent || m.offscreen) && !casting)continue;
                // A hidden unit fades the same way. Its shadow must go as well.
                const bool unit=casting && m.opacity<.97f && f.part && f.part(&m.world._11,false);
                if(m.faded && f.part && f.part(&m.world._11,false))continue;
                // A building the camera looks through still stands there. Units and
                // effects cast only as much shadow as there is to see of them.
                const float shown=casting && !m.call.moving && (unit || !m.settled)?std::clamp(m.opacity,0.f,1.f):1.f;
                if(shown<.03f)continue;
                if(sunlit && !casts(m,pass)){++stats.shadowSkips;continue;}
                d->SetVertexShaderConstantF(0,&m.world._11,4);
                if(!casting)d->SetVertexShaderConstantF(4,&m.normal._11,4);
                if(casting){float params[8];std::memcpy(params,m.params,sizeof params);params[7]=shown>=.97f?0:1-shown;d->SetPixelShaderConstantF(24,params,2);}
                else d->SetPixelShaderConstantF(24,m.params,2);
                d->SetTexture(0,m.texture?m.texture:white.Get());
                if(detailed) {
                    const PartDamage* part=f.part?f.part(&m.world._11,true):nullptr;
                    const auto fine=materials.Find(m.texture,part!=nullptr);
                    d->SetTexture(1,fine.surface?fine.surface:white.Get());
                    d->SetTexture(2,fine.color?fine.color:white.Get());
                    const float detail[]={fine.width?1.f/fine.width:0.f,fine.height?1.f/fine.height:0.f,
                        fine.surface?1.f:0.f,fine.color?1.f:0.f, part?1.f:0.f,1,0,0};
                    d->SetPixelShaderConstantF(27,detail,2);
                    if(part) {
                        ++stats.unitParts;
                        const unsigned wounds=unsigned(part->state[0]);
                        d->SetPixelShaderConstantF(100,part->state,1);
                        if(wounds){d->SetPixelShaderConstantF(101,part->wounds[0],wounds*3);++stats.wounded;}
                    }else d->SetPixelShaderConstantF(100,intact,1);
                    if(fine.color||fine.surface)++stats.refined;
                }
                if(FAILED(d->SetStreamSource(0,m.vertices,m.offset,m.stride)) ||
                   FAILED(d->SetIndices(m.indices)))continue;
                if(SUCCEEDED(m.call.Draw(d))) {
                    if(roof)++stats.shelterDraws;
                    else if(casting)++stats.shadowDraws;
                    else if(mirroring)++stats.mirrorDraws;
                    else ++stats.materialDraws;
                }
            }
        }
        d->SetDepthStencilSurface(nullptr);d->SetRenderTarget(1,nullptr);d->SetRenderTarget(2,nullptr);
        for(DWORD i=1;i<4;++i)d->SetTexture(i,nullptr);
        Veil();
        if(FAILED(d->SetRenderTarget(0,water.surface.Get())))return;
        d->SetRenderState(D3DRS_ZENABLE,FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
        if(FAILED(d->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0)))return;
        pool.clear();
        if(f.water && !f.space) {
            for(auto& q:*f.water) {
                if(q.level>cameraPos[1]+1.f)continue;
                for(int k:{0,1,2,2,1,3}) {
                    const float x=(k&1)?q.extentX:-q.extentX;
                    const float z=(k&2)?q.extentZ:-q.extentZ;
                    pool.push_back({q.x+x*q.dirZ+z*q.dirX,q.level,q.z-x*q.dirX+z*q.dirZ});
                }
            }
        }
        if(!pool.empty()) {
            d->SetFVF(D3DFVF_XYZ);d->SetVertexShader(waterVS.Get());d->SetPixelShader(waterPS.Get());
            if(SUCCEEDED(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST,UINT(pool.size()/3),pool.data(),sizeof(Disc))))
                stats.waterPlanes=UINT(pool.size()/6);
        }
        ready=true;
    }
    // A cloaked unit or a building the camera looks through still writes depth.
    void Veil() {
        if(!veilPS || std::none_of(meshes.begin(),meshes.end(),[](const Mesh& m){return m.veil;}))return;
        if(FAILED(d->SetRenderTarget(0,base.surface.Get())) || FAILED(d->SetDepthStencilSurface(zbuffer.Get())))return;
        const D3DVIEWPORT9 vp{0,0,width,height,0,1};d->SetViewport(&vp);
        d->SetVertexShader(geometryVS.Get());d->SetPixelShader(veilPS.Get());
        d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);d->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);d->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);
        d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
        for(auto& m:meshes) {
            if(!m.veil)continue;
            d->SetVertexShaderConstantF(0,&m.world._11,4);d->SetVertexShaderConstantF(4,&m.normal._11,4);
            d->SetPixelShaderConstantF(24,m.params,2);d->SetTexture(0,m.texture?m.texture:white.Get());
            if(SUCCEEDED(d->SetStreamSource(0,m.vertices,m.offset,m.stride)) && SUCCEEDED(d->SetIndices(m.indices)) && SUCCEEDED(m.call.Draw(d)))++stats.veils;
        }
        d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
        d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);d->SetDepthStencilSurface(nullptr);
    }
    void Bind() {
        const float surface[]={ready && surfacePS?1.f:0.f,0,0,0};
        d->SetPixelShaderConstantF(92,surface,1);
        if(!ready)return;
        d->SetPixelShaderConstantF(31,cameraPos,1);
        d->SetPixelShaderConstantF(32,&screenToShadow._11,4);
        d->SetPixelShaderConstantF(94,cascade,1);
        const float precipitation[]={stats.shelterDraws?1.f:0.f,0,0,0};
        d->SetPixelShaderConstantF(85,&screenToRoof._11,4);
        d->SetPixelShaderConstantF(89,precipitation,1);
        float use[]={stats.materialDraws?1.f:0.f,stats.shadowDraws?1.f:0.f,
                     float(stats.nearLights),float(stats.waterPlanes)};
        d->SetPixelShaderConstantF(36,use,1);
        float mirrorParams[]={mirrorHeight,stats.mirrorDraws?1.f:0.f,2.f/width,2.f/height};
        d->SetPixelShaderConstantF(38,mirrorParams,1);
        d->SetTexture(12,mirror.texture.Get());
        d->SetSamplerState(12,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
        d->SetSamplerState(12,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
        d->SetSamplerState(12,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
        d->SetSamplerState(12,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
        d->SetSamplerState(12,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
        d->SetSamplerState(12,D3DSAMP_SRGBTEXTURE,FALSE);
        d->SetPixelShaderConstantF(40,lights[0].p,kLocalLights*2);
        IDirect3DTexture9* inputs[]={normal.texture.Get(),base.texture.Get(),shadow.texture.Get(),water.texture.Get(),shelter.texture.Get()};
        for(unsigned i=0;i<5;++i) {
            DWORD slot=i==4?15:i+5;
            d->SetTexture(slot,inputs[i]);
            d->SetSamplerState(slot,D3DSAMP_MINFILTER,D3DTEXF_POINT);
            d->SetSamplerState(slot,D3DSAMP_MAGFILTER,D3DTEXF_POINT);
            d->SetSamplerState(slot,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
            d->SetSamplerState(slot,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
            d->SetSamplerState(slot,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
            d->SetSamplerState(slot,D3DSAMP_SRGBTEXTURE,FALSE);
        }
    }
    WorldStats Survey() const {
        auto result=stats;
        result.materialsReady=materials.Ready();result.materialMiB=UINT(materials.Resident()>>20);
        if(!ready)return result;
        auto read=[&](const Attachment& rt,int kind) {
            D3DSURFACE_DESC info{};rt.surface->GetDesc(&info);
            Ref<IDirect3DSurface9> copy;
            if(FAILED(d->CreateOffscreenPlainSurface(info.Width,info.Height,info.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) ||
               FAILED(d->GetRenderTargetData(rt.surface.Get(),copy.Get())))return;
            D3DLOCKED_RECT lock{};
            if(FAILED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)))return;
            for(UINT y=0;y<info.Height;y+=8){
                auto* row=static_cast<const BYTE*>(lock.pBits)+lock.Pitch*y;
                for(UINT x=0;x<info.Width;x+=8) {
                    if(kind==0)result.surfaceSamples+=reinterpret_cast<const WORD*>(row)[x*4+3]>0;
                    else if(kind==1)result.shadowSamples+=reinterpret_cast<const float*>(row)[x]<.999f;
                    else if(kind==2)result.waterSamples+=reinterpret_cast<const float*>(row)[x]>0.f;
                    else if(kind==3)result.mirrorSamples+=reinterpret_cast<const DWORD*>(row)[x]>0;
                    else result.shelterSamples+=reinterpret_cast<const float*>(row)[x]<.999f;
                }
            }
            copy->UnlockRect();
        };
        read(normal,0);read(shadow,1);read(water,2);
        if(stats.mirrorDraws)read(mirror,3);
        if(stats.shelterDraws)read(shelter,4);
        return result;
    }
};

World::World()=default;
World::~World()=default;
void World::Reset(){impl_.reset();}
bool World::Create(IDirect3DDevice9* d,HMODULE compiler,const std::filesystem::path& path,UINT w,UINT h,const Logger& log,const MaterialOptions& options){
    auto candidate=std::make_unique<Impl>();
    if(!candidate->Init(d,compiler,path,w,h,log,options))return false;
    impl_=std::move(candidate);
    return true;
}
void World::Begin(){
    if(impl_){Finish();impl_->Trim();if(impl_->surfacePS)impl_->materials.Begin(impl_->d);impl_->stats={};impl_->ready=false;}
}
void World::Finish(){
    if(impl_){impl_->meshes.clear();impl_->effects.clear();}
}
void World::Terrain(const TerrainKey& k){if(impl_)impl_->Terrain(k);}
void World::Record(const DrawCall& call){
    if(impl_)impl_->Collect(call);
}
void World::Render(const WorldFrame& args){
    if(impl_)impl_->Pass(args);
}
IDirect3DTexture9* World::Reference() const{return impl_ && impl_->ready && impl_->surfacePS?impl_->reference.texture.Get():nullptr;}
void World::Bind(){if(impl_)impl_->Bind();}
WorldStats World::Stats(bool readback) const{
    return impl_?(readback?impl_->Survey():impl_->stats):WorldStats{};
}
}
