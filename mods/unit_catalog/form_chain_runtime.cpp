#include <windows.h>
#include <intrin.h>
#include <cstring>
#include <map>
#include <vector>
#include <utility>
#include "sdgo/unit_form_models.h"
#include "sdgo/unit_transform_recovery.h"
#include "form_chain_runtime.h"
#include "stage_runtime.h"
#include "combat_mechanics_runtime.h"
#include "conditional_form_runtime.h"

// Static PE export for authoring compatibility checks; readers do not execute
// the DLL. Old single-extra-model runtimes must not publish general graphs.
extern "C" __declspec(dllexport) const struct {
    char magic[8];std::uint32_t size,version,capacity,cached,reuse,cleanup;
} SdgoUnitDirectedFormsCapabilityV1={{'S','D','G','O','D','I','R','1'},32,1,64,
    static_cast<std::uint32_t>(sdgo::unit_form_models::kMaxCachedModels),1,1};

namespace sdgo::unit_form_chain {
namespace {
// Supported original client layout (GOnline-54BE1568-00C97000), see docs/unit-import.md.
constexpr std::size_t kCurrentModel=0x34,kCurrentRecord=0x9c4,kMoveController=0x9c8,kAttackController=0x9cc;
constexpr std::size_t kAlternateRecord=0xab0,kAlternateModel=0xab4,kTransform=0xe34;
constexpr std::size_t kAlternateStatA=0x2d00,kAlternateStatB=0x2d02,kAlternateFatalCost=0x2d04;
constexpr std::size_t kDeckBegin=0x2ed0,kDeckEnd=0x2ed4,kDeckIndex=0x2ee0,kDeckEntryBytes=0x60c;
constexpr std::size_t kControllerTarget=0x2b0;
constexpr std::size_t kRecordTransform=0x13c,kRecordFatalWeapon=0x255,kRecordStatA=0x22c,kRecordStatB=0x22e;
constexpr std::size_t kWeaponCost=0x6c;
constexpr std::uint32_t kUnitKind=2,kWeaponKind=10;

using Swap=void(__fastcall*)(std::uint8_t*,void*);
using Destroy=void(__fastcall*)(std::uint8_t*,void*);
using AttachmentUpdate=std::uint8_t(__fastcall*)(std::uint8_t*,void*);
using AttachmentRender=void(__fastcall*)(std::uint8_t*,void*,void*);
using DeleteListNode=void(__cdecl*)(void*);
using WeaponTables=void(__thiscall*)(void*);
// CUnit::CreateModel(this, record, &model): thiscall on the battle unit (it reads this+0xD4).
using ModelCreate=void(__thiscall*)(void*,const std::uint8_t*,void**);

struct CachedModel { const std::uint8_t* record=nullptr;void* model=nullptr; };
struct Chain { std::map<std::uint32_t,CachedModel> models; };

const SdgoApi* g_api=nullptr;SdgoMod* g_mod=nullptr;
const unit_catalog::Catalog* g_catalog=nullptr;
GridData g_data=nullptr;GridFind g_find=nullptr;
Swap g_swap=nullptr;Destroy g_destroy=nullptr;
AttachmentUpdate g_attachmentUpdateOrig=nullptr;
AttachmentRender g_attachmentRenderOrig=nullptr;
WeaponTables g_weaponTables=nullptr;ModelCreate g_modelCreate=nullptr;
const void* g_respawnSwapContinuation=nullptr;
const void* g_attachmentUpdate=nullptr;
const void* g_boneVtable=nullptr;
const void* g_basePropVtable=nullptr;
DeleteListNode g_deleteListNode=nullptr;
CRITICAL_SECTION g_lock;
std::map<std::uint8_t*,Chain>* g_chains=nullptr; // Allocated at attach; never destroyed with the process.
bool g_installed=false;
alignas(8) volatile LONG64 g_swapsSeen=0,g_rebased=0,g_refused=0,g_modelsCreated=0,g_modelsReleased=0,g_unitsRestored=0,g_normalized=0;
volatile LONG g_lastUnit=0,g_lastCurrent=0,g_lastTarget=0,g_lastRefusal=0;

template<class T> T Read(const std::uint8_t* base,std::size_t offset){T value;std::memcpy(&value,base+offset,sizeof(value));return value;}
template<class T> void Write(std::uint8_t* base,std::size_t offset,T value){std::memcpy(base+offset,&value,sizeof(value));}

const std::uint8_t* Record(std::uint32_t id,std::uint32_t kind){
    const std::uint8_t* record=nullptr;
    if(!id||!g_find(g_data(),&record,id,static_cast<int>(kind),0))return nullptr;
    return record;
}

struct Hop { std::uint32_t current=0,target=0;const std::uint8_t* record=nullptr;std::uint8_t* unit=nullptr; };

// SEH-guarded reads of the live actor; no C++ objects with destructors inside.
bool ReadHop(std::uint8_t* unit,Hop* hop,std::uint32_t confirmed){
    __try{
        // Any Trans state: after the entry hop the pair form is the base form (Trans=0)
        // while the alternate slot still holds the entry form, so the hop is keyed on
        // the controller's target alone.
        const auto* current=Read<const std::uint8_t*>(unit,kCurrentRecord);
        const auto* alternate=Read<const std::uint8_t*>(unit,kAlternateRecord);
        const auto* controller=Read<const std::uint8_t*>(unit,kMoveController);
        if(!current||!alternate||!controller)return false;
        const auto target=Read<std::uint32_t>(controller,kControllerTarget);
        if(!target||target==Read<std::uint32_t>(current,0)||
           (target!=Read<std::uint32_t>(current,kRecordTransform)&&target!=confirmed)||
           target==Read<std::uint32_t>(alternate,0))return false;
        hop->current=Read<std::uint32_t>(current,0);hop->target=target;hop->unit=unit;return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

struct DeckSnapshot {
    unit_form_models::Pair pairs[unit_form_models::kMaxDeckEntries]{};
    std::size_t count=0,selected=0;std::uint8_t* entry=nullptr;
    void* current=nullptr;void* alternate=nullptr;
};

bool ReadDeck(std::uint8_t* unit,DeckSnapshot* output){
    __try{
        auto* begin=Read<std::uint8_t*>(unit,kDeckBegin);auto* end=Read<std::uint8_t*>(unit,kDeckEnd);
        const auto first=reinterpret_cast<std::uintptr_t>(begin),last=reinterpret_cast<std::uintptr_t>(end);
        const auto index=Read<std::int32_t>(unit,kDeckIndex);
        if(!begin||last<first||(last-first)%kDeckEntryBytes||index<0)return false;
        const auto count=(last-first)/kDeckEntryBytes;
        if(!count||count>unit_form_models::kMaxDeckEntries||static_cast<std::size_t>(index)>=count)return false;
        output->count=count;output->selected=static_cast<std::size_t>(index);
        output->entry=begin+output->selected*kDeckEntryBytes;
        output->current=Read<void*>(unit,kCurrentModel);output->alternate=Read<void*>(unit,kAlternateModel);
        for(std::size_t i=0;i<count;++i){
            output->pairs[i].base=Read<std::uintptr_t>(begin+i*kDeckEntryBytes,4);
            output->pairs[i].alternate=Read<std::uintptr_t>(begin+i*kDeckEntryBytes,12);
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

// A cycle may revisit either original form after several hops. Borrow its
// existing deck-owned model rather than create a second owner for that form.
void* NativeModel(std::uint8_t* unit,std::uint32_t identity){
    DeckSnapshot snapshot;
    if(!ReadDeck(unit,&snapshot))return nullptr;
    __try{
        for(const auto offset:{0u,8u}){
            const auto* record=Read<const std::uint8_t*>(snapshot.entry,offset);
            if(record&&Read<std::uint32_t>(record,0)==identity)return Read<void*>(snapshot.entry,offset+4);
        }
        return nullptr;
    }__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}

bool BindAlternate(std::uint8_t* unit,const std::uint8_t* record,void* model,std::uint8_t bank){
    __try{
        Write(unit,kAlternateRecord,record);
        Write(unit,kAlternateModel,model);
        Write(unit,kTransform,bank);
        Write(unit,kAlternateStatA,Read<std::uint16_t>(record,kRecordStatA));
        Write(unit,kAlternateStatB,Read<std::uint16_t>(record,kRecordStatB));
        if(const auto* fatal=Record(Read<std::uint32_t>(record,kRecordFatalWeapon),kWeaponKind))
            Write(unit,kAlternateFatalCost,static_cast<std::int32_t>(static_cast<float>(Read<std::int32_t>(fatal,kWeaponCost))));
        if(auto* attack=Read<void*>(unit,kAttackController))g_weaponTables(attack);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

// After the entry hop (E -> A) the native pair is (A, E) with Trans=1, which makes the
// next request take the MA -> MS path: it plays change_ms on A and waits for its
// animation event, but the pair's transform animations live on B. Treat A as the
// base form instead: Trans=0 with the weapon tables rebuilt as (A, E), so A -> B
// takes the immediate MS -> MA path and B -> A plays change_ms on B.
bool NormalizeAfterEntryHop(std::uint8_t* unit){
    __try{
        if(!Read<std::uint8_t>(unit,kTransform))return false;
        const auto* current=Read<const std::uint8_t*>(unit,kCurrentRecord);
        const auto* alternate=Read<const std::uint8_t*>(unit,kAlternateRecord);
        if(!current||!alternate)return false;
        const auto next=Read<std::uint32_t>(current,kRecordTransform);
        if(!next||next==Read<std::uint32_t>(alternate,0)||next==Read<std::uint32_t>(current,0))return false;
        if(!g_catalog->Contains(Read<std::uint32_t>(current,0),kUnitKind))return false;
        Write<std::uint8_t>(unit,kTransform,0);
        if(auto* attack=Read<void*>(unit,kAttackController))g_weaponTables(attack);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

bool CommittedChainTarget(const std::uint8_t* unit){
    __try{
        const auto* current=Read<const std::uint8_t*>(unit,kCurrentRecord);
        const auto* alternate=Read<const std::uint8_t*>(unit,kAlternateRecord);
        const auto* move=Read<const std::uint8_t*>(unit,kMoveController);
        if(!current||!alternate||!move||Read<const void*>(move,0x21c)!=unit||Read<std::int32_t>(unit,0x38)<=0)return false;
        const auto id=Read<std::uint32_t>(current,0),peer=Read<std::uint32_t>(alternate,0);
        if(id==peer||!g_catalog->Contains(id,kUnitKind)||!g_catalog->Contains(peer,kUnitKind)||
           Record(id,kUnitKind)!=current||Record(peer,kUnitKind)!=alternate)return false;
        const auto target=Read<std::uint32_t>(move,kControllerTarget);
        if(target==id)return Read<std::uint32_t>(alternate,kRecordTransform)==id||
            conditional_forms::HasDeclaredRoute(unit,peer,id);
        if(target==peer)return Read<std::uint32_t>(current,kRecordTransform)==peer||
            conditional_forms::HasDeclaredRoute(unit,id,peer);
        return false;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

bool BindConfirmedTarget(std::uint8_t* unit, std::uint32_t target, bool& cached) {
    __try {
        auto* move = Read<std::uint8_t*>(unit, kMoveController);
        const auto* alternate = Read<const std::uint8_t*>(unit, kAlternateRecord);
        if (!move || Read<void*>(move, 0x21c) != unit || !alternate) return false;
        cached = Record(target, kUnitKind) == alternate;
        // The native animation continuation may reload the stock default
        // before this callback. The same actor's authenticated notice still
        // owns the destination of the outstanding swap.
        Write(move, kControllerTarget, target);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool HasManagedModels(std::uint8_t* unit) {
    EnterCriticalSection(&g_lock);
    const auto found = g_chains->find(unit);
    const bool managed = found != g_chains->end() && !found->second.models.empty();
    LeaveCriticalSection(&g_lock);
    return managed;
}

struct RespawnPair {
    const std::uint8_t* rootRecord=nullptr;
    const std::uint8_t* alternateRecord=nullptr;
    void* rootModel=nullptr;
    void* alternateModel=nullptr;
};

bool IsOrphanedSceneChild(const std::uint8_t* owner, const std::uint8_t* child) {
    if (!child) return true;
    __try {
        if (Read<const void*>(child, 0xf8) != owner) return true;
        const auto* table = Read<const std::uint8_t*>(child, 0);
        return !table || table == g_basePropVtable || Read<const void*>(table, 0x1c) == nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

std::uint8_t* ReadPtr(const std::uint8_t* base, std::size_t offset) {
    __try {
        return Read<std::uint8_t*>(base, offset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ReadRespawnPair(std::uint8_t* unit, RespawnPair& pair) {
    DeckSnapshot deck;
    if (!ReadDeck(unit,&deck)) return false;
    __try {
        if (Read<std::uint8_t>(unit,kTransform)!=1) return false;
        const auto* current = Read<const std::uint8_t*>(unit, kCurrentRecord);
        const auto* root=Read<const std::uint8_t*>(deck.entry,0);
        const auto* alternate=Read<const std::uint8_t*>(deck.entry,8);
        const auto& models=deck.pairs[deck.selected];
        if (!current || !root || !alternate || current==root || root==alternate ||
            !models.base || !models.alternate || models.base==models.alternate ||
            !deck.current || reinterpret_cast<void*>(models.base)==deck.current) return false;
        const auto rootId=Read<std::uint32_t>(root,0);
        const auto alternateId=Read<std::uint32_t>(alternate,0);
        if (Record(rootId,kUnitKind)!=root || Record(alternateId,kUnitKind)!=alternate) return false;
        // The stock pair already has the correct reverse orientation.
        if (current==alternate && Read<const std::uint8_t*>(unit,kAlternateRecord)==root &&
            deck.current==reinterpret_cast<void*>(models.alternate) &&
            deck.alternate==reinterpret_cast<void*>(models.base)) return false;
        pair={root,alternate,reinterpret_cast<void*>(models.base),reinterpret_cast<void*>(models.alternate)};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

unsigned UnlinkDestroyedBoneEffects(std::uint8_t* owner, unsigned depth = 0) {
    if (!owner || depth > 4) return 0;
    constexpr std::size_t kList=0xfc,kCount=0x100,kPrev=4,kChild=8;
    unsigned removed=0;
    __try {
        auto* list=Read<std::uint8_t*>(owner,kList);
        const auto count=Read<unsigned>(owner,kCount);
        if (!list || count>256) return 0;
        auto* node=Read<std::uint8_t*>(list,0);
        for (unsigned i=0; node && node!=list && i<count; ++i) {
            auto* next=Read<std::uint8_t*>(node,0);
            auto* previous=Read<std::uint8_t*>(node,kPrev);
            if (!next || !previous || Read<std::uint8_t*>(next,kPrev)!=node ||
                Read<std::uint8_t*>(previous,0)!=node) break;
            auto* child=Read<std::uint8_t*>(node,kChild);
            if (IsOrphanedSceneChild(owner, child)) {
                // The derived effect lifetime has already ended or moved to another owner.
                // Use the original scene-list unlink, without destroying the payload twice.
                Write(previous,0,next);
                Write(next,kPrev,previous);
                g_deleteListNode(node);
                ++removed;
                Write(owner,kCount,count-removed);
            } else {
                const auto* table=Read<const std::uint8_t*>(child,0);
                if (table && (table==g_boneVtable ||
                              (g_attachmentUpdate && Read<const void*>(table,0x1c)==g_attachmentUpdate))) {
                    removed+=UnlinkDestroyedBoneEffects(child,depth+1);
                }
            }
            node=next;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_api->Log(g_mod,SDGO_LOG_WARN,"unit form respawn could not finish bone effect reconciliation");
    }
    return removed;
}

void ReconcileDormantModelEffects(std::uint8_t* model) {
    if (!model || !g_basePropVtable || !g_deleteListNode || (!g_boneVtable && !g_attachmentUpdate)) return;
    unsigned removed=UnlinkDestroyedBoneEffects(model);
    __try {
        const auto* list=Read<const std::uint8_t*>(model,0x2dc);
        if (list) {
            const auto* node=Read<const std::uint8_t*>(list,0);
            for (unsigned i=0; node && node!=list && i<256; ++i) {
                auto* attachment=Read<std::uint8_t*>(node,8);
                const auto* table=attachment ? Read<const std::uint8_t*>(attachment,0) : nullptr;
                if (table && (table==g_boneVtable ||
                              (g_attachmentUpdate && Read<const void*>(table,0x1c)==g_attachmentUpdate))) {
                    removed+=UnlinkDestroyedBoneEffects(attachment);
                }
                node=Read<const std::uint8_t*>(node,0);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_api->Log(g_mod,SDGO_LOG_WARN,"unit form respawn could not inspect dormant model attachments");
    }
    if (removed) g_api->Log(g_mod,SDGO_LOG_INFO,"unit form respawn unlinked %u destroyed effect references",removed);
}

std::uint8_t __fastcall OnAttachmentUpdate(std::uint8_t* owner, void* edx) {
    static volatile LONG s_unlinkedLogged = 0;
    if (owner && g_basePropVtable && g_deleteListNode) {
        const unsigned removed = UnlinkDestroyedBoneEffects(owner, 4);
        if (removed && InterlockedIncrement(&s_unlinkedLogged) <= 16 && g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "unit form chain: unlinked %u orphaned attachment effect(s) during live model update",
                       removed);
        }
    }
    return g_attachmentUpdateOrig(owner, edx);
}

void __fastcall OnAttachmentRender(std::uint8_t* owner, void* edx, void* arg) {
    static volatile LONG s_renderUnlinked = 0;
    if (owner && g_basePropVtable && g_deleteListNode) {
        const unsigned removed = UnlinkDestroyedBoneEffects(owner, 4);
        if (removed && InterlockedIncrement(&s_renderUnlinked) <= 16 && g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "unit form chain: unlinked %u orphaned attachment effect(s) during live model render",
                       removed);
        }
    }
    g_attachmentRenderOrig(owner, edx, arg);
}

bool RestoreRespawnPair(std::uint8_t* unit, void* edx) {
    RespawnPair pair;
    if (!ReadRespawnPair(unit,pair)) return false;
    auto* rootModel=static_cast<std::uint8_t*>(pair.rootModel);
    auto* alternateModel=static_cast<std::uint8_t*>(pair.alternateModel);
    ReconcileDormantModelEffects(rootModel);
    ReconcileDormantModelEffects(alternateModel);
    if (!BindAlternate(unit,pair.rootRecord,pair.rootModel,1)) return false;
    // Keep the selected deck models with their original owner. The temporary
    // model remains in the actor's cache when it leaves the live pair.
    conditional_forms::Forget(unit);
    unit_stages::Forget(unit);
    g_swap(unit,edx);
    if (Read<const std::uint8_t*>(unit,kCurrentRecord)==pair.rootRecord &&
        Read<void*>(unit,kCurrentModel)==pair.rootModel && !Read<std::uint8_t>(unit,kTransform) &&
        BindAlternate(unit,pair.alternateRecord,pair.alternateModel,0)) {
        g_api->Log(g_mod,SDGO_LOG_INFO,"unit form respawn restored original deck pair: %u/%u",
                   Read<std::uint32_t>(pair.rootRecord,0),Read<std::uint32_t>(pair.alternateRecord,0));
    } else {
        g_api->Log(g_mod,SDGO_LOG_ERROR,"unit form respawn did not restore the selected deck pair");
    }
    return true;
}

void __fastcall OnSwap(std::uint8_t* unit,void* edx){
    InterlockedIncrement64(&g_swapsSeen);
    if (_ReturnAddress()==g_respawnSwapContinuation && HasManagedModels(unit) && RestoreRespawnPair(unit,edx)) return;
    const auto confirmed = conditional_forms::AcknowledgedTarget(unit);
    bool confirmedReady = false;
    if (confirmed && !BindConfirmedTarget(unit, confirmed, confirmedReady)) return;
    Hop hop;
    if(ReadHop(unit,&hop,confirmed)){
        InterlockedExchange(&g_lastUnit,static_cast<LONG>(hop.current));InterlockedExchange(&g_lastCurrent,static_cast<LONG>(hop.current));
        InterlockedExchange(&g_lastTarget,static_cast<LONG>(hop.target));
        // Only imported chain forms are rebased; a stock pair keeps the original behaviour.
        if(!g_catalog->Contains(hop.target,kUnitKind)){InterlockedExchange(&g_lastRefusal,3);InterlockedIncrement64(&g_refused);}
        else{
            const auto* record=Record(hop.target,kUnitKind);
            void* model=nullptr;
            g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: hop %lu -> %lu unit=%p record=%p controller=%p",
                       static_cast<unsigned long>(hop.current),static_cast<unsigned long>(hop.target),unit,record,
                       Read<void*>(unit,kAttackController));
            if(!record){InterlockedExchange(&g_lastRefusal,1);InterlockedIncrement64(&g_refused);}
            else{
                EnterCriticalSection(&g_lock);
                auto& chain=(*g_chains)[unit];
                const auto cached=chain.models.find(hop.target);
                if(cached!=chain.models.end()){
                    if(cached->second.record==record)model=cached->second.model;
                }else model=NativeModel(unit,hop.target);
                if(!model&&cached==chain.models.end()&&chain.models.size()<unit_form_models::kMaxCachedModels){
                    g_modelCreate(unit,record,&model);
                    g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: model for %lu created at %p",static_cast<unsigned long>(hop.target),model);
                    if(model){chain.models.emplace(hop.target,CachedModel{record,model});InterlockedIncrement64(&g_modelsCreated);}
                }
                LeaveCriticalSection(&g_lock);
                if(!model){InterlockedExchange(&g_lastRefusal,2);InterlockedIncrement64(&g_refused);}
                // The original swap enters bank one for the new alternate.
                else if(BindAlternate(unit,record,model,0)){
                    confirmedReady = true;
                    InterlockedExchange(&g_lastRefusal,0);InterlockedIncrement64(&g_rebased);
                    g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: %lu -> %lu rebased the alternate pair; swapping",
                               static_cast<unsigned long>(hop.current),static_cast<unsigned long>(hop.target));
                }
            }
        }
    }
    if (confirmed && !confirmedReady) {
        g_api->Log(g_mod, SDGO_LOG_ERROR, "unit form confirmed target %u could not be bound to the native pair", confirmed);
        return;
    }
    ReconcileDormantModelEffects(Read<std::uint8_t*>(unit, kCurrentModel));
    ReconcileDormantModelEffects(Read<std::uint8_t*>(unit, kAlternateModel));
    sdgo::combat_mechanics_client::Forget(unit);
    g_swap(unit,edx);
    conditional_forms::Commit(unit, confirmed);
    g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: swap returned unit=%p current=%p alternate=%p trans=%u",unit,
               Read<void*>(unit,kCurrentRecord),Read<void*>(unit,kAlternateRecord),static_cast<unsigned>(Read<std::uint8_t>(unit,kTransform)));
    if(NormalizeAfterEntryHop(unit)){
        EnterCriticalSection(&g_lock);
        (*g_chains)[unit];
        LeaveCriticalSection(&g_lock);
        InterlockedIncrement64(&g_normalized);
        g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: entry hop landed on a pair form; the pair form is now the base form");
    }
}

bool HandOverPair(std::uint8_t* unit,const DeckSnapshot* snapshot){
    __try{
        const auto& pair=snapshot->pairs[snapshot->selected];
        if(Read<void*>(unit,kCurrentModel)!=snapshot->current||Read<void*>(unit,kAlternateModel)!=snapshot->alternate||
           Read<std::uintptr_t>(snapshot->entry,4)!=pair.base||Read<std::uintptr_t>(snapshot->entry,12)!=pair.alternate)return false;
        Write(snapshot->entry,4,snapshot->current);Write(snapshot->entry,12,snapshot->alternate);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

void __fastcall OnDestroy(std::uint8_t* unit,void* edx){
    sdgo::combat_mechanics_client::Forget(unit);
    sdgo::unit_stages::Forget(unit);
    conditional_forms::Forget(unit);
    Chain chain;bool known=false;
    EnterCriticalSection(&g_lock);
    const auto found=g_chains->find(unit);
    if(found!=g_chains->end()){chain=std::move(found->second);g_chains->erase(found);known=true;}
    LeaveCriticalSection(&g_lock);
    unit_form_models::Cleanup cleanup;
    DeckSnapshot snapshot;
    if(known){
        std::vector<std::uint8_t*> models;
        const auto addModel=[&models](void* address){
            auto* ptr=static_cast<std::uint8_t*>(address);
            if(!ptr)return;
            for(const auto* existing:models)if(existing==ptr)return;
            models.push_back(ptr);
        };
        addModel(ReadPtr(unit,kCurrentModel));
        addModel(ReadPtr(unit,kAlternateModel));
        if(ReadDeck(unit,&snapshot)){
            addModel(snapshot.current);
            addModel(snapshot.alternate);
            for(std::size_t i=0;i<snapshot.count;++i){
                addModel(reinterpret_cast<void*>(snapshot.pairs[i].base));
                addModel(reinterpret_cast<void*>(snapshot.pairs[i].alternate));
            }
            std::vector<unit_form_models::Pair> deck(snapshot.pairs,snapshot.pairs+snapshot.count);
            std::vector<std::uintptr_t> cached;
            for(const auto& entry:chain.models)cached.push_back(reinterpret_cast<std::uintptr_t>(entry.second.model));
            cleanup=unit_form_models::Plan(deck,snapshot.selected,
                {reinterpret_cast<std::uintptr_t>(snapshot.current),reinterpret_cast<std::uintptr_t>(snapshot.alternate)},cached);
            if(cleanup.result==unit_form_models::Result::handed_over&&!HandOverPair(unit,&snapshot))cleanup={};
            if(cleanup.result==unit_form_models::Result::handed_over){
                InterlockedIncrement64(&g_unitsRestored);
                g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: live pair %p/%p handed to the original destructor; detached=%u",
                    snapshot.current,snapshot.alternate,static_cast<unsigned>(cleanup.detached.size()));
            }
        }
        for(const auto& entry:chain.models)addModel(entry.second.model);
        for(auto* model:models)ReconcileDormantModelEffects(model);
    }
    if(known&&cleanup.result==unit_form_models::Result::refused)
            g_api->Log(g_mod,SDGO_LOG_WARN,"unit form chain: deck entry did not match the live pair; destructor left unchanged");
    g_destroy(unit,edx);
    for(auto address:cleanup.detached){
        auto* detached=reinterpret_cast<void*>(address);
        ReconcileDormantModelEffects(static_cast<std::uint8_t*>(detached));
        // Native model deleting destructor(flag=1). Its cleanup reads model
        // fields and scene parents, not the expired unit back-reference.
        // Keep exceptions observable rather than hiding an ownership fault.
        using DeleteModel=void(__thiscall*)(void*,unsigned);
        const auto table=*static_cast<void***>(detached);
        reinterpret_cast<DeleteModel>(table[0])(detached,1);
        InterlockedIncrement64(&g_modelsReleased);
        g_api->Log(g_mod,SDGO_LOG_INFO,"unit form chain: detached model %p released after native unit cleanup",detached);
    }
}
} // namespace

bool Enabled() { return g_installed; }

void OnActorUpdate(std::uint8_t* unit) {
    if (!g_installed || !unit || !g_chains) return;
    bool tracked = false;
    EnterCriticalSection(&g_lock);
    tracked = (g_chains->find(unit) != g_chains->end());
    LeaveCriticalSection(&g_lock);
    if (!tracked) return;
    __try {
        const bool dead = Read<std::uint8_t>(unit, 0x1C) != 0 || Read<std::int32_t>(unit, 0x38) <= 0;
        if (!dead || Read<std::uint8_t>(unit, kTransform) != 0) return;
        DeckSnapshot deck;
        if (!ReadDeck(unit, &deck)) return;
        const auto* current = Read<const std::uint8_t*>(unit, kCurrentRecord);
        const auto* root = Read<const std::uint8_t*>(deck.entry, 0);
        if (current && root && current != root) {
            Write<std::uint8_t>(unit, kTransform, 1);
            if (g_api && g_mod) {
                g_api->Log(g_mod, SDGO_LOG_INFO,
                           "unit form chain: re-armed respawn restore on death for entry-hop actor (current=%u root=%u)",
                           Read<std::uint32_t>(current, 0), Read<std::uint32_t>(root, 0));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void TickTrackedActors() {
    if (!g_installed || !g_chains) return;
    std::vector<std::uint8_t*> units;
    EnterCriticalSection(&g_lock);
    for (const auto& kv : *g_chains) units.push_back(kv.first);
    LeaveCriticalSection(&g_lock);
    for (auto* unit : units) OnActorUpdate(unit);
}

bool Attach(const SdgoApi* api,SdgoMod* mod,const unit_catalog::Catalog& catalog,GridData data,GridFind find){
    if(!api->SettingInt(mod,"FormChains",1))return true;
    g_api=api;g_mod=mod;g_catalog=&catalog;g_data=data;g_find=find;
    g_weaponTables=reinterpret_cast<WeaponTables>(api->Symbol(mod,"unit_catalog.unit_weapon_tables"));
    g_modelCreate=reinterpret_cast<ModelCreate>(api->Symbol(mod,"unit_catalog.unit_model_create"));
    const auto* respawnCall=static_cast<const std::uint8_t*>(api->Symbol(mod,"unit_catalog.unit_respawn_swap_call"));
    if (respawnCall) g_respawnSwapContinuation=respawnCall+5;
    g_attachmentUpdate=api->Symbol(mod,"unit_catalog.model_attachment_update");
    g_boneVtable=api->Symbol(mod,"unit_catalog.bone_vtable");
    g_basePropVtable=api->Symbol(mod,"unit_catalog.base_prop_vtable");
    g_deleteListNode=reinterpret_cast<DeleteListNode>(api->Symbol(mod,"crt.operator_delete"));
    // Chains are optional: a client whose symbols differ keeps the catalog without them.
    if(!g_weaponTables||!g_modelCreate){api->Log(mod,SDGO_LOG_WARN,"unit form chain symbols differ; directed chains disabled");return true;}
    InitializeCriticalSection(&g_lock);
    g_chains=new std::map<std::uint8_t*,Chain>();
    if(!api->HookCode(mod,"unit_catalog.unit_transform_swap",reinterpret_cast<void*>(&OnSwap),reinterpret_cast<void**>(&g_swap))||
       !api->HookCode(mod,"unit_catalog.unit_destroy",reinterpret_cast<void*>(&OnDestroy),reinterpret_cast<void**>(&g_destroy))){
        api->Log(mod,SDGO_LOG_ERROR,"unit form chain hooks were refused");return false;
    }
    if(g_attachmentUpdate && g_basePropVtable && g_deleteListNode) {
        if(!api->HookCode(mod,"unit_catalog.model_attachment_update",
                          reinterpret_cast<void*>(&OnAttachmentUpdate),
                          reinterpret_cast<void**>(&g_attachmentUpdateOrig))) {
            api->Log(mod,SDGO_LOG_WARN,"unit form chain live attachment guard could not be installed");
        }
        if(!api->HookCode(mod,"unit_catalog.model_attachment_render",
                          reinterpret_cast<void*>(&OnAttachmentRender),
                          reinterpret_cast<void**>(&g_attachmentRenderOrig))) {
            api->Log(mod,SDGO_LOG_WARN,"unit form chain live attachment render guard could not be installed");
        }
    }
    g_installed=true;
    api->Log(mod,SDGO_LOG_INFO,"unit form chains: directed model cache and lifecycle rebase installed");
    return true;
}
} // namespace sdgo::unit_form_chain

extern "C" __declspec(dllexport) int __cdecl SdgoIsImportedTransformRecoveryV1(const void* actor){
    using namespace sdgo::unit_form_chain;
    if(!actor||!g_installed||!g_catalog)return 0;
    const auto* unit=static_cast<const std::uint8_t*>(actor);
    return CommittedChainTarget(unit)?1:0;
}

extern "C" __declspec(dllexport) int __cdecl SdgoReadUnitFormChainStateV1(SdgoUnitFormChainStateV1* output){
    using namespace sdgo::unit_form_chain;
    if(!output||output->size<sizeof(*output))return 0;
    const auto counter=[](volatile LONG64* value){return static_cast<std::uint64_t>(InterlockedCompareExchange64(value,0,0));};
    const auto word=[](volatile LONG* value){return static_cast<std::uint32_t>(InterlockedCompareExchange(value,0,0));};
    SdgoUnitFormChainStateV1 state{};state.size=sizeof(state);state.version=1;state.installed=g_installed?1u:0u;
    state.swaps_seen=counter(&g_swapsSeen);state.rebased=counter(&g_rebased);state.refused=counter(&g_refused);
    state.models_created=counter(&g_modelsCreated);state.models_released=counter(&g_modelsReleased);state.units_restored=counter(&g_unitsRestored);
    state.reserved=static_cast<uint32_t>(counter(&g_normalized));
    state.last_unit_id=word(&g_lastUnit);state.last_current=word(&g_lastCurrent);state.last_target=word(&g_lastTarget);state.last_refusal=word(&g_lastRefusal);
    std::memcpy(output,&state,sizeof(state));return 1;
}
