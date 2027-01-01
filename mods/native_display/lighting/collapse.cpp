#include "collapse.h"
#include "terrain.h"
#include <DirectXMath.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace native_display {
using namespace sdgo::graphics;
using namespace DirectX;
namespace {
template<class T> using Ref=Microsoft::WRL::ComPtr<T>;
using Message=void(__thiscall*)(void*,const void*);
using Construct=void*(__thiscall*)(void*);
using Sort=void(__thiscall*)(void*);
constexpr SIZE_T kQueueBytes=0x20008;
constexpr unsigned kIndices=65535;
constexpr std::size_t kBuildings=6;
constexpr float kFarthest=6500.f;
constexpr DWORD kFormat=D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1;
Message original;
Construct construct;
Sort sortQueue;
BYTE* queue;

template<class T> T Read(const void* base, SIZE_T offset) { T v; std::memcpy(&v,static_cast<const BYTE*>(base)+offset,sizeof v); return v; }
template<class... A> void Call(void* object, SIZE_T slot, A... arguments) {
    reinterpret_cast<void(__thiscall*)(void*,A...)>(Read<void*>(Read<void*>(object,0),slot))(object,arguments...);
}
struct Skin {
    Ref<IDirect3DBaseTexture9> texture;
    D3DMATERIAL9 material{};
    DWORD test{}, reference{}, function{}, lighting{};
};
struct Building {
    Rubble rubble;
    std::vector<Skin> skins;
    Ref<IDirect3DVertexBuffer9> vertices;
};
// The game keeps static geometry in video memory and, next to it, the copy it
// was read into. Only that copy is read here.
struct Shape { const void *vb{}, *ib{}; const RubbleVertex* vertices{}; const std::uint16_t* indices{}; unsigned vertexCount{}, indexCount{}; };
const void *modelVtable, *observedVtable, *meshVtable;
unsigned Shapes(const void* model, Shape* out, unsigned most) {
    unsigned count=0;
    __try {
        const void* table=Read<void*>(model,0);
        if (table!=modelVtable && table!=observedVtable) return 0;
        const auto begin=Read<std::uintptr_t>(model,0x124),end=Read<std::uintptr_t>(model,0x128);
        if (!begin || end<begin || (end-begin)%4 || end-begin>4096*4) return 0;
        for (auto at=begin;at<end && count<most;at+=4) {
            const auto* node=*reinterpret_cast<const BYTE* const*>(at);
            if (!node || Read<void*>(node,0)!=meshVtable) continue;
            const auto* common=Read<const BYTE*>(node,0x11C);
            if (!common) continue;
            Shape s; s.vb=Read<void*>(common,0x2C); s.ib=Read<void*>(common,0x50);
            s.vertices=Read<const RubbleVertex*>(common,0x34); s.vertexCount=Read<std::uint32_t>(common,0x38);
            s.indices=Read<const std::uint16_t*>(common,0x58); s.indexCount=Read<std::uint32_t>(common,0x5C);
            if (s.vb && s.ib && s.vertices && s.indices && s.vertexCount && s.vertexCount<=65536 && s.indexCount && s.indexCount<=400000) out[count++]=s;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return count;
}
bool CopyTriangles(const Shape& shape, const DrawCall& call, RubbleVertex* out) {
    __try {
        if (UINT64(call.start)+UINT64(call.count)*3>shape.indexCount) return false;
        for (UINT i=0;i<call.count*3;++i) {
            const INT64 index=INT64(call.base)+shape.indices[call.start+i];
            if (index<0 || index>=shape.vertexCount) return false;
            out[i]=shape.vertices[index];
        }
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The draws of one object, read while the game submits it to a private list.
struct Capture { std::vector<RubbleSurface> surfaces; std::vector<Skin> skins; std::vector<Shape> shapes; std::size_t triangles{}; unsigned draws{}, foreign{}; bool failed{}; };
Capture* capturing;

bool Transform(IDirect3DDevice9* d, XMMATRIX& out) {
    Ref<IDirect3DVertexShader9> shader;
    if (FAILED(d->GetVertexShader(&shader))) return false;
    D3DMATRIX m{};
    if (!shader) {
        if (FAILED(d->GetTransform(D3DTS_WORLD,&m))) return false;
        out=XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m));
    } else {
        XMFLOAT4X4 c; D3DMATRIX v{},p{};
        if (FAILED(d->GetVertexShaderConstantF(0,&c._11,4)) || FAILED(d->GetTransform(D3DTS_VIEW,&v)) || FAILED(d->GetTransform(D3DTS_PROJECTION,&p))) return false;
        out=XMMatrixTranspose(XMLoadFloat4x4(&c))*XMMatrixInverse(nullptr,
            XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&v))*XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&p)));
    }
    XMFLOAT4X4 f; XMStoreFloat4x4(&f,out);
    for (const auto& row:f.m) for (float value:row) if (!std::isfinite(value)) return false;
    return true;
}
HRESULT Take(IDirect3DDevice9* d, const DrawCall& call) {
    auto& c=*capturing;
    if (c.failed || call.data || !call.indexed || call.type!=D3DPT_TRIANGLELIST || !call.count || call.count>20000) return D3D_OK;
    DWORD depth=0; d->GetRenderState(D3DRS_ZWRITEENABLE,&depth);
    if (!depth) return D3D_OK;
    Ref<IDirect3DVertexBuffer9> vb; Ref<IDirect3DIndexBuffer9> ib; UINT offset=0,stride=0;
    if (FAILED(d->GetStreamSource(0,&vb,&offset,&stride)) || FAILED(d->GetIndices(&ib)) || !vb || !ib || (stride!=32 && stride!=44)) return D3D_OK;
    ++c.draws;
    const auto shape=std::find_if(c.shapes.begin(),c.shapes.end(),[&](const Shape& x) { return x.vb==vb.Get() && x.ib==ib.Get(); });
    if (shape==c.shapes.end() || offset || stride!=32) { ++c.foreign; return D3D_OK; }
    XMMATRIX world;
    if (!Transform(d,world)) return D3D_OK;
    const XMMATRIX turn=XMMatrixTranspose(XMMatrixInverse(nullptr,world));
    RubbleSurface surface; surface.triangles.resize(call.count*3);
    if (!CopyTriangles(*shape,call,surface.triangles.data())) { ++c.foreign; return D3D_OK; }
    for (auto& v:surface.triangles) {
        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(&v.p),XMVector3TransformCoord(XMLoadFloat3(reinterpret_cast<const XMFLOAT3*>(&v.p)),world));
        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(&v.n),XMVector3Normalize(XMVector3TransformNormal(XMLoadFloat3(reinterpret_cast<const XMFLOAT3*>(&v.n)),turn)));
    }
    Skin skin;
    d->GetTexture(0,&skin.texture); d->GetMaterial(&skin.material);
    skin.material.Diffuse.a=1;
    d->GetRenderState(D3DRS_ALPHATESTENABLE,&skin.test); d->GetRenderState(D3DRS_ALPHAREF,&skin.reference);
    d->GetRenderState(D3DRS_ALPHAFUNC,&skin.function); d->GetRenderState(D3DRS_LIGHTING,&skin.lighting);
    c.triangles+=call.count; c.failed=c.triangles>20000 || c.surfaces.size()>=64;
    c.surfaces.push_back(std::move(surface)); c.skins.push_back(std::move(skin));
    return D3D_OK;
}
bool Collect(void* model, void* camera, Collapse::DrawQueue draw) {
    __try {
        construct(queue);
        Call(model,0x38,camera);
        Call(model,0x34,queue);
        if (Read<int>(queue,0x20004)<=0) return false;
        sortQueue(queue); draw(queue);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { capturing->failed=true; return false; }
}
struct Blow { Point3 at, direction; int damage{}; unsigned weapon{}; };
struct Note { std::uint32_t object{}; int health{}, maximum{}; void *model{},*camera{}; float box[6]{}, eye[3]{}; Blow blow; bool dead{}; };
bool ReadBlow(const BYTE* message, Blow& out) {
    __try { out.direction=Read<Point3>(message,0x1C); out.at=Read<Point3>(message,0x28); out.damage=Read<int>(message,0x14); out.weapon=message[0x19]; return std::isfinite(out.at.x+out.at.y+out.at.z+out.direction.x+out.direction.y+out.direction.z); }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadBlock(const BYTE* block, BYTE** document, Note& out) {
    __try {
        out.object=Read<std::uint32_t>(block,4); out.model=Read<void*>(block,0x34); out.dead=block[0x1C]!=0;
        out.health=Read<int>(block,0x38); out.maximum=Read<int>(block,0x3C);
        if (!out.model || !document || !*document) return false;
        out.camera=Read<void*>(*document,0x82C8);
        if (!out.camera) return false;
        std::memcpy(out.box,static_cast<const BYTE*>(out.model)+0xBC,24);
        std::memcpy(out.eye,static_cast<const BYTE*>(out.camera)+0x88,12);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadView(BYTE** document, Point3& eye, Point3& player) {
    __try {
        auto* doc=document?*document:nullptr; if (!doc) return false;
        auto* camera=Read<BYTE*>(doc,0x82C8); if (!camera) return false;
        eye=Read<Point3>(camera,0x88);
        auto* unit=Read<BYTE*>(doc,0x88); auto* scene=unit?Read<BYTE*>(unit,8):nullptr;
        player=scene?Read<Point3>(scene,0x88):eye;
        return std::isfinite(eye.x+eye.y+eye.z+player.x+player.y+player.z);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
std::uint16_t Kind(const void* message) {
    __try { return message?Read<std::uint16_t>(message,0):0; } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool CopyHeights(float* into, const float* grid, std::size_t count) {
    __try { std::memcpy(into,grid,count*4); return true; } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}

struct Collapse::Impl {
    const SdgoApi* api{}; SdgoMod* mod{}; WorldDevice* facade{}; DrawQueue draw{}; BYTE** document{};
    void* renderer{}; IDirect3DDevice9* device{};
    TerrainKey terrain{}; bool ground{}, weightless{}, trace{}, fall{};
    std::vector<Building> buildings;
    std::vector<Dust> dust;
    std::vector<Strike> strikes;
    std::unordered_map<std::uint32_t,Blow> blows;
    Ref<IDirect3DIndexBuffer9> indices;
    ULONGLONG attached{};

    bool Indices() {
        if (indices) return true;
        void* data=nullptr;
        if (FAILED(device->CreateIndexBuffer(kIndices*2,D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_MANAGED,&indices,nullptr)) || FAILED(indices->Lock(0,0,&data,0))) { indices.Reset(); return false; }
        for (unsigned i=0;i<kIndices;++i) static_cast<std::uint16_t*>(data)[i]=std::uint16_t(i);
        indices->Unlock();
        return true;
    }
    Rubble::Ground Heights() const {
        if (!ground || !terrain.grid || terrain.width>1024 || terrain.height>1024 || !(terrain.dx>0) || !(terrain.dz>0)) return {};
        auto data=std::make_shared<std::vector<float>>(std::size_t(terrain.width+1)*(terrain.height+1));
        if (!CopyHeights(data->data(),terrain.grid,data->size())) return {};
        const int w=int(terrain.width),h=int(terrain.height); const float dx=terrain.dx,dz=terrain.dz;
        return [data,w,h,dx,dz](float x,float z) {
            const float gx=std::clamp(x/dx+w*.5f,0.f,w-.001f),gz=std::clamp(h*.5f-z/dz,0.f,h-.001f);
            const int i=int(gx),j=int(gz); const float u=gx-i,v=gz-j; const auto* row=data->data()+std::size_t(j)*(w+1)+i;
            return (row[0]*(1-u)+row[1]*u)*(1-v)+(row[w+1]*(1-u)+row[w+2]*u)*v;
        };
    }
    // True when the falling pieces are on their way.
    bool Fall(const Note& note) {
        if (!renderer || !device || !construct || !sortQueue || buildings.size()>=kBuildings || capturing) return false;
        // Joining a running battle replays what fell before. That is history.
        if (GetTickCount64()-attached<4000) return false;
        const Point3 middle{(note.box[0]+note.box[3])*.5f,(note.box[1]+note.box[4])*.5f,(note.box[2]+note.box[5])*.5f};
        const float dx=middle.x-note.eye[0],dy=middle.y-note.eye[1],dz=middle.z-note.eye[2];
        if (!(dx*dx+dy*dy+dz*dz<kFarthest*kFarthest)) return false;
        Capture capture; capture.shapes.resize(256);
        capture.shapes.resize(Shapes(note.model,capture.shapes.data(),256));
        if (capture.shapes.empty()) return false;
        capturing=&capture;
        Ref<IDirect3DStateBlock9> before;
        bool collected=false;
        if (SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL,&before)) && SUCCEEDED(before->Capture())) {
            const bool running=facade->Attached();
            WorldDevice::Handler handler{};
            if (running) handler=facade->Swap(Take);
            if (running || facade->Begin(renderer,device,Take)) collected=Collect(note.model,note.camera,draw);
            if (running) facade->Swap(handler); else facade->End();
            before->Apply(); facade->Forget();
        }
        capturing=nullptr;
        if (!collected || capture.failed || capture.surfaces.empty()) {
            if (trace) api->Log(mod,SDGO_LOG_INFO,"collapse: object=%u not shown (collected=%d failed=%d surfaces=%u draws=%u foreign=%u shapes=%u)",note.object,collected,capture.failed,unsigned(capture.surfaces.size()),capture.draws,capture.foreign,unsigned(capture.shapes.size()));
            return false;
        }
        RubbleSettings settings; settings.seed=note.object*2654435761u; settings.weightless=weightless;
        settings.hit=note.blow.at; settings.push=note.blow.direction;
        if (std::abs(settings.hit.x)+std::abs(settings.hit.y)+std::abs(settings.hit.z)<1e-3f) settings.hit={middle.x,note.box[1],middle.z};
        for (const auto& other:buildings) if (other.rubble.Age()<6) settings.most=18;
        Building b; b.skins=std::move(capture.skins);
        if (!b.rubble.Break(capture.surfaces,settings,Heights()) || !Indices()) return false;
        const auto& v=b.rubble.Vertices(); void* data=nullptr;
        if (FAILED(device->CreateVertexBuffer(UINT(v.size()*sizeof v[0]),D3DUSAGE_WRITEONLY,kFormat,D3DPOOL_MANAGED,&b.vertices,nullptr)) ||
            FAILED(b.vertices->Lock(0,0,&data,0))) return false;
        std::memcpy(data,v.data(),v.size()*sizeof v[0]); b.vertices->Unlock();
        if (trace) api->Log(mod,SDGO_LOG_INFO,"collapse: object=%u surfaces=%u triangles=%u pieces=%u drawn=%u size=%.0fx%.0fx%.0f",note.object,unsigned(capture.surfaces.size()),
            unsigned(capture.triangles),unsigned(b.rubble.Chunks().size()),unsigned(v.size()/3),note.box[3]-note.box[0],note.box[4]-note.box[1],note.box[5]-note.box[2]);
        buildings.push_back(std::move(b));
        // Storeys of a tower are separate buildings. Whichever goes first, all
        // of them end up on the ground.
        for (bool again=true;again;) {
            again=false;
            for (auto& upper:buildings) for (const auto& lower:buildings) if (&upper!=&lower && upper.rubble.Lose(lower.rubble)) again=true;
        }
        return true;
    }
    bool Receive(const BYTE* block, const void* message) {
        const auto kind=Kind(message);
        if (kind!=2 && kind!=0xC) return false;
        Note note;
        if (!ReadBlock(block,document,note) || !note.object) return false;
        if (kind==0xC) {
            Blow blow; if (!ReadBlow(static_cast<const BYTE*>(message),blow)) return false;
            if (blows.size()>512) blows.clear();
            blows[note.object]=blow;
            if (strikes.size()<32) strikes.push_back({note.object,note.model,blow.at,blow.direction,blow.damage,note.health-blow.damage,note.maximum,blow.weapon,false});
            return false;
        }
        if (const auto blow=blows.find(note.object);blow!=blows.end()) { note.blow=blow->second; blows.erase(blow); }
        strikes.push_back({note.object,note.model}); strikes.back().destroyed=true;
        return fall && !note.dead && Fall(note);
    }
};
namespace {
// One battle at a time; the message handler is a plain native function.
bool (*receive)(const BYTE*, const void*);
// The stock fragments are a flat animation of the whole building. They would
// stand inside the pieces, so this one object is destroyed without them.
wchar_t* Fragments(void* block) {
    __try { auto* record=Read<BYTE*>(block,0x9E4); return record?reinterpret_cast<wchar_t*>(record+0xE5):nullptr; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
void __fastcall OnMessage(void* block, void*, const void* message) {
    auto* name=receive && receive(static_cast<const BYTE*>(block),message)?Fragments(block):nullptr;
    wchar_t first=0;
    if (name) { std::memcpy(&first,name,2); std::memset(name,0,2); }
    original(block,message);
    if (name) std::memcpy(name,&first,2);
}
}
Collapse::Collapse()=default;
Collapse::~Collapse()=default;
bool Collapse::Install(const SdgoApi* api, SdgoMod* mod, bool trace, WorldDevice* facade, DrawQueue draw, BYTE** document, bool fall) {
    construct=reinterpret_cast<Construct>(api->Symbol(mod,"native_display.render_queue"));
    sortQueue=reinterpret_cast<Sort>(api->Symbol(mod,"native_display.render_queue_sort"));
    modelVtable=api->Symbol(mod,"native_display.model_vtable"); observedVtable=api->Symbol(mod,"native_display.model_obs_vtable");
    meshVtable=api->Symbol(mod,"native_display.rigid_mesh_vtable");
    if (!construct || !sortQueue || !modelVtable || !observedVtable || !meshVtable || !facade || !draw || !document) return false;
    if (!queue) queue=static_cast<BYTE*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,kQueueBytes));
    if (!queue || !api->HookCode(mod,"native_display.block_message",reinterpret_cast<void*>(&OnMessage),reinterpret_cast<void**>(&original))) return false;
    static Impl* active;
    impl_=std::make_unique<Impl>();
    impl_->api=api; impl_->mod=mod; impl_->trace=trace; impl_->facade=facade; impl_->draw=draw; impl_->document=document; impl_->fall=fall;
    active=impl_.get();
    receive=[](const BYTE* block,const void* message) { return active->Receive(block,message); };
    return true;
}
void Collapse::Attach(void* renderer, IDirect3DDevice9* device, const TerrainKey* terrain, bool weightless) {
    if (!impl_) return;
    auto& s=*impl_;
    const bool moved=terrain && (terrain->grid!=s.terrain.grid || terrain->width!=s.terrain.width || terrain->flags!=s.terrain.flags);
    if (s.device!=device || s.renderer!=renderer || moved) { s.buildings.clear(); s.blows.clear(); s.dust.clear(); s.strikes.clear(); s.attached=GetTickCount64(); }
    s.renderer=renderer; s.device=device; s.ground=terrain!=nullptr; s.weightless=weightless;
    if (terrain) s.terrain=*terrain;
}
void Collapse::Advance(float seconds) {
    if (!impl_) return;
    auto& s=*impl_;
    Point3 eye,player; const bool view=!s.buildings.empty() && ReadView(s.document,eye,player);
    for (auto b=s.buildings.begin();b!=s.buildings.end();) {
        const bool alive=b->rubble.Step(seconds);
        if (view) b->rubble.Reveal(eye,player,seconds);
        for (const auto& p:b->rubble.TakePuffs()) if (s.dust.size()<24) s.dust.push_back({p.at,p.size});
        b=alive?std::next(b):s.buildings.erase(b);
    }
}
void Collapse::Draw() {
    if (!impl_ || impl_->buildings.empty() || !impl_->device) return;
    auto& s=*impl_; auto* d=static_cast<IDirect3DDevice9*>(s.facade);
    Ref<IDirect3DStateBlock9> before;
    if (FAILED(s.device->CreateStateBlock(D3DSBT_ALL,&before)) || FAILED(before->Capture())) return;
    d->SetVertexShader(nullptr); d->SetPixelShader(nullptr); d->SetFVF(kFormat);
    d->SetRenderState(D3DRS_ZENABLE,TRUE); d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE); d->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE); d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE); d->SetRenderState(D3DRS_NORMALIZENORMALS,TRUE);
    d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE); d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE); d->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1); d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
    d->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0); d->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
    d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE); d->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP); d->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP);
    d->SetIndices(s.indices.Get());
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA); d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    for (int veiled=0;veiled<2;++veiled) for (const auto& b:s.buildings) {
        d->SetStreamSource(0,b.vertices.Get(),0,sizeof(RubbleVertex));
        for (const auto& c:b.rubble.Chunks()) {
            if (c.gone || (c.veil>0)!=(veiled!=0)) continue;
            if (veiled) {
                d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE); d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
                d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TFACTOR);
                d->SetRenderState(D3DRS_TEXTUREFACTOR,DWORD((.94f-.79f*c.veil)*255)<<24|0xFFFFFF);
            }
            D3DMATRIX world{}; b.rubble.Place(c,&world.m[0][0]);
            d->SetTransform(D3DTS_WORLD,&world);
            for (const auto& part:c.parts) {
                const auto& skin=b.skins[part.surface];
                d->SetTexture(0,skin.texture.Get()); d->SetMaterial(&skin.material);
                d->SetRenderState(D3DRS_LIGHTING,skin.lighting);
                d->SetRenderState(D3DRS_ALPHATESTENABLE,skin.test && !veiled); d->SetRenderState(D3DRS_ALPHAREF,skin.reference); d->SetRenderState(D3DRS_ALPHAFUNC,skin.function);
                for (unsigned done=0;done<part.count;done+=kIndices) {
                    const unsigned n=std::min(part.count-done,kIndices);
                    s.facade->DrawMoving(INT(part.start+done),n);
                }
            }
        }
    }
    before->Apply(); s.facade->Forget();
}
std::vector<Collapse::Dust> Collapse::TakeDust() { return impl_?std::exchange(impl_->dust,{}):std::vector<Dust>{}; }
std::vector<Collapse::Strike> Collapse::TakeStrikes() { return impl_?std::exchange(impl_->strikes,{}):std::vector<Strike>{}; }
void Collapse::Lost() {
    if (!impl_) return;
    auto& s=*impl_;
    s.buildings.clear(); s.dust.clear(); s.strikes.clear(); s.blows.clear(); s.indices.Reset(); s.renderer=nullptr; s.device=nullptr;
}
unsigned Collapse::Falling() const { return impl_?unsigned(impl_->buildings.size()):0; }
}
