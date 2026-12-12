#include <windows.h>
#include <objbase.h>
#ifdef small
#undef small // RPC headers must not rewrite NativeString::data.small.
#endif
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "sdgo/sdgo_api.h"
#include "sdgo/hangar_model.h"
#include "sdgo/hangar_rule_catalog.h"
#include "sdgo/hangar_sort_request.h"
#include "sdgo/inventory_app_state.h"
#include "sdgo/game_test_page_observer.h"
#include "sdgo/localization.h"
#include "native_ui.h"
#include "live_refresh.h"

namespace {
using namespace sdgo::hangar;
static_assert(static_cast<int>(State::Idle)==SDGO_HANGAR_GAME_TEST_RUNNER_IDLE &&
              static_cast<int>(State::Ready)==SDGO_HANGAR_GAME_TEST_RUNNER_READY &&
              static_cast<int>(State::Waiting)==SDGO_HANGAR_GAME_TEST_RUNNER_WAITING &&
              static_cast<int>(State::Complete)==SDGO_HANGAR_GAME_TEST_RUNNER_COMPLETE &&
              static_cast<int>(State::Stopped)==SDGO_HANGAR_GAME_TEST_RUNNER_STOPPED &&
              static_cast<int>(State::Unknown)==SDGO_HANGAR_GAME_TEST_RUNNER_UNKNOWN,
              "hangar observer runner-state ABI");
using NativeVoid=void(__thiscall*)(void*);
using NativeGet=void(__thiscall*)(void*,void*,uint16_t);
using NativeSync=void(__thiscall*)(void*,const uint8_t*);
using SessionFn=uint8_t*(__cdecl*)();
using NativeSend=int(__thiscall*)(void*,int,const uint8_t*,int,int);
using ButtonFn=void(__thiscall*)(void*,void*);
using PeekFn=BOOL(WINAPI*)(LPMSG,HWND,UINT,UINT,UINT);
using PacketPreFn=int(__thiscall*)(void*,uint32_t,uint32_t,uint32_t,uint32_t,const uint8_t*);
using SlotClearFn=void(__thiscall*)(void*,const void*,uint16_t);
using DestroyPopupInitFn=void(__thiscall*)(void*);
using DestroyPopupEventFn=uint32_t(__stdcall*)(void*,uint32_t,uintptr_t,void*);
const SdgoApi* g_api=nullptr;
SdgoMod* g_mod=nullptr;
NativeVoid g_page=nullptr,g_view=nullptr,g_redraw=nullptr,g_clear=nullptr,g_init=nullptr;
ButtonFn g_button=nullptr;
ui::PageUi g_ui;
NativeGet g_brief=nullptr,g_full=nullptr;
NativeSync g_sync=nullptr;
SessionFn g_session=nullptr,g_app=nullptr;
NativeSend g_send=nullptr;
PeekFn g_peek=nullptr;
PacketPreFn g_packetPre=nullptr;
SlotClearFn g_slotClear=nullptr;
DestroyPopupInitFn g_destroyInit=nullptr;
DestroyPopupEventFn g_destroyEvent=nullptr;
ui::Bindings::Find g_uiFind=nullptr;
void** g_modalMgr=nullptr;
// Live refresh: replies copied off the receive path, consumed on the UI thread.
namespace live=sdgo::hangar::live;
live::Refresh g_live;
SRWLOCK g_liveLock=SRWLOCK_INIT;
std::vector<live::Packet> g_liveInbox;
volatile LONG g_liveListening=0;
enum class LiveKind{Sort,GB} g_liveKind=LiveKind::Sort;
size_t g_liveRemoved=0;
int64_t g_liveExpectedGB=0;
uint8_t** g_info=nullptr;
uint8_t** g_profile=nullptr;
uint8_t* g_grid=nullptr;
void* g_gridVtable=nullptr;
DWORD g_thread=0;
uint32_t g_epoch=1;
Rules g_rules;
Runner g_runner;
Plan g_preview;
bool g_hasPreview=false,g_scanning=false,g_mutating=false,g_pumping=false,g_sortAfter=true,g_includeHighLevel=false;
bool g_needsRelog=false;
bool g_submittingGB=false;
std::vector<std::array<uint8_t,0x159>> g_gbRequests;
size_t g_gbIndex=0;
Snapshot g_gbBefore;
Kind g_scanReward=Kind::GB;
int g_keep=2,g_maxSlots=6000;
constexpr int kLegacyDefaultMaxSlots=1200;
int NormalizeMaxSlots(int configured) {
    return configured==kLegacyDefaultMaxSlots?static_cast<int>(live::kMaxSlots):configured;
}
DWORD g_interval=150,g_timeout=10000;
ULONGLONG g_nextTick=0,g_nextSend=0,g_scanSent=0;
uint64_t g_detailPending=0;
bool g_detailObserved=false;
size_t g_scanIndex=0;
std::vector<uint64_t> g_scanIds;
Snapshot g_scanBefore;
struct TestObserverState {
    uint64_t runHash=0;
    uint32_t actionSequence=0;
    uint32_t replySequence=0;
    uint32_t lastAction=0;
};
TestObserverState g_testObserver;
template<class T>T Read(const void* p,size_t offset=0) {T result;memcpy(&result,static_cast<const uint8_t*>(p)+offset,sizeof(T));return result;}
uint64_t CurrentClientRunHash() {
    char run[64]={},role[16]={};
    const DWORD runLength=GetEnvironmentVariableA("SDGO_GAME_TEST_RUN",run,sizeof(run));
    const DWORD roleLength=GetEnvironmentVariableA("SDGO_GAME_TEST_ROLE",role,sizeof(role));
    if(!runLength || runLength>=sizeof(run) || !roleLength || roleLength>=sizeof(role))return 0;
    return sdgo::game_test_page_observer::ClientRunHash(run,runLength,role,roleLength);
}
uint64_t SyncTestObserver() {
    const auto runHash=CurrentClientRunHash();
    if(runHash!=g_testObserver.runHash) {
        g_testObserver={};
        g_testObserver.runHash=runHash;
    }
    return runHash;
}
void RecordTestReply(uint32_t count=1) {
    if(SyncTestObserver())g_testObserver.replySequence+=count;
}
uint32_t Count32(size_t value){return value>UINT32_MAX?UINT32_MAX:static_cast<uint32_t>(value);}
std::wstring Wide(const std::string& s) {
    if(s.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
    if(n<=0)throw std::runtime_error("invalid UTF-8 rules");
    std::wstring w(static_cast<size_t>(n),0);
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),w.data(),n);return w;
}
void Status(const std::wstring& s) {g_ui.Status(s);}
bool Busy(){return g_scanning || g_mutating || g_submittingGB || g_live.state()!=live::State::Idle;}
void Stop(const wchar_t* text) {
    g_scanning=false;g_detailPending=0;g_hasPreview=false;
    g_submittingGB=false;g_gbRequests.clear();
    if(g_mutating)g_runner.Disconnect();
    g_mutating=false;g_needsRelog=true;
    g_ui.State(Busy(),false);
    Status(text);
    g_api->Log(g_mod,SDGO_LOG_WARN,"operation paused; no automatic retry");
}
bool VisibleUnsafe() {
    if(!g_grid || Read<void*>(g_grid)!=g_gridVtable || !*g_info || !*g_profile)return false;
    auto* panel=Read<uint8_t*>(g_grid,0x44);
    if(!panel || !Read<uint8_t>(panel,0x162))return false;
    return sdgo::inventory::MenuAvailable(g_app());
}
bool Visible() {
    __try {return VisibleUnsafe();} __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void SnapshotUnsafe(Snapshot* s) {
    if(!VisibleUnsafe())throw std::runtime_error("hangar not open");
    auto* info=*g_info;
    if(Read<uint8_t>(info,0x20)!=1)throw std::runtime_error("hangar list is still loading");
    int capacity=Read<int>(info,0x0C);
    if(capacity<=0 || capacity>g_maxSlots || capacity>65535)throw std::runtime_error("unsupported slot capacity");
    auto* session=g_session();
    if(!session || Read<int>(session,0x14)<0)throw std::runtime_error("session disconnected");
    s->session=(static_cast<uint64_t>(g_epoch)<<32)^reinterpret_cast<uintptr_t>(session)^static_cast<uint32_t>(Read<int>(session,0x14));
    s->capacity=static_cast<uint16_t>(capacity);
    s->activeSlot=Read<uint16_t>(*g_profile,0x1AD);
    if(!s->activeSlot || s->activeSlot>s->capacity)throw std::runtime_error("unknown active unit");
    s->units.clear();
    for(int slot=1;slot<=capacity;++slot) {
        uint8_t brief[25]={};g_brief(info,brief,static_cast<uint16_t>(slot));
        if(!Read<uint32_t>(brief))continue;
        Unit u;u.type=Read<uint32_t>(brief);u.uid=Read<uint64_t>(brief,4);u.slot=Read<uint16_t>(brief,12);
        u.level=brief[14];u.rental=brief[15];u.ship=brief[16];u.lock=brief[17];u.special=brief[18];
        if(u.slot!=slot)throw std::runtime_error("slot snapshot mismatch");
        g_full(info,u.full.data(),u.slot);
        u.fullReady=Read<uint32_t>(u.full.data())==u.type && Read<uint16_t>(u.full.data(),4)==u.slot && Read<uint64_t>(u.full.data(),8)==u.uid;
        s->units.push_back(u);
    }
    Validate(*s);
}
bool GuardSnapshot(Snapshot* out,std::string* reason=nullptr) {
    __try {SnapshotUnsafe(out);return true;}
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION || GetExceptionCode()==EXCEPTION_IN_PAGE_ERROR?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){
        if(reason)*reason="memory fault reading hangar snapshot";
        return false;
    }
}
bool GetSnapshot(Snapshot& out,std::string* reason=nullptr) {
    try {return GuardSnapshot(&out,reason);}catch(const std::exception& e){
        if(reason)*reason=e.what();
        return false;
    }
}
bool SendUnsafe(const uint8_t* bytes,int size) {
    if(!VisibleUnsafe())return false;
    auto* session=g_session();
    if(!session || Read<int>(session,0x14)<0)return false;
    // These are the native session's packet statistics, maintained by every
    // original send site. Never create sockets or accept a client account ID.
    ++*reinterpret_cast<uint32_t*>(session+0x58);
    *reinterpret_cast<uint32_t*>(session+0x5C)+=static_cast<uint32_t>(size);
    return g_send(session,Read<int>(session,0x14),bytes,size,0)!=0;
}
bool Send(const uint8_t* bytes,int size) {
    __try{return SendUnsafe(bytes,size);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool SendSessionUnsafe(const uint8_t* bytes,int size) {
    auto* session=g_session();
    if(!session || Read<int>(session,0x14)<0)return false;
    ++*reinterpret_cast<uint32_t*>(session+0x58);
    *reinterpret_cast<uint32_t*>(session+0x5C)+=static_cast<uint32_t>(size);
    return g_send(session,Read<int>(session,0x14),bytes,size,0)!=0;
}
bool LiveSend(void*,const uint8_t* bytes,int size) {
    __try{return SendSessionUnsafe(bytes,size);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void LiveWrite(void*,const uint8_t* record) {
    __try{if(g_info && *g_info)g_sync(*g_info,record);}__except(EXCEPTION_EXECUTE_HANDLER){}
}
bool LiveOccupied(void*,uint16_t slot) {
    __try {
        if(!g_info || !*g_info)return false;
        uint8_t brief[25]={};g_brief(*g_info,brief,slot);
        return Read<uint32_t>(brief)!=0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void LiveClear(void*,uint16_t slot) {
    __try{if(g_info && *g_info)g_slotClear(*g_info,nullptr,slot);}__except(EXCEPTION_EXECUTE_HANDLER){}
}
bool LiveUserInfo(void*) {
    // The client's own user-info request: its 0x05C1 reply rebuilds the
    // active-unit record (with its new slot) and the GB balance.
    __try {
        if(!g_profile || !*g_profile)return false;
        const auto account=Read<uint32_t>(*g_profile,0x138);
        if(!account)return false;
        uint8_t packet[6]={};
        packet[0]=static_cast<uint8_t>(live::kUserInfoRequest&0xFF);packet[1]=static_cast<uint8_t>(live::kUserInfoRequest>>8);
        memcpy(packet+2,&account,sizeof(account));
        return SendSessionUnsafe(packet,sizeof(packet));
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
uint32_t LiveCapacity() {
    __try {
        if(!g_info || !*g_info || Read<uint8_t>(*g_info,0x20)!=1)return 0;
        const int capacity=Read<int>(*g_info,0x0C);
        return capacity>0 && capacity<=g_maxSlots && capacity<=static_cast<int>(live::kMaxSlots)?static_cast<uint32_t>(capacity):0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
bool CaptureReply(uint32_t opcode,const uint8_t* packet,live::Packet* out) {
    __try{return live::Capture(static_cast<uint16_t>(opcode),packet,out);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void QueueReply(const live::Packet& packet) {
    AcquireSRWLockExclusive(&g_liveLock);
    if(g_liveInbox.size()<512)g_liveInbox.push_back(packet);
    ReleaseSRWLockExclusive(&g_liveLock);
}
// Every decoded server packet passes this native pre-handler before dispatch.
// The hook only copies the replies a pending refresh consumes, then continues.
int __fastcall PacketPre(void* self,void*,uint32_t a,uint32_t b,uint32_t c,uint32_t opcode,const uint8_t* packet) {
    if(InterlockedCompareExchange(&g_liveListening,0,0)) {
        live::Packet copy;
        if(CaptureReply(opcode,packet,&copy))QueueReply(copy);
    }
    return g_packetPre(self,a,b,c,opcode,packet);
}
uint64_t g_liveSession=0;
uint64_t g_progressAt=0;
uint64_t CurrentLiveSession() {
    __try {
        const auto* session=g_session();
        if(!session || Read<int>(session,0x14)<0)return 0;
        return (static_cast<uint64_t>(g_epoch)<<32)^reinterpret_cast<uintptr_t>(session)^static_cast<uint32_t>(Read<int>(session,0x14));
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
void StartLive(LiveKind kind,size_t expectedAcks,const Snapshot& before) {
    std::unordered_set<uint64_t> removed;
    if(kind==LiveKind::GB)for(const auto& action:g_preview.actions)removed.insert(action.first);
    std::vector<uint64_t> survivors;
    for(const auto& unit:before.units)if(!removed.count(unit.uid))survivors.push_back(unit.uid);
    if(survivors.empty() || !before.session || CurrentLiveSession()!=before.session)
        throw std::runtime_error("no stable inventory for reload");
    g_liveSession=before.session;g_progressAt=0;
    AcquireSRWLockExclusive(&g_liveLock);g_liveInbox.clear();ReleaseSRWLockExclusive(&g_liveLock);
    g_liveKind=kind;
    const auto now=GetTickCount64();
    g_live.Begin(expectedAcks,now,std::max<uint64_t>(g_timeout,15000)+expectedAcks*500ull,
                 std::max<uint64_t>(g_timeout,20000),survivors);
    InterlockedExchange(&g_liveListening,1);
}
void StopListening(){InterlockedExchange(&g_liveListening,0);}
void RedrawUnsafe() {if(VisibleUnsafe()){g_ui.BeforeNativeRefresh();g_view(g_grid);g_redraw(g_grid);g_page(g_grid);g_ui.AfterNativeRefresh();}}
void RedrawNow() {__try{RedrawUnsafe();}__except(EXCEPTION_EXECUTE_HANDLER){}}
std::wstring Label(const Unit& u) {
    auto r=g_rules.find(u.type);
    if(r==g_rules.end())return L"未知机体 #"+std::to_wstring(u.type);
    const auto& v=r->second;
    std::wstring name;
    if(!sdgo::localization::TryLookup(sdgo::localization::Kind::UnitName,u.type,v.name,&name))
        name=v.name;
    std::wstring g=v.rank==4?L"S":v.rank==3?L"A":v.rank==2?L"B":L"C";
    if(v.subrank==3)g+=L"S";else if(v.subrank==4)g+=L"R";else if(v.subrank==5)g+=L"U";
    return L"槽位 "+std::to_wstring(u.slot)+L" ["+g+L"] "+name;
}
void Preview(Plan p) {
    g_preview=std::move(p);g_hasPreview=true;
    std::vector<std::wstring> rows;
    for(const auto& a:g_preview.actions)if(a.kind!=Kind::Swap){
        const auto* u=ById(g_preview.before,a.first);
        rows.push_back(Label(*u));
    }
    std::wstring s=L"将兑换 "+std::to_wstring(g_preview.removed)+L" 台；每种机体至少保留 "+std::to_wstring(g_keep)+L" 台。\r\n";
    if(g_scanReward==Kind::GB)s+=L"预计 "+std::to_wstring(g_preview.expectedGB)+L" GB";
    else for(const auto& item:g_preview.expectedItems){
        std::wstring name=L"兑换道具";
        for(const auto& rule:g_rules)if(rule.second.item==item.first && !rule.second.rewardName.empty()){name=rule.second.rewardName;break;}
        std::wstring translated;
        if(sdgo::localization::TryLookup(sdgo::localization::Kind::ItemName,
                                        static_cast<uint32_t>(item.first),name,&translated))
            name.swap(translated);
        s+=name+L" × "+std::to_wstring(item.second)+L"  ";
    }
    s+=L"（实际奖励按服务器原生配置）。\r\n";
    s+=g_includeHighLevel
        ?L"已开启含高等级未锁：锁定、出击、舰队及租赁机体不兑换；同型号优先保留最高等级。"
        :L"锁定、出击中、舰队、租赁及已培养机体不兑换。";
    s+=L"\r\n不同涂装按同型号计数，想保留的机体请先锁定。";
    if(!g_preview.removed)s+=L"\r\n没有可兑换机体：受保护 "+std::to_wstring(g_preview.pinned)+L" 台，详情未齐 "+std::to_wstring(g_preview.detailsMissing)+L" 台。";
    g_api->Log(g_mod,SDGO_LOG_INFO,"duplicate preview: %u units, %u protected, %u missing details, %u candidates",static_cast<unsigned>(g_preview.before.units.size()),static_cast<unsigned>(g_preview.pinned),static_cast<unsigned>(g_preview.detailsMissing),static_cast<unsigned>(g_preview.removed));
    g_ui.Rows(std::move(rows));Status(s);g_ui.State(false,g_preview.removed!=0);
}
void BeginScan(Kind reward) {
    if(Busy())return;
    if(g_needsRelog){Status(L"上一笔状态尚未确认，请重新登录后再操作。");return;}
    Snapshot s;std::string reason;
    if(!GetSnapshot(s,&reason)){
        g_api->Log(g_mod,SDGO_LOG_WARN,"duplicate preview unavailable: %s",reason.empty()?"unknown":reason.c_str());
        if(reason=="unsupported slot capacity")
            Status(L"当前机库槽位超出客户端读取上限，请检查 MaxSlots 配置。");
        else
            Status(L"请打开机库后重试；当前机库数据尚未就绪。");
        return;
    }
    if(reward==Kind::GB) {
        g_scanReward=reward;g_scanning=false;g_detailPending=0;
        Preview(GBPreview(s,g_rules,g_keep,g_includeHighLevel));return;
    }
    g_scanBefore=s;g_scanReward=reward;g_scanIds.clear();g_scanIndex=0;g_detailPending=0;g_hasPreview=false;
    std::map<uint32_t,int> count;for(const auto& u:s.units)++count[u.type];
    for(const auto& u:s.units) {
        const auto r=g_rules.find(u.type);
        if(count[u.type]>g_keep && r!=g_rules.end() && r->second.subrank!=1 && !Protected(u,s.activeSlot) && (g_includeHighLevel || u.level<=1))
            g_scanIds.push_back(u.uid);
    }
    g_ui.Rows({});g_scanning=true;g_ui.State(true,false);
    Status(L"正在逐台向服务器核对重复机体；此步骤不会兑换或删除机体。");
}
void StartPlan(Plan p,const Snapshot& s) {
    g_hasPreview=false;g_ui.State(true,false);
    try {g_runner.Start(std::move(p),s);g_mutating=true;g_nextSend=0;}
    catch(const std::exception&){Status(L"预览之后机库已变化，请重新预览。");}
}
bool Sender(char* out) {
    __try {
        if(!g_profile || !*g_profile)return false;
        memcpy(out,*g_profile+0x161,16);out[16]=0;
        return out[0]!=0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
std::string NewRequestId() {
    GUID guid{};if(FAILED(CoCreateGuid(&guid)))throw std::runtime_error("request identity unavailable");
    char id[37]={};
    snprintf(id,sizeof(id),"%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",guid.Data1,guid.Data2,guid.Data3,
        guid.Data4[0],guid.Data4[1],guid.Data4[2],guid.Data4[3],guid.Data4[4],guid.Data4[5],guid.Data4[6],guid.Data4[7]);
    return id;
}
void SubmitGB() {
    char sender[17]={};if(!Sender(sender)){Status(L"无法准备批量回收请求，尚未发送。");return;}
    const auto id=NewRequestId();
    auto requests=ServerGBRequests(sender,id,g_preview,g_keep,g_sortAfter,g_includeHighLevel);
    g_gbBefore=g_preview.before;g_gbRequests=std::move(requests);g_gbIndex=0;
    g_liveRemoved=g_preview.removed;g_liveExpectedGB=g_preview.expectedGB;
    StartLive(LiveKind::GB,g_gbRequests.size(),g_gbBefore);
    g_submittingGB=true;g_hasPreview=false;g_ui.Arm(false);
    Status(L"正在提交服务端批量回收；完成提交前可以停止。");
    g_api->Log(g_mod,SDGO_LOG_INFO,"server GB batch queued: %s; %u selected units, %u messages; no per-unit detail requests",id.c_str(),static_cast<unsigned>(g_preview.removed),static_cast<unsigned>(g_gbRequests.size()));
}
void BeginSort() {
    if(Busy())return;
    if(g_needsRelog){Status(L"上一笔状态尚未确认，请重新登录后再操作。");return;}
    if(!Visible()){Status(L"请在机体管理页提交整理。");return;}
    try {
        char sender[17]={};if(!Sender(sender)){Status(L"无法准备服务端请求，尚未发送。");return;}
        const auto id=NewRequestId();
        const auto bytes=ServerSortRequest(sender,id);
        // The World answers this send only after the mail procedure returned:
        // 0x06AD once the sort committed, 0x079F when it was refused.
        Snapshot before;
        if(!GetSnapshot(before)){Status(L"机库尚未就绪，未发送整理请求。");return;}
        StartLive(LiveKind::Sort,1,before);g_live.SendsDone();g_hasPreview=false;
        if(!Send(bytes.data(),static_cast<int>(bytes.size()))){g_live.Abort();StopListening();Status(L"无法提交服务端整理，请检查连接。");return;}
        Status(L"正在服务器整理机库……");
        g_api->Log(g_mod,SDGO_LOG_INFO,"server sort request submitted: %s; waiting for the server's answer",id.c_str());
    }catch(const std::exception&){Status(L"服务端整理请求未完成，请重新登录核对。");}
}

void UiRefreshUnsafe() {g_ui.AfterNativeRefresh();}
void UiRefresh() {__try {UiRefreshUnsafe();} __except(EXCEPTION_EXECUTE_HANDLER){g_ui.Detach();}}
void BeforeRefreshUnsafe() {g_ui.BeforeNativeRefresh();}
void BeforeRefresh() {__try {BeforeRefreshUnsafe();} __except(EXCEPTION_EXECUTE_HANDLER){g_ui.Detach();}}
void CloseUi() {__try {g_ui.Close();} __except(EXCEPTION_EXECUTE_HANDLER){g_ui.Detach();}}
bool AttachUi(void* self) {__try {if(!g_ui.Attach(self))return false;g_ui.Options(g_keep,g_includeHighLevel);return true;} __except(EXCEPTION_EXECUTE_HANDLER){g_ui.Detach();return false;}}

uint8_t* DestroyPopupBgUnsafe(void* self) {
    if(!self)return nullptr;
    auto* bg=Read<uint8_t*>(self,0xBC);
    if(!bg && g_uiFind) {
        if(auto* dialog=Read<void*>(self,0x44)) {
            ui::NativeString key{};
            const wchar_t name[]=L"BGIcon";
            memcpy(key.data.small,name,sizeof(name));
            key.length=6;key.capacity=7;
            bg=static_cast<uint8_t*>(g_uiFind(dialog,&key,1));
            if(bg)memcpy(static_cast<uint8_t*>(self)+0xBC,&bg,sizeof(bg));
        }
    }
    return bg;
}
void ClearDestroyPopupDim(void* self,const char* context) {
    __try {
        if(auto* bg=DestroyPopupBgUnsafe(self)) {
            if(bg[0x162]) {
                bg[0x162]=0;
                if(g_api && g_api->Log)
                    g_api->Log(g_mod,SDGO_LOG_WARN,"%s: cleared stuck dismantle modal black dimmer overlay",context);
            }
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){}
}
uint32_t ModalStackCountSafe() {
    __try {
        if(!g_modalMgr || !*g_modalMgr)return 0;
        return Read<uint32_t>(*g_modalMgr,0x58);
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
uint8_t DestroyPopupBgVisibleSafe(void* self) {
    __try {
        auto* bg=DestroyPopupBgUnsafe(self);
        return bg?bg[0x162]:0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
void __fastcall DestroyPopupInit(void* self,void*) {
    if(g_destroyInit)g_destroyInit(self);
    static bool logged=false;
    if(!logged && g_api && g_api->Log) {
        logged=true;
        g_api->Log(g_mod,SDGO_LOG_INFO,"destroy popup init observed: bg_after=%u",DestroyPopupBgVisibleSafe(self));
    }
    ClearDestroyPopupDim(self,"destroy popup init");
}
uint32_t __stdcall DestroyPopupUIEvent(void* self,uint32_t event,uintptr_t second,void* control) {
    const uint32_t countBefore=ModalStackCountSafe();
    const uint8_t bgBefore=DestroyPopupBgVisibleSafe(self);
    const uint32_t result=g_destroyEvent?g_destroyEvent(self,event,second,control):0;
    const uint32_t countAfter=ModalStackCountSafe();
    const uint8_t bgAfter=DestroyPopupBgVisibleSafe(self);
    if(bgAfter && g_modalMgr && countAfter<=countBefore && (!bgBefore || event==0x101))
        ClearDestroyPopupDim(self,"destroy popup modal push rejected");
    return result;
}
void __fastcall Init(void* self,void*) {
    g_ui.Detach();g_grid=nullptr;
    g_hasPreview=false;g_scanning=false;g_detailPending=0;
    g_submittingGB=false;g_gbRequests.clear();
    if(g_mutating){g_runner.Disconnect();g_mutating=false;g_needsRelog=true;}
    g_init(self);
    g_grid=static_cast<uint8_t*>(self);g_gridVtable=Read<void*>(self);g_thread=GetCurrentThreadId();
    try {
        if(!AttachUi(self))g_api->Log(g_mod,SDGO_LOG_ERROR,"native unit-management UI unavailable; no external UI fallback");
        else g_api->Log(g_mod,SDGO_LOG_INFO,"native unit-management UI attached; app state %u",sdgo::inventory::AppState(g_app()));
    }catch(const std::exception&){g_ui.Detach();g_api->Log(g_mod,SDGO_LOG_ERROR,"native unit-management UI initialization failed");}
}
void HandleButton(void* self,void* control) {
    // An unsupported/incomplete Mod page must not swallow native lock/delete
    // events. The original service continues to own its original controls.
    if(!g_ui.Owns(self)){
        if(g_ui.Click(control)!=ui::Action::None)g_api->Log(g_mod,SDGO_LOG_WARN,"unit-management button receiver does not match attached page");
        g_button(self,control);return;
    }
    if(!Visible()){
        g_api->Log(g_mod,SDGO_LOG_WARN,"unit-management click ignored: page or app state unavailable");return;
    }
    const auto action=g_ui.Click(control);
    if(action!=ui::Action::None)g_api->Log(g_mod,SDGO_LOG_INFO,"unit-management action %d; app state %u",static_cast<int>(action),sdgo::inventory::AppState(g_app()));
    if(action==ui::Action::None) {
        if(!g_ui.Exchange() && !Busy())g_button(self,control);
        return;
    }
    if(action==ui::Action::Cancel) {
        if(g_submittingGB){
            // Without the final commit message the server executes nothing.
            g_submittingGB=false;g_gbRequests.clear();g_live.Abort();StopListening();
            Status(L"已停止提交，没有发送批量执行指令。");
        }
        else if(g_scanning){g_scanning=false;g_detailPending=0;Status(L"预览已取消，没有发送兑换请求。");}
        else if(g_mutating){g_runner.Cancel();Status(L"停止追加请求；等待最后一笔已发送请求的结果。");}
        else if(g_live.state()!=live::State::Idle){
            if(g_live.committed())Status(L"服务器已确认，正在同步机库和余额，请稍候。");
            else Status(g_liveKind==LiveKind::Sort
                ?L"服务器正在执行本次整理并刷新机库，请稍候完成。"
                :L"服务器正在执行本次 GB 批量回收并刷新机库，请稍候完成。");
        }
        else {g_hasPreview=false;g_ui.Close();RedrawNow();}
    }else if(action==ui::Action::Previous)g_ui.Page(-1);
    else if(action==ui::Action::Next)g_ui.Page(1);
    else if(!Busy()) {
        if(action==ui::Action::Sort){g_ui.Close();BeginSort();}
        if(action==ui::Action::Open) {
            g_hasPreview=false;g_ui.Rows({});g_ui.State(false,false);g_ui.Options(g_keep,g_includeHighLevel);
            Status(std::wstring(L"重复机体兑换：先选择奖励并预览。\n按机体编号统计，每种至少保留 ")+std::to_wstring(g_keep)+L" 台。"+
                   (g_includeHighLevel
                    ?L"\n已开启含高等级未锁：锁定、出击、舰队及租赁不兑换；优先保留高等级。"
                    :L"\n锁定、出击、舰队、租赁及已培养机体不兑换；自定义机体请先锁定。"));
            g_ui.Open();
        }
        if(action==ui::Action::ToggleKeep) {
            g_keep=(g_keep==2)?1:(g_keep==1)?3:(g_keep==3)?4:(g_keep==4)?5:2;
            g_hasPreview=false;g_ui.Arm(false);g_ui.Rows({});g_ui.Options(g_keep,g_includeHighLevel);
            Status(L"已切换保留数量为每种至少 "+std::to_wstring(g_keep)+L" 台；请重新点击预览核对清单。");
        }
        if(action==ui::Action::ToggleHighLevel) {
            g_includeHighLevel=!g_includeHighLevel;
            g_hasPreview=false;g_ui.Arm(false);g_ui.Rows({});g_ui.Options(g_keep,g_includeHighLevel);
            Status(g_includeHighLevel
                ?L"已开启「含高等级未锁」：将纳入未锁定的高等级重复机体（优先保留最高等级）；请重新预览。"
                :L"已关闭「含高等级未锁」：高等级机体保持受保护；请重新预览。");
        }
        if(action==ui::Action::GB || action==ui::Action::Item) {g_ui.Arm(false);BeginScan(action==ui::Action::GB?Kind::GB:Kind::Item);}
        if(action==ui::Action::Confirm && g_hasPreview) {
            Snapshot s;
            if(!GetSnapshot(s) || !(g_preview.serverBatch?SameGBPreview(g_preview.before,s):SamePreview(g_preview.before,s))) {g_hasPreview=false;Status(L"机库或机体状态已变化，请重新预览。");}
            else if(!g_ui.Armed())g_ui.Arm(true);
            else if(g_preview.serverBatch)SubmitGB();
            else StartPlan(g_preview,s);
        }
    }
    g_ui.State(Busy(),g_hasPreview && g_preview.removed!=0);
}
void __fastcall ButtonClicked(void* self,void*,void* control) {
    // Unrelated native dialogs retain their original event handling.
    if(!g_ui.Owns(self)){g_button(self,control);return;}
    try {HandleButton(self,control);}catch(const std::exception&){Stop(L"界面或机库发生变化，请重新登录核对。");}
}
void __fastcall ViewList(void* self,void*) {
    if(g_ui.Owns(self))BeforeRefresh();
    g_view(self);
    if(g_ui.Owns(self))UiRefresh();
}
void __fastcall Redraw(void* self,void*) {
    if(g_ui.Owns(self))BeforeRefresh();
    g_redraw(self);
    if(g_ui.Owns(self))UiRefresh();
}
void FinishLive() {
    StopListening();
    const auto result=g_live.result();
    const bool sort=g_liveKind==LiveKind::Sort;
    if(result==live::Result::Refreshed) {
        g_needsRelog=false;RedrawNow();
        if(sort)Status(L"整理完成，机库已刷新。");
        else Status(L"已回收 "+std::to_wstring(g_liveRemoved)+L" 台，机库与 GB 已刷新（奖励以服务器配置为准）。");
        g_api->Log(g_mod,SDGO_LOG_INFO,"%s committed; hangar refreshed live: %u pages, %u records, %u stale slots cleared",
            sort?"server sort":"server GB batch",g_live.pages(),g_live.written(),g_live.cleared());
    } else if(result==live::Result::Refused) {
        g_needsRelog=false;
        Status(sort?L"服务器未执行整理，机库保持不变。":L"服务器未执行回收，机体与 GB 保持不变。");
        g_api->Log(g_mod,SDGO_LOG_WARN,"%s refused by the server; nothing changed",sort?"server sort":"server GB batch");
    } else {
        g_needsRelog=true;
        if(g_live.committed())
            Status(sort?L"整理已完成，机库同步未完成。请重新登录查看。":L"回收已完成，机库或 GB 同步未完成。请重新登录查看，不要重复兑换。");
        else
            Status(sort?L"尚未收到整理确认，请重新登录核对。":L"回收结果尚未确认，请重新登录核对，不要重复兑换。");
        g_api->Log(g_mod,SDGO_LOG_ERROR,"%s: server answer or slot pages incomplete (%u/%u acknowledged, %u/%u pages); committed=%u missing=%u read retries=%u; relog required",
            sort?"server sort":"server GB batch",static_cast<unsigned>(g_live.acknowledged()),static_cast<unsigned>(g_live.expected()),
            g_live.accounted(),g_live.pages(),static_cast<unsigned>(g_live.committed()),static_cast<unsigned>(g_live.missing()),g_live.retries());
    }
    RecordTestReply();
}
void PumpLive() {
    if(g_live.state()==live::State::Idle)return;
    if(CurrentLiveSession()!=g_liveSession){g_live.Abort();FinishLive();return;}
    std::vector<live::Packet> packets;
    AcquireSRWLockExclusive(&g_liveLock);packets.swap(g_liveInbox);ReleaseSRWLockExclusive(&g_liveLock);
    const uint32_t capacity=LiveCapacity();
    live::Io io;io.send=&LiveSend;io.write=&LiveWrite;io.occupied=&LiveOccupied;io.clear=&LiveClear;io.user_info=&LiveUserInfo;
    const auto now=GetTickCount64();
    const auto retries=g_live.retries();
    const auto was=g_live.state();
    if(g_live.Tick(now,capacity,packets,io)){FinishLive();return;}
    if(g_live.retries()!=retries)
        g_api->Log(g_mod,SDGO_LOG_WARN,"committed hangar refresh stalled: %u/%u pages, %u expected units missing, read retry %u",
            g_live.accounted(),g_live.pages(),static_cast<unsigned>(g_live.missing()),g_live.retries());
    if(g_live.committed() && (now>=g_progressAt || g_live.state()!=was || g_live.retries()!=retries)) {
        const auto done=g_liveKind==LiveKind::Sort?std::wstring(L"整理已完成。"):
            L"已回收 "+std::to_wstring(g_liveRemoved)+L" 台。";
        if(g_live.state()==live::State::AwaitInfo)Status(done+L"正在同步 GB 和出击机体。");
        else Status(done+L"正在同步机库 "+std::to_wstring(g_live.accounted())+L"/"+
                    std::to_wstring(g_live.pages())+L" 页。");
        g_progressAt=now+1000;
    }
}
void Pump() {
    const auto now=GetTickCount64();
    if(g_pumping || now<g_nextTick || (g_thread && GetCurrentThreadId()!=g_thread))return;
    g_pumping=true;g_nextTick=now+75;
    try {
        if(!Visible()) {
            // Closing the page invalidates previews and the second confirmation.
            g_hasPreview=false;
            if(g_ui.Ready())CloseUi();
        } else UiRefresh();
        if(g_submittingGB) {
            Snapshot current;
            if(!GetSnapshot(current) || !SameGBPreview(g_gbBefore,current)) {
                // The commit message is last; without it the server executes nothing.
                g_submittingGB=false;g_gbRequests.clear();g_live.Abort();StopListening();
                Status(L"机库已变化，取消批量提交；请重新预览。");
            }else {
                for(int sent=0;sent<4 && g_submittingGB && g_gbIndex<g_gbRequests.size();++sent) {
                    const auto& packet=g_gbRequests[g_gbIndex];
                    if(!Send(packet.data(),static_cast<int>(packet.size()))){g_live.Abort();StopListening();Stop(L"提交状态不明，请重新登录核对；不会自动重试。");break;}
                    ++g_gbIndex;
                }
                if(g_submittingGB && g_gbIndex==g_gbRequests.size()) {
                    g_submittingGB=false;g_gbRequests.clear();g_live.SendsDone();
                    CloseUi();Status(L"已提交服务端批量回收，正在等待服务器确认……");
                }
            }
        }
        PumpLive();
        if(g_scanning || g_mutating) {
            Snapshot s;
            if(!GetSnapshot(s)){Stop(L"已停止：已离开机库或连接发生变化。请重新登录核对最后一笔状态。");g_pumping=false;return;}
            if(g_scanning) {
                if(!SameLayout(s,g_scanBefore)){Stop(L"机库在预览期间变化，已取消，请重新预览。");g_pumping=false;return;}
                if(g_detailPending) {
                    const auto* u=ById(s,g_detailPending);
                    if(g_detailObserved && u && u->fullReady){++g_scanIndex;g_detailPending=0;}
                    else if(now-g_scanSent>=g_timeout){Stop(L"机体详情未完整同步，未执行兑换；请重新登录后重试。");g_pumping=false;return;}
                }
                if(!g_detailPending && g_scanIndex<g_scanIds.size() && now>=g_nextSend) {
                    g_detailPending=g_scanIds[g_scanIndex];g_detailObserved=false;g_scanSent=now;
                    DetailPacket p;p.uid=g_detailPending;
                    if(!Send(reinterpret_cast<const uint8_t*>(&p),sizeof(p)))Stop(L"无法请求机体详情；没有执行兑换。");
                    g_nextSend=now+g_interval;
                    Status(L"正在核对详情 "+std::to_wstring(g_scanIndex+1)+L" / "+std::to_wstring(g_scanIds.size())+L"；尚未兑换。");
                }
                if(g_scanning && !g_detailPending && g_scanIndex==g_scanIds.size()) {
                    g_scanning=false;Preview(Duplicates(s,g_rules,g_keep,g_scanReward,false,g_includeHighLevel));
                }
            } else {
                const auto completedBefore=g_runner.completed();
                g_runner.Observe(s,now,g_timeout);
                if(g_runner.completed()>completedBefore)RecordTestReply(Count32(g_runner.completed()-completedBefore));
                if(g_runner.state()==State::Ready && now>=g_nextSend) {
                    if(const auto* a=g_runner.Next(s)) {
                        const auto bytes=Packet(*a);
                        g_runner.Sent(now,Send(bytes.data(),static_cast<int>(bytes.size())));
                        g_nextSend=now+g_interval;
                    }
                }
                const auto state=g_runner.state();
                if(state==State::Complete) {
                    g_mutating=false;CloseUi();RedrawNow();
                    Status(L"已确认兑换 "+std::to_wstring(g_runner.completed())+L" 台；奖励以服务器配置为准。");
                    g_api->Log(g_mod,SDGO_LOG_INFO,"completed %u native operations",static_cast<unsigned>(g_runner.completed()));
                    if(g_sortAfter && g_runner.completed())BeginSort();
                } else if(state==State::Unknown) {
                    g_mutating=false;g_needsRelog=true;Status(L"操作已暂停。已确认 "+std::to_wstring(g_runner.completed())+L" 笔，最后一笔状态未知。\r\n请重新登录核对；不会自动重试，请勿立即再次兑换。");
                } else if(state==State::Stopped) {
                    g_mutating=false;CloseUi();RedrawNow();Status(L"已停止，保留已确认的 "+std::to_wstring(g_runner.completed())+L" 笔结果。需要继续时请重新预览。");
                } else Status(L"正在等待服务器确认 "+std::to_wstring(g_runner.completed())+L" / "+std::to_wstring(g_runner.total())+L"。可停止，不会回滚已确认结果。");
            }
        }
    }catch(const std::exception&){Stop(L"已暂停：机库数据未通过校验，请重新登录后重试。");}
    g_ui.State(Busy(),g_hasPreview && g_preview.removed!=0);
    g_pumping=false;
}
BOOL WINAPI Peek(LPMSG msg,HWND hwnd,UINT lo,UINT hi,UINT remove) {
    const auto result=g_peek(msg,hwnd,lo,hi,remove);Pump();return result;
}
void __fastcall Page(void* self,void*) {
    if(g_ui.Owns(self))BeforeRefresh();
    g_page(self);g_grid=static_cast<uint8_t*>(self);g_gridVtable=Read<void*>(self);g_thread=GetCurrentThreadId();
    if(g_ui.Owns(self))UiRefresh();
}
void __fastcall Clear(void* self,void*) {
    if(g_live.state()!=live::State::Idle){g_live.Abort();StopListening();}
    ++g_epoch;g_hasPreview=false;g_scanning=false;g_detailPending=0;
    g_submittingGB=false;g_gbRequests.clear();
    if(g_mutating){g_runner.Disconnect();g_mutating=false;Status(L"连接或机库缓存已重建，请重新预览。");}
    g_clear(self);
    g_needsRelog=false;
    g_ui.State(Busy(),false);
}
void __fastcall Sync(void* self,void*,const uint8_t* data) {
    g_sync(self,data);
    if(GetCurrentThreadId()==g_thread && data && g_detailPending && Read<uint64_t>(data,8)==g_detailPending && !g_detailObserved) {
        g_detailObserved=true;
        RecordTestReply();
    }
}
bool LoadRules(const std::wstring& path) {
    std::ifstream f(path,std::ios::binary);if(!f)return false;
    std::string line;
    while(std::getline(f,line)) {
        if(line.empty() || line[0]=='#')continue;
        if(!line.empty() && line.back()=='\r')line.pop_back();
        std::istringstream row(line);Rule r;
        if(!(row>>r.unit>>r.rank>>r.subrank>>r.gb>>r.item>>r.amount) || !r.unit || r.rank<1 || r.rank>4 || r.subrank<1 || r.subrank>5 || r.gb<0 || r.item<0 || r.amount<0 || g_rules.count(r.unit))return false;
        if(row.peek()=='\t')row.get();
        std::string name,rewardName;std::getline(row,name,'\t');std::getline(row,rewardName);
        r.name=Wide(name);r.rewardName=Wide(rewardName);g_rules[r.unit]=std::move(r);
    }
    return !g_rules.empty();
}
bool LoadCatalogRules(
    const std::wstring& modDirectory,CatalogRuleStats& stats,std::string& error) {
    std::wstring directory=modDirectory;
    while(!directory.empty() && (directory.back()==L'\\' || directory.back()==L'/'))
        directory.pop_back();
    const auto separator=directory.find_last_of(L"\\/");
    if(separator==std::wstring::npos)return false;
    const std::wstring path=directory.substr(0,separator)+
        L"\\unit_catalog\\catalog.bin";
    const DWORD attributes=GetFileAttributesW(path.c_str());
    if(attributes==INVALID_FILE_ATTRIBUTES) {
        const DWORD code=GetLastError();
        if(code==ERROR_FILE_NOT_FOUND || code==ERROR_PATH_NOT_FOUND)return false;
        error="cannot inspect imported unit catalog; Win32="+std::to_string(code);
        return true;
    }
    if(attributes&FILE_ATTRIBUTE_DIRECTORY) {
        error="imported unit catalog path is not a file";
        return true;
    }
    sdgo::unit_catalog::Catalog catalog;
    if(!catalog.Load(path,error))return true;
    try {stats=MergeCatalogRules(g_rules,catalog);}
    catch(const std::exception& exception){error=exception.what();}
    return true;
}
template<class T>bool Bind(T& fn,const char* name){fn=reinterpret_cast<T>(g_api->Symbol(g_mod,name));return fn!=nullptr;}

void ObserverBasicUnsafe(SdgoHangarGameTestSnapshotV1* output) {
    output->visible=VisibleUnsafe()?1u:0u;
    if(g_info && *g_info) {
        auto* info=*g_info;
        output->loaded=Read<uint8_t>(info,0x20)==1?1u:0u;
        const int capacity=Read<int>(info,0x0C);
        if(capacity>0 && capacity<=65535)output->capacity=static_cast<uint32_t>(capacity);
    }
    if(g_profile && *g_profile)output->active_slot=Read<uint16_t>(*g_profile,0x1AD);
    if(g_session) {
        auto* session=g_session();
        if(session && Read<int>(session,0x14)>=0)
            output->session=(static_cast<uint64_t>(g_epoch)<<32)^reinterpret_cast<uintptr_t>(session)^static_cast<uint32_t>(Read<int>(session,0x14));
    }
}
bool ObserverBasic(SdgoHangarGameTestSnapshotV1* output) {
    __try{ObserverBasicUnsafe(output);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
ui::Action ObserverAction(uint32_t action) {
    switch(action) {
    case SDGO_HANGAR_GAME_TEST_ACTION_SORT:return ui::Action::Sort;
    case SDGO_HANGAR_GAME_TEST_ACTION_OPEN:return ui::Action::Open;
    case SDGO_HANGAR_GAME_TEST_ACTION_GB:return ui::Action::GB;
    case SDGO_HANGAR_GAME_TEST_ACTION_ITEM:return ui::Action::Item;
    case SDGO_HANGAR_GAME_TEST_ACTION_CONFIRM:return ui::Action::Confirm;
    case SDGO_HANGAR_GAME_TEST_ACTION_CANCEL:return ui::Action::Cancel;
    case SDGO_HANGAR_GAME_TEST_ACTION_TOGGLE_KEEP:return ui::Action::ToggleKeep;
    case SDGO_HANGAR_GAME_TEST_ACTION_TOGGLE_HIGH_LEVEL:return ui::Action::ToggleHighLevel;
    default:return ui::Action::None;
    }
}
bool ObserverActionReady(ui::Action action,void*& control) {
    if(!g_grid || !g_thread || GetCurrentThreadId()!=g_thread || !g_ui.Owns(g_grid) || !Visible())return false;
    control=g_ui.ControlFor(action);
    if(!control || g_ui.Click(control)!=action)return false;
    if(action==ui::Action::Sort)return !Busy() && !g_needsRelog && !g_ui.Exchange();
    if(action==ui::Action::Open)return !Busy() && !g_ui.Exchange();
    if(action==ui::Action::ToggleKeep || action==ui::Action::ToggleHighLevel)
        return !Busy() && g_ui.Exchange();
    if(action==ui::Action::GB || action==ui::Action::Item) {
        if(Busy() || g_needsRelog || !g_ui.Exchange())return false;
        Snapshot snapshot;return GetSnapshot(snapshot);
    }
    if(action==ui::Action::Confirm) {
        if(Busy() || !g_ui.Exchange() || !g_hasPreview || !g_preview.removed)return false;
        Snapshot snapshot;
        return GetSnapshot(snapshot) &&
            (g_preview.serverBatch?SameGBPreview(g_preview.before,snapshot):SamePreview(g_preview.before,snapshot));
    }
    return action==ui::Action::Cancel;
}
uint8_t ObserverUnitFlags(const Unit& unit) {
    return static_cast<uint8_t>(
        (unit.rental?SDGO_HANGAR_GAME_TEST_UNIT_RENTAL:0) |
        (unit.ship?SDGO_HANGAR_GAME_TEST_UNIT_SHIP:0) |
        (unit.lock?SDGO_HANGAR_GAME_TEST_UNIT_LOCKED:0) |
        (unit.special?SDGO_HANGAR_GAME_TEST_UNIT_SPECIAL:0) |
        (unit.fullReady?SDGO_HANGAR_GAME_TEST_UNIT_FULL_READY:0));
}
uint32_t ObserverProtection(const Unit& unit,uint16_t activeSlot) {
    return (unit.slot==activeSlot?SDGO_HANGAR_GAME_TEST_PROTECTED_ACTIVE:0) |
        (unit.rental?SDGO_HANGAR_GAME_TEST_PROTECTED_RENTAL:0) |
        (unit.ship?SDGO_HANGAR_GAME_TEST_PROTECTED_SHIP:0) |
        (unit.lock?SDGO_HANGAR_GAME_TEST_PROTECTED_LOCKED:0) |
        (unit.special?SDGO_HANGAR_GAME_TEST_PROTECTED_SPECIAL:0) |
        (unit.level>1?SDGO_HANGAR_GAME_TEST_PROTECTED_DEVELOPED:0) |
        (!unit.fullReady?SDGO_HANGAR_GAME_TEST_PROTECTED_DETAIL_MISSING:0);
}
}

static int HangarGameTestGetSnapshot(
    SdgoHangarGameTestSnapshotV1* output) {
    if(!output || output->size<sizeof(SdgoHangarGameTestSnapshotV1) ||
       output->version!=SDGO_GAME_TEST_PAGE_OBSERVER_VERSION)return 0;
    SdgoHangarGameTestSnapshotV1 result{};
    result.size=sizeof(result);result.version=SDGO_GAME_TEST_PAGE_OBSERVER_VERSION;
    result.run_hash=SyncTestObserver();result.process_id=GetCurrentProcessId();result.ui_thread_id=g_thread;
    result.generation=g_epoch;result.action_sequence=g_testObserver.actionSequence;
    result.reply_sequence=g_testObserver.replySequence;result.last_action=g_testObserver.lastAction;
    result.preview_removed=Count32(g_preview.removed);result.busy=Busy()?1u:0u;
    result.armed=g_ui.Armed()?1u:0u;result.needs_relog=g_needsRelog?1u:0u;
    result.runner_state=static_cast<uint32_t>(g_runner.state());
    result.runner_completed=Count32(g_runner.completed());result.runner_total=Count32(g_runner.total());
    result.submit_index=Count32(g_gbIndex);result.submit_total=Count32(g_gbRequests.size());
    result.live_state=static_cast<uint32_t>(g_live.state());result.live_generation=g_live.generation();
    result.live_result=static_cast<uint32_t>(g_live.result());result.live_pages=g_live.pages();
    result.live_cleared=g_live.cleared();
    result.keep_copies=static_cast<uint16_t>(g_keep);
    result.include_high_level=g_includeHighLevel?1u:0u;
    ObserverBasic(&result);
    if(result.visible && g_thread && GetCurrentThreadId()==g_thread) {
        Snapshot snapshot;
        if(GetSnapshot(snapshot)) {
            result.loaded=1;result.session=snapshot.session;result.capacity=snapshot.capacity;
            result.active_slot=snapshot.activeSlot;result.unit_count=Count32(snapshot.units.size());
        }
    }
    memcpy(output,&result,sizeof(result));
    return 1;
}

static int HangarGameTestGetUnits(
    uint64_t runHash,uint32_t offset,SdgoHangarGameTestUnitV1* output,
    uint32_t elementSize,uint32_t capacity) {
    if(!runHash || runHash!=SyncTestObserver() || !output || !capacity ||
       elementSize!=sizeof(SdgoHangarGameTestUnitV1) || !g_thread ||
       GetCurrentThreadId()!=g_thread || !g_grid || !g_ui.Owns(g_grid) || !Visible())return 0;
    Snapshot snapshot;
    if(!GetSnapshot(snapshot) || offset>=snapshot.units.size())return 0;
    const size_t count=std::min<size_t>(capacity,snapshot.units.size()-offset);
    for(size_t i=0;i<count;++i) {
        const auto& source=snapshot.units[offset+i];
        SdgoHangarGameTestUnitV1 unit{};
        unit.uid=source.uid;unit.unit_id=source.type;unit.slot=source.slot;unit.level=source.level;
        unit.flags=ObserverUnitFlags(source);
        unit.protection_flags=ObserverProtection(source,snapshot.activeSlot);
        output[i]=unit;
    }
    return static_cast<int>(count);
}

static int HangarGameTestAction(
    uint64_t runHash,uint32_t actionValue) {
    if(!runHash || runHash!=SyncTestObserver())return 0;
    const auto action=ObserverAction(actionValue);void* control=nullptr;
    if(action==ui::Action::None || !ObserverActionReady(action,control))return 0;
    ButtonClicked(g_grid,nullptr,control);
    ++g_testObserver.actionSequence;g_testObserver.lastAction=actionValue;
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl SdgoHangarGameTestGetSnapshotV1(
    SdgoHangarGameTestSnapshotV1* output) {
    __try{return HangarGameTestGetSnapshot(output);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
extern "C" __declspec(dllexport) int __cdecl SdgoHangarGameTestGetUnitsV1(
    uint64_t runHash,uint32_t offset,SdgoHangarGameTestUnitV1* output,
    uint32_t elementSize,uint32_t capacity) {
    __try{return HangarGameTestGetUnits(runHash,offset,output,elementSize,capacity);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
extern "C" __declspec(dllexport) int __cdecl SdgoHangarGameTestActionV1(
    uint64_t runHash,uint32_t actionValue) {
    __try{return HangarGameTestAction(runHash,actionValue);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}

SDGO_MOD_ENTRY {
    g_api=api;g_mod=mod;

    bool bound=Bind(g_slotClear,"hangar.slot_clear") && Bind(g_view,"hangar.view_list") && Bind(g_redraw,"hangar.redraw") && Bind(g_info,"hangar.info_global") && Bind(g_profile,"hangar.profile_global") && Bind(g_brief,"hangar.brief") && Bind(g_full,"hangar.full") && Bind(g_session,"hangar.session") && Bind(g_send,"net.send_packet") && Bind(g_app,"game.app");
    if(!bound)return 0;
    g_keep=api->SettingInt(mod,"KeepCopies",2);
    const int configuredMaxSlots=api->SettingInt(mod,"MaxSlots",6000);
    int interval=api->SettingInt(mod,"RequestIntervalMs",150),timeout=api->SettingInt(mod,"ReplyTimeoutMs",10000);
    if(g_keep<1 || g_keep>20 || configuredMaxSlots<1 || configuredMaxSlots>65535 || interval<50 || interval>10000 || timeout<1000 || timeout>60000)return 0;
    g_maxSlots=NormalizeMaxSlots(configuredMaxSlots);
    if(configuredMaxSlots==kLegacyDefaultMaxSlots && g_maxSlots!=configuredMaxSlots)
        api->Log(mod,SDGO_LOG_INFO,"upgraded legacy MaxSlots=1200 to %d for expanded hangar compatibility",g_maxSlots);
    g_interval=static_cast<DWORD>(interval);g_timeout=static_cast<DWORD>(timeout);g_sortAfter=api->SettingInt(mod,"SortAfterExchange",1)!=0;
    g_includeHighLevel=api->SettingInt(mod,"IncludeHighLevel",0)!=0;
    char rules[256]={};api->SettingString(mod,"RulesFile","units.tsv",rules,sizeof(rules));
    std::string relative=rules;
    if(relative.empty() || relative.find(':')!=std::string::npos || relative.find("..")!=std::string::npos || relative[0]=='/' || relative[0]=='\\')return 0;
    const std::wstring modDirectory=api->ModDirectory(mod);
    try {if(!LoadRules(modDirectory+L"\\"+Wide(relative)))return 0;}catch(const std::exception&){return 0;}
    CatalogRuleStats catalogStats;std::string catalogError;
    const bool catalogPresent=LoadCatalogRules(modDirectory,catalogStats,catalogError);
    if(catalogPresent && !catalogError.empty())
        api->Log(mod,SDGO_LOG_WARN,"imported unit rules skipped: %s; using %u explicit rules",
            catalogError.c_str(),static_cast<unsigned>(g_rules.size()));
    else if(catalogPresent)
        api->Log(mod,SDGO_LOG_INFO,
            "imported unit rules: %u added, %u explicit overrides, %u unknown grades, %u ambiguous grades",
            static_cast<unsigned>(catalogStats.added),
            static_cast<unsigned>(catalogStats.explicitRules),
            static_cast<unsigned>(catalogStats.unknownGrades),
            static_cast<unsigned>(catalogStats.ambiguousGrades));
    if(!g_ui.Bind(api,mod))return 0;
    if(!api->HookCode(mod,"hangar.init",reinterpret_cast<void*>(&Init),reinterpret_cast<void**>(&g_init)) ||
       !api->HookCode(mod,"hangar.button_clicked",reinterpret_cast<void*>(&ButtonClicked),reinterpret_cast<void**>(&g_button)) ||
       !api->HookCode(mod,"hangar.view_list",reinterpret_cast<void*>(&ViewList),reinterpret_cast<void**>(&g_view)) ||
       !api->HookCode(mod,"hangar.redraw",reinterpret_cast<void*>(&Redraw),reinterpret_cast<void**>(&g_redraw)) ||
       !api->HookCode(mod,"hangar.page_frame",reinterpret_cast<void*>(&Page),reinterpret_cast<void**>(&g_page)) ||
       !api->HookCode(mod,"hangar.clear",reinterpret_cast<void*>(&Clear),reinterpret_cast<void**>(&g_clear)) ||
       !api->HookCode(mod,"hangar.sync_full",reinterpret_cast<void*>(&Sync),reinterpret_cast<void**>(&g_sync)) ||
       !api->HookCode(mod,"hangar.packet_prehandler",reinterpret_cast<void*>(&PacketPre),reinterpret_cast<void**>(&g_packetPre)) ||
       !api->HookImport(mod,"user32.dll","PeekMessageW",reinterpret_cast<void*>(&Peek),reinterpret_cast<void**>(&g_peek)))return 0;
    Bind(g_uiFind,"hangar.ui_find_control");
    g_modalMgr=reinterpret_cast<void**>(api->Symbol(mod,"hangar.modal_manager_global"));
    if(api->Symbol(mod,"hangar.destroy_popup_init") &&
       !api->HookCode(mod,"hangar.destroy_popup_init",reinterpret_cast<void*>(&DestroyPopupInit),reinterpret_cast<void**>(&g_destroyInit)))return 0;
    if(api->Symbol(mod,"hangar.destroy_popup_ui_event") &&
       !api->HookCode(mod,"hangar.destroy_popup_ui_event",reinterpret_cast<void*>(&DestroyPopupUIEvent),reinterpret_cast<void**>(&g_destroyEvent)))return 0;
    api->Log(mod,SDGO_LOG_INFO,"ready: in-game unit-management page, native authenticated hangar actions with live refresh, %u unit rules; no SQL credentials",static_cast<unsigned>(g_rules.size()));
    return 1;
}
