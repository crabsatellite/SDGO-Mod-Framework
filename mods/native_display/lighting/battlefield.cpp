#include "battlefield.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <random>
#include <unordered_map>
#include <utility>
#include <vector>

namespace native_display {
using namespace sdgo::graphics;
namespace {
using NodeWorld=const float*(__thiscall*)(void*);
// Name, position, scale, forward, up. A finished effect removes itself.
using CreateEffect=void*(__cdecl*)(const char*,Point3,Point3,Point3,Point3);
struct NativeVertex { float x,y,z,nx,ny,nz,u,v; };
struct Group { std::uint32_t start,triangles,material; };
static_assert(sizeof(NativeVertex)==32 && sizeof(Group)==12);
struct Unit { std::uint32_t object{}; int health{}, maximum{}; const void* model{}; float position[3]{}; };
struct Node { std::uint32_t index{}; const NativeVertex* vertices{}; const std::uint16_t* indices{}; unsigned vertexCount{}, faceCount{}; float world[16]{}; };
struct HitMessage { const void* unit{}; std::uint32_t object{}, attacker{}; int damage{}; std::uint8_t reaction{}, weapon{}, type{}, guarded{}; float direction[3]{}; float stun{}, power{}; };
// Particle descriptions in the engine's own text form. Its text reader opens
// plain files, but knows no texture key and leaves the first instance without
// its record table. It does register the description by name, so the file is
// read once here, given stock textures, and then created by name like any
// packed effect. The extension keeps the engine from reading the text again.
struct EffectFile { const char* name; const wchar_t* path; std::initializer_list<const wchar_t*> textures; };
const EffectFile kSmoke{"..\\sdgo\\mods\\native_display\\effects\\wound-smoke.fx",
    L"fxrs\\..\\sdgo\\mods\\native_display\\effects\\wound-smoke.fx",{L"txrs\\0101.txr",L"txrs\\0101.txr"}};
const EffectFile kSparks{"..\\sdgo\\mods\\native_display\\effects\\wound-sparks.fx",
    L"fxrs\\..\\sdgo\\mods\\native_display\\effects\\wound-sparks.fx",{L"txrs\\1637.txr",L"txrs\\0022.txr"}};
const EffectFile kDust{"..\\sdgo\\mods\\native_display\\effects\\collapse-dust.fx",
    L"fxrs\\..\\sdgo\\mods\\native_display\\effects\\collapse-dust.fx",{L"txrs\\0101.txr",L"txrs\\0026.txr"}};
struct NativeString { union { wchar_t text[8]; const wchar_t* data; }; std::uint32_t length, capacity; };
static_assert(sizeof(NativeString)==24);
constexpr unsigned kUnits=64, kNodes=256, kVisible=2048;

template<class T> T Read(const void* base, std::size_t offset) { T v; std::memcpy(&v,static_cast<const BYTE*>(base)+offset,sizeof v); return v; }

const void *modelVtable, *observedVtable, *meshVtable;
NodeWorld nodeWorld;
using SetTexture=bool(__thiscall*)(void*,const NativeString*);
CreateEffect createEffect;
SetTexture setTexture;
struct EffectReader {
    void* (__thiscall* construct)(void*);
    bool (__thiscall* read)(void*,const NativeString*);
    std::uint32_t (__thiscall* find)(void*,const NativeString*);
    BYTE* const* library;
} effectReader;
void* siteOriginal;
constexpr DWORD defaultMxcsr=0x1F80;
// Only the game thread runs the message handler and the renderer.
HitMessage pending[32];
unsigned pendingCount;

void __stdcall ObserveHit(const BYTE* unit, const BYTE* message) {
    __try {
        if (!unit || !message || pendingCount>=std::size(pending)) return;
        HitMessage hit;
        hit.unit=unit; hit.object=Read<std::uint32_t>(unit,4);
        hit.damage=Read<int>(message,0x14);
        hit.reaction=message[0x18]; hit.weapon=message[0x19]; hit.type=message[0x1A]; hit.guarded=message[0x48];
        std::memcpy(hit.direction,message+0x1C,12);
        hit.stun=Read<float>(message,0x38); hit.attacker=Read<std::uint32_t>(message,0x3C);
        hit.power=float(Read<std::int16_t>(message,0x46));
        pending[pendingCount++]=hit;
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
}
__declspec(naked) void HitSite() {
    __asm { pushfd } __asm { pushad } __asm { mov eax,esp }
    __asm { sub esp,210h } __asm { and esp,0FFFFFFF0h }
    __asm { mov [esp+200h],eax } __asm { fxsave [esp] }
    __asm { fninit } __asm { ldmxcsr dword ptr [defaultMxcsr] } __asm { cld }
    __asm { push esi } __asm { push ebx } __asm { call ObserveHit } __asm { fxrstor [esp] }
    __asm { mov esp,[esp+200h] } __asm { popad } __asm { popfd }
    __asm { jmp dword ptr [siteOriginal] }
}
NativeString Name(const wchar_t* text) {
    NativeString name{}; name.data=text;
    name.length=name.capacity=std::uint32_t(wcslen(text)); return name;
}
bool Register(const EffectFile& file) {
    const auto path=Name(file.path);
    if (auto* library=*effectReader.library)
        if (effectReader.find(Read<void*>(Read<BYTE*>(library,4),0xC),&path)) return true;
    // This instance only holds the reference that keeps the description.
    auto* reader=static_cast<BYTE*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,0xB54));
    if (!reader || !effectReader.construct(reader) || !effectReader.read(reader,&path)) return false;
    auto* shared=Read<BYTE*>(reader,0x11C);
    auto* const* begin=shared?Read<BYTE* const*>(shared,0x3C):nullptr;
    if (!begin || std::size_t(Read<BYTE* const*>(shared,0x40)-begin)!=file.textures.size()) return false;
    for (std::size_t i=0;i<file.textures.size();++i) {
        const auto texture=Name(file.textures.begin()[i]);
        if (!setTexture(begin[i],&texture)) return false;
    }
    return true;
}
bool Spawn(const EffectFile& file, Point3 at, float size, Point3 forward, Point3 up) {
    __try {
        return Register(file) && createEffect(file.name,at,{size,size,size},forward,up);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
unsigned ScanUnits(const void* document, Unit* out) {
    unsigned count=0;
    __try {
        if (!document) return 0;
        for (const std::size_t list:{0x48u,0x70u,0x7Cu}) {
            auto* head=Read<void**>(document,list);
            if (!head) continue;
            unsigned guard=0;
            for (auto* node=static_cast<void**>(head[0]);node && node!=head && guard++<1024 && count<kUnits;node=static_cast<void**>(node[0])) {
                const auto* unit=static_cast<const BYTE*>(node[2]);
                if (!unit) continue;
                Unit item; item.object=Read<std::uint32_t>(unit,4);
                if (!item.object) continue;
                bool known=false;
                for (unsigned i=0;i<count;++i) known|=out[i].object==item.object;
                if (known) continue;
                item.model=Read<void*>(unit,0x34);
                const auto* scene=Read<const BYTE*>(unit,8);
                const auto* record=Read<const BYTE*>(unit,0x9C4);
                if (!item.model || !scene || !record || !Read<std::uint32_t>(record,0)) continue;
                item.health=unit[0x1C]?0:Read<int>(unit,0x38); item.maximum=Read<int>(unit,0x3C);
                std::memcpy(item.position,scene+0x88,12);
                out[count++]=item;
            }
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return count;
}
// The objects the camera sees in this frame. A pointer that is listed here is
// alive; anything else is not touched.
unsigned ScanVisible(const void* document, const void** out) {
    __try {
        if (!document) return 0;
        const int count=Read<int>(document,0x1EB0);
        if (count<=0 || count>int(kVisible)) return 0;
        std::memcpy(out,static_cast<const BYTE*>(document)+0x1EB4,count*sizeof(void*));
        return unsigned(count);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
unsigned ScanNodes(void* model, Node* out) {
    unsigned count=0;
    __try {
        const void* table=Read<void*>(model,0);
        if (table!=modelVtable && table!=observedVtable) return 0;
        const auto begin=Read<std::uintptr_t>(model,0x124),end=Read<std::uintptr_t>(model,0x128);
        if (!begin || end<begin || (end-begin)%4 || end-begin>4096*4) return 0;
        const auto total=unsigned((end-begin)/4);
        for (unsigned i=0;i<total && count<kNodes;++i) {
            auto* node=reinterpret_cast<BYTE* const*>(begin)[i];
            if (!node || Read<void*>(node,0)!=meshVtable || node[0x108] || Read<void*>(node,0x118)!=model) continue;
            const auto* common=Read<const BYTE*>(node,0x11C);
            if (!common || Read<std::uint32_t>(common,0x70)!=2) continue;
            Node item; item.index=i;
            item.vertexCount=Read<std::uint32_t>(common,0xA4); item.faceCount=Read<std::uint32_t>(common,0xA8);
            item.vertices=Read<const NativeVertex*>(common,0x34); item.indices=Read<const std::uint16_t*>(common,0x58);
            if (!item.vertices || !item.indices || !item.vertexCount || item.vertexCount>65535 || !item.faceCount || item.faceCount>65535 ||
                Read<std::uint32_t>(common,0x38)<item.vertexCount || Read<std::uint32_t>(common,0x5C)<item.faceCount*3) continue;
            const auto* world=nodeWorld(node);
            if (!world) continue;
            std::memcpy(item.world,world,64);
            bool finite=true;
            for (float v:item.world) finite&=std::isfinite(v)!=0;
            if (finite) out[count++]=item;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return count;
}
bool CopyMesh(const Node& node, Point3* points, std::uint16_t* indices) {
    __try {
        for (unsigned i=0;i<node.vertexCount;++i) points[i]={node.vertices[i].x,node.vertices[i].y,node.vertices[i].z};
        std::memcpy(indices,node.indices,node.faceCount*6);
        for (unsigned i=0;i<node.faceCount*3;++i) if (indices[i]>=node.vertexCount) return false;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
struct MatrixKey {
    std::array<float,16> m{};
    bool operator==(const MatrixKey& o) const { return !std::memcmp(m.data(),o.m.data(),64); }
};
struct MatrixHash {
    std::size_t operator()(const MatrixKey& k) const {
        std::uint32_t h=2166136261u, bits;
        for (const int i:{0,5,6,12,13,14}) { std::memcpy(&bits,&k.m[i],4); h=(h^bits)*16777619u; }
        return h^(h>>15);
    }
};
float Length(Point3 v) { return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); }
Point3 Scaled(Point3 v,float s) { return {v.x*s,v.y*s,v.z*s}; }
Point3 Sum(Point3 a,Point3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
Point3 Cross(Point3 a,Point3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
}

struct Battlefield::Impl {
    struct Drawn { PartDamage damage; std::uint32_t object{}; };
    struct Leaking { std::uint32_t object{}; Leak leak; float size{}; bool spark{}; };
    struct Clock { float smoke{}, spark{}; bool seen{}; };
    struct Mesh { Point3 low, high; };
    std::unordered_map<std::uint32_t,UnitDamage> units;
    // Buildings that were hit, and the blows not yet marked on them.
    struct Structure { const void* model{}; UnitDamage damage; std::vector<Collapse::Strike> blows; int health{}, maximum{}; };
    std::unordered_map<std::uint32_t,Structure> structures;
    std::vector<const void*> visible=std::vector<const void*>(kVisible);
    std::unordered_map<MatrixKey,Drawn,MatrixHash> parts;
    std::unordered_map<std::uint32_t,Clock> clocks;
    std::vector<Leaking> leaks;
    std::vector<Collapse::Dust> clouds;
    bool dustless{};
    std::vector<Unit> scan=std::vector<Unit>(kUnits);
    std::vector<Node> nodes=std::vector<Node>(kNodes);
    // Bounds only depend on shared mesh data. The size guards address reuse.
    std::unordered_map<const void*,std::pair<unsigned,Mesh>> bounds;
    std::minstd_rand random{1979};
    const SdgoApi* api{}; SdgoMod* mod{};
    ULONGLONG start=GetTickCount64();
    unsigned frame{}, traced{};
    const void* document{};
    bool trace{}, wounds{};
    // Decide during the frame, while the parts are known; create afterwards.
    // A unit that was not drawn solid in the last frame is out of view or
    // hidden, and its wounds must not give it away.
    void Plan(const Unit& unit, UnitDamage& state, unsigned count, float now) {
        auto& clock=clocks[unit.object];
        const bool seen=std::exchange(clock.seen,false);
        const float wear=state.Wear();
        if (!seen || unit.health<=0 || state.Empty() || leaks.size()>=6) return;
        const float rates[]={SmokeRate(wear),SparkRate(wear)};
        float* due[]={&clock.smoke,&clock.spark};
        std::vector<Part> body;
        for (int k=0;k<2;++k) {
            if (!rates[k] || now<*due[k]) continue;
            *due[k]=now+Random(.6f,1.4f)/rates[k];
            if (body.empty()) body=Describe(count);
            float low=1e9f,high=-1e9f;
            for (const auto& p:body) { const float y=ToWorld(p.world,Scaled(Sum(p.low,p.high),.5f)).y; low=std::min(low,y); high=std::max(high,y); }
            Leaking item; item.object=unit.object; item.spark=k==1; item.size=std::clamp((high-low)/100.f,.3f,3.f);
            if (state.Open(unsigned(random()),body,now,item.leak)) leaks.push_back(item);
        }
    }
    float Random(float low,float high) { return low+(high-low)*float(random()-random.min())/float(random.max()-random.min()); }

    std::vector<Part> Describe(unsigned count) {
        std::vector<Part> result; result.reserve(count);
        std::vector<Point3> points; std::vector<std::uint16_t> indices;
        for (unsigned i=0;i<count;++i) {
            const auto& node=nodes[i];
            auto found=bounds.find(node.vertices);
            if (found==bounds.end() || found->second.first!=node.vertexCount) {
                points.resize(node.vertexCount); indices.resize(node.faceCount*3);
                if (!CopyMesh(node,points.data(),indices.data())) continue;
                Mesh box{{1e9f,1e9f,1e9f},{-1e9f,-1e9f,-1e9f}};
                for (const auto& p:points) {
                    box.low={std::min(box.low.x,p.x),std::min(box.low.y,p.y),std::min(box.low.z,p.z)};
                    box.high={std::max(box.high.x,p.x),std::max(box.high.y,p.y),std::max(box.high.z,p.z)};
                }
                if (bounds.size()>4096) bounds.clear();
                found=bounds.insert_or_assign(node.vertices,std::pair{node.vertexCount,box}).first;
            }
            Part part; part.node=node.index; std::memcpy(part.world.data(),node.world,64);
            part.low=found->second.second.low; part.high=found->second.second.high;
            result.push_back(part);
        }
        return result;
    }
    // The first armour the blow meets on its way through the unit.
    bool Trace(unsigned count, Point3 origin, Point3 direction, Point3& point) {
        float best=1e9f; std::vector<Point3> points; std::vector<std::uint16_t> indices;
        for (unsigned i=0;i<count;++i) {
            const auto& node=nodes[i];
            std::array<float,16> world; std::memcpy(world.data(),node.world,64);
            const auto box=bounds.find(node.vertices);
            Point3 o,d;
            if (box==bounds.end() || !ToLocal(world,origin,true,o) || !ToLocal(world,direction,false,d)) continue;
            float enter=0,leave=1e9f; const auto& b=box->second.second;
            const float os[]={o.x,o.y,o.z},ds[]={d.x,d.y,d.z},lo[]={b.low.x,b.low.y,b.low.z},hi[]={b.high.x,b.high.y,b.high.z};
            for (int k=0;k<3;++k) {
                if (std::abs(ds[k])<1e-9f) { if (os[k]<lo[k]||os[k]>hi[k]) leave=-1; continue; }
                float a=(lo[k]-os[k])/ds[k],c=(hi[k]-os[k])/ds[k]; if (a>c) std::swap(a,c);
                enter=std::max(enter,a); leave=std::min(leave,c);
            }
            if (enter>leave || enter>best) continue;
            points.resize(node.vertexCount); indices.resize(node.faceCount*3);
            if (!CopyMesh(node,points.data(),indices.data())) continue;
            for (unsigned t=0;t<node.faceCount;++t) {
                float distance;
                if (HitTriangle(o,d,points[indices[t*3]],points[indices[t*3+1]],points[indices[t*3+2]],distance) && distance<best) best=distance;
            }
        }
        if (best>=1e9f) return false;
        point=Sum(origin,Scaled(direction,best));
        return true;
    }
    void Mark(Structure& building, const Collapse::Strike& blow, unsigned count, float now) {
        const auto body=Describe(count);
        if (body.empty()) return;
        Point3 direction=blow.direction; const float length=Length(direction);
        if (!(length>1e-4f)) return;
        direction=Scaled(direction,1/length);
        Impact mark; mark.direction=direction; mark.from=mark.to=blow.at;
        Point3 point{};
        if (Trace(count,Sum(blow.at,Scaled(direction,-90)),direction,point) && Length(Sum(point,Scaled(blow.at,-1)))<180) mark.from=mark.to=point;
        const float share=blow.maximum>0?float(std::max(blow.damage,0))/float(blow.maximum):.05f;
        if (blow.weapon==1) {
            mark.kind=WoundKind::Slash; mark.radius=5;
            const Point3 side=Cross(direction,{0,1,0}); const float l=Length(side);
            const Point3 along=Sum(Scaled(side,26/std::max(l,1e-3f)),{0,Random(-22,22),0});
            mark.to=Sum(mark.from,along); mark.from=Sum(mark.from,Scaled(along,-1));
        } else { mark.kind=WoundKind::Blast; mark.radius=std::clamp(std::sqrt(share)*80,14.f,46.f); }
        building.damage.Add(mark,body,now);
    }
    void Buildings(const void* doc, float now) {
        if (structures.empty()) return;
        const unsigned shown=ScanVisible(doc,visible.data());
        for (auto& [object,building]:structures) {
            if (std::find(visible.begin(),visible.begin()+shown,building.model)==visible.begin()+shown) continue;
            const unsigned count=ScanNodes(const_cast<void*>(building.model),nodes.data());
            if (!count) continue;
            for (const auto& blow:std::exchange(building.blows,{})) Mark(building,blow,count,now);
            for (unsigned n=0;n<count;++n) {
                MatrixKey key; std::memcpy(key.m.data(),nodes[n].world,64);
                auto& part=parts[key];
                building.damage.Describe(nodes[n].index,now,part.damage);
                // Concrete chars, but does not glow like molten armour.
                for (unsigned w=0;w<PartDamage::kWounds;++w) part.damage.wounds[w*3+2][3]*=.15f;
                part.object=object;
            }
            if (createEffect) { Unit unit; unit.object=object; unit.health=building.health; unit.maximum=building.maximum; Plan(unit,building.damage,count,now); }
        }
    }
    void Land(const HitMessage& hit, const Unit& unit, unsigned unitCount, unsigned count, float now) {
        if (hit.damage<=0 && !hit.guarded) return;
        const auto body=Describe(count);
        if (body.empty()) return;
        // Weigh the visible body, not the reference point at its feet.
        Point3 centre{},low{1e9f,1e9f,1e9f},high{-1e9f,-1e9f,-1e9f}; float total=0;
        for (const auto& part:body) {
            const Point3 p=ToWorld(part.world,Scaled(Sum(part.low,part.high),.5f));
            const float weight=Length({part.high.x-part.low.x,part.high.y-part.low.y,part.high.z-part.low.z});
            centre=Sum(centre,Scaled(p,weight)); total+=weight;
            low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
            high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
        }
        centre=Scaled(centre,1/std::max(total,1e-6f));
        const float height=std::clamp(high.y-low.y,8.f,400.f);
        Point3 direction{hit.direction[0],hit.direction[1],hit.direction[2]};
        float distance=-1; Point3 attacker{};
        for (unsigned i=0;i<unitCount;++i) if (scan[i].object==hit.attacker && hit.attacker!=hit.object) {
            attacker={scan[i].position[0]-unit.position[0],scan[i].position[1]-unit.position[1],scan[i].position[2]-unit.position[2]};
            distance=Length(attacker);
        }
        // Prefer the straight line from the attacker: knock-back is often flat.
        if (distance>1) direction=Scaled(attacker,-1/distance);
        float size=Length(direction);
        if (!(size>1e-4f) || !std::isfinite(size)) { const float a=Random(0,6.2831853f); direction={std::cos(a),-.15f,std::sin(a)}; size=Length(direction); }
        direction=Scaled(direction,1/size);
        // The message names the weapon: 1 melee, 2 shooting, 3 explosive. A
        // knock-down reaction from a shot is a heavy or special attack.
        const float share=unit.maximum>0?float(std::max(hit.damage,0))/float(unit.maximum):.05f;
        Impact mark; mark.direction=direction;
        const float force=std::clamp(std::sqrt(share)*2.2f,.35f,1.35f);
        if (hit.guarded) { mark.kind=WoundKind::Scuff; mark.radius=height*.045f*force; }
        else if (hit.weapon==1) { mark.kind=WoundKind::Slash; mark.radius=height*.030f*(.8f+force*.4f); }
        else if (hit.weapon==3 || hit.reaction || share>.16f) { mark.kind=WoundKind::Blast; mark.radius=height*.12f*force; }
        else if (share>.045f) { mark.kind=WoundKind::Melt; mark.radius=height*.055f*force; }
        else { mark.kind=WoundKind::Chip; mark.radius=height*.030f; }
        const Point3 right=[&]{ Point3 r=Cross(direction,{0,1,0}); const float l=Length(r); return l>1e-3f?Scaled(r,1/l):Point3{1,0,0}; }();
        const Point3 up=Cross(right,direction);
        bool landed=false; Point3 point{};
        for (int attempt=0;attempt<5 && !landed;++attempt) {
            const float spread=height*(.26f-.05f*attempt);
            const Point3 aim=Sum(centre,Sum(Scaled(right,Random(-spread,spread)),Scaled(up,Random(-spread,spread))));
            landed=Trace(count,Sum(aim,Scaled(direction,-height*3)),direction,point);
        }
        if (!landed) return;
        mark.from=mark.to=point;
        if (mark.kind==WoundKind::Slash) {
            const float angle=Random(-.95f,.95f)+(Random(0,1)<.5f?0:3.1415927f),half=height*Random(.16f,.27f);
            const Point3 along=Sum(Scaled(right,std::cos(angle)),Scaled(up,std::sin(angle)));
            mark.from=Sum(point,Scaled(along,-half)); mark.to=Sum(point,Scaled(along,half));
        }
        units[hit.object].Add(mark,body,now);
        if (trace && traced<80) {
            ++traced;
            api->Log(mod,SDGO_LOG_INFO,"damage: unit=%u by=%u loss=%d/%d reaction=%u weapon=%u type=%u guard=%u stun=%.2f power=%.0f distance=%.0f height=%.0f mark=%u wounds=%u",
                hit.object,hit.attacker,hit.damage,unit.maximum,hit.reaction,hit.weapon,hit.type,hit.guarded,hit.stun,hit.power,distance,height,unsigned(mark.kind),units[hit.object].Count());
        }
    }
};
Battlefield::Battlefield()=default;
Battlefield::~Battlefield()=default;
bool Battlefield::Install(const SdgoApi* api, SdgoMod* mod, bool trace, bool wounds) {
    modelVtable=api->Symbol(mod,"native_display.model_vtable");
    observedVtable=api->Symbol(mod,"native_display.model_obs_vtable");
    meshVtable=api->Symbol(mod,"native_display.rigid_mesh_vtable");
    nodeWorld=reinterpret_cast<NodeWorld>(api->Symbol(mod,"native_display.node_world"));
    createEffect=reinterpret_cast<CreateEffect>(api->Symbol(mod,"native_display.create_effect"));
    setTexture=reinterpret_cast<SetTexture>(api->Symbol(mod,"native_display.effect_texture"));
    effectReader.construct=reinterpret_cast<decltype(effectReader.construct)>(api->Symbol(mod,"native_display.effect_construct"));
    effectReader.read=reinterpret_cast<decltype(effectReader.read)>(api->Symbol(mod,"native_display.effect_read"));
    effectReader.find=reinterpret_cast<decltype(effectReader.find)>(api->Symbol(mod,"native_display.effect_find"));
    effectReader.library=static_cast<BYTE* const*>(api->Symbol(mod,"native_display.effect_library"));
    if (!setTexture || !effectReader.construct || !effectReader.read || !effectReader.find || !effectReader.library)
        createEffect=nullptr;
    if (!modelVtable || !observedVtable || !meshVtable || !nodeWorld) return false;
    if (wounds && (api->size<offsetof(SdgoApi,HookSite)+sizeof(api->HookSite) || !api->HookSite ||
        !api->HookSite(mod,"native_display.unit_hit",reinterpret_cast<void*>(&HitSite),&siteOriginal))) return false;
    impl_=std::make_unique<Impl>(); impl_->api=api; impl_->mod=mod; impl_->trace=trace; impl_->wounds=wounds;
    return true;
}
void Battlefield::Frame(void* document) {
    if (!impl_) return;
    auto& s=*impl_;
    ++s.frame; s.parts.clear();
    if (document!=s.document) { s.units.clear(); s.structures.clear(); s.clocks.clear(); s.leaks.clear(); s.bounds.clear(); s.document=document; }
    const float now=float((GetTickCount64()-s.start)%86400000)*.001f;
    const unsigned count=ScanUnits(document,s.scan.data());
    for (unsigned i=0;i<count;++i) {
        const auto& unit=s.scan[i];
        const unsigned nodes=ScanNodes(const_cast<void*>(unit.model),s.nodes.data());
        if (!nodes) continue;
        auto& state=s.units[unit.object];
        if (state.model!=unit.model) { state.Clear(); state.model=unit.model; }
        state.lastFrame=s.frame;
        for (unsigned h=0;h<pendingCount;++h) if (pending[h].object==unit.object) s.Land(pending[h],unit,count,nodes,now);
        state.Health(unit.health,unit.maximum);
        for (unsigned n=0;n<nodes;++n) {
            MatrixKey key; std::memcpy(key.m.data(),s.nodes[n].world,64);
            auto& part=s.parts[key];
            state.Describe(s.nodes[n].index,now,part.damage);
            part.object=unit.object;
            if (!s.wounds) part.damage.state[1]=0;
        }
        if (s.wounds && createEffect) s.Plan(unit,state,nodes,now);
    }
    pendingCount=0;
    if (s.wounds) s.Buildings(document,now);
    if (s.frame%256==0) for (auto u=s.units.begin();u!=s.units.end();) { if (s.frame-u->second.lastFrame>600) u=s.units.erase(u); else ++u; }
}
void Battlefield::Emit() {
    if (!impl_) return;
    auto& s=*impl_;
    for (const auto& cloud:std::exchange(s.clouds,{}))
        // The puffs face the camera. Level ground would cut them in a straight
        // line, so they start above it.
        if (!createEffect || !Spawn(kDust,{cloud.at.x,cloud.at.y+cloud.size*.8f,cloud.at.z},cloud.size*.05f,{0,1,0},{1,0,0})) {
            if (createEffect && !std::exchange(s.dustless,true)) s.api->Log(s.mod,SDGO_LOG_WARN,"collapse dust unavailable: the effect could not be created");
            break;
        }
    if (!createEffect) s.leaks.clear();
    for (const auto& item:s.leaks) {
        const Point3 up=std::abs(item.leak.away.y)<.9f?Point3{0,1,0}:Point3{1,0,0};
        const float size=item.size;
        if (Spawn(item.spark?kSparks:kSmoke,item.leak.at,size,item.leak.away,up)) continue;
        s.api->Log(s.mod,SDGO_LOG_WARN,"wound smoke and sparks stopped: the effect could not be created");
        createEffect=nullptr;
        break;
    }
    s.leaks.clear();
}
void Battlefield::Strike(std::vector<Collapse::Strike> strikes) {
    if (!impl_ || !impl_->wounds) return;
    for (auto& strike:strikes) {
        if (strike.destroyed) { impl_->structures.erase(strike.object); impl_->clocks.erase(strike.object); continue; }
        if (impl_->structures.size()>=128 && !impl_->structures.count(strike.object)) continue;
        auto& building=impl_->structures[strike.object];
        if (building.model!=strike.model) { building={}; building.model=strike.model; }
        building.health=strike.health; building.maximum=strike.maximum;
        building.damage.Health(strike.health,strike.maximum);
        building.blows.push_back(strike);
    }
}
void Battlefield::Dust(std::vector<Collapse::Dust> clouds) { if (impl_) impl_->clouds.insert(impl_->clouds.end(),clouds.begin(),clouds.end()); }
void Battlefield::Reset() { pendingCount=0; if (impl_) { impl_->parts.clear(); impl_->units.clear(); impl_->structures.clear(); impl_->clocks.clear(); impl_->leaks.clear(); impl_->clouds.clear(); impl_->bounds.clear(); impl_->document=nullptr; } }
const PartDamage* Battlefield::Find(const float* world, bool visible) const {
    if (!impl_ || impl_->parts.empty()) return nullptr;
    MatrixKey key; std::memcpy(key.m.data(),world,64);
    const auto it=impl_->parts.find(key);
    if (it==impl_->parts.end()) return nullptr;
    if (visible) impl_->clocks[it->second.object].seen=true;
    return &it->second.damage;
}
unsigned Battlefield::Parts() const { return impl_?unsigned(impl_->parts.size()):0; }
unsigned Battlefield::Wounds() const {
    unsigned n=0; if (impl_) for (const auto& u:impl_->units) n+=u.second.Count(); return n;
}
}
