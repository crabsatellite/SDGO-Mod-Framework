#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <stdexcept>
#include <utility>
#include <vector>
#include "sdgo/sdgo_api.h"
#include "sdgo/storage_claim_model.h"
#include "sdgo/inventory_app_state.h"
#include "sdgo/game_test_page_observer.h"
#include "sdgo/storage_extension.h"
#include "held_requests.h"
#include "native_ui.h"
#include "storage_extension_registry.h"

namespace {
using namespace sdgo::storage;
static_assert(static_cast<int>(Tab::Items)==SDGO_STORAGE_GAME_TEST_TAB_ITEMS &&
              static_cast<int>(Tab::Gifts)==SDGO_STORAGE_GAME_TEST_TAB_GIFTS,
              "storage observer tab ABI");
static_assert(static_cast<int>(Phase::Idle)==SDGO_STORAGE_GAME_TEST_PHASE_IDLE &&
              static_cast<int>(Phase::NeedList)==SDGO_STORAGE_GAME_TEST_PHASE_NEED_LIST &&
              static_cast<int>(Phase::List)==SDGO_STORAGE_GAME_TEST_PHASE_LIST &&
              static_cast<int>(Phase::NeedCheck)==SDGO_STORAGE_GAME_TEST_PHASE_NEED_CHECK &&
              static_cast<int>(Phase::Check)==SDGO_STORAGE_GAME_TEST_PHASE_CHECK &&
              static_cast<int>(Phase::NeedClaim)==SDGO_STORAGE_GAME_TEST_PHASE_NEED_CLAIM &&
              static_cast<int>(Phase::Claim)==SDGO_STORAGE_GAME_TEST_PHASE_CLAIM &&
              static_cast<int>(Phase::Complete)==SDGO_STORAGE_GAME_TEST_PHASE_COMPLETE &&
              static_cast<int>(Phase::Stopped)==SDGO_STORAGE_GAME_TEST_PHASE_STOPPED &&
              static_cast<int>(Phase::Unknown)==SDGO_STORAGE_GAME_TEST_PHASE_UNKNOWN,
              "storage observer phase ABI");
static_assert(static_cast<int>(Reason::None)==SDGO_STORAGE_GAME_TEST_REASON_NONE &&
              static_cast<int>(Reason::Cancelled)==SDGO_STORAGE_GAME_TEST_REASON_CANCELLED &&
              static_cast<int>(Reason::Rejected)==SDGO_STORAGE_GAME_TEST_REASON_REJECTED &&
              static_cast<int>(Reason::Selection)==SDGO_STORAGE_GAME_TEST_REASON_SELECTION &&
              static_cast<int>(Reason::Changed)==SDGO_STORAGE_GAME_TEST_REASON_CHANGED &&
              static_cast<int>(Reason::Timeout)==SDGO_STORAGE_GAME_TEST_REASON_TIMEOUT &&
              static_cast<int>(Reason::SendFailed)==SDGO_STORAGE_GAME_TEST_REASON_SEND_FAILED &&
              static_cast<int>(Reason::Limit)==SDGO_STORAGE_GAME_TEST_REASON_LIMIT &&
              static_cast<int>(Reason::Disconnected)==SDGO_STORAGE_GAME_TEST_REASON_DISCONNECTED &&
              static_cast<int>(Reason::PageLimit)==SDGO_STORAGE_GAME_TEST_REASON_PAGE_LIMIT,
              "storage observer reason ABI");
using NativeInit=void(__thiscall*)(void*);
using NativeUI=uint32_t(__thiscall*)(void*,void*,uint32_t,uintptr_t,void*);
using NativePacket=uint32_t(__thiscall*)(void*,uintptr_t,uintptr_t,uintptr_t,uint32_t,const uint8_t*);
using NativeSession=uint8_t*(__cdecl*)();
using NativeSend=int(__thiscall*)(void*,int,const uint8_t*,int,int);
using NativeMessage=uint32_t(__thiscall*)(void*,void*);
using NativeRelease=void(__thiscall*)(void*,void*);
using NativeBusy=uint8_t(__thiscall*)(void*);
const SdgoApi* g_api=nullptr;SdgoMod* g_mod=nullptr;
NativeInit g_init=nullptr,g_destroy=nullptr;NativeUI g_event=nullptr;NativePacket g_packet=nullptr;
NativeSession g_session=nullptr,g_app=nullptr;NativeSend g_send=nullptr;NativeBusy g_busy=nullptr;
NativeSend g_transport=nullptr;NativeMessage g_message=nullptr;NativeRelease g_release=nullptr;void** g_manager=nullptr;
ui::Page g_ui;Batch g_batch;void* g_service=nullptr;void* g_owner=nullptr;
sdgo::storage::extension::Registry g_extensions;
// Closing the window during a batch hides the native page instead of ending it:
// the stock service keeps receiving its answers and grants until the batch rests.
bool g_background=false;
void* g_leaving=nullptr;                    // hidden page whose batch moves to a reopened one
bool g_native=false;                        // inside the stock storage code
void* g_closing=nullptr;                    // close button clicked while the page was loading
HeldRequests g_held;
uint64_t g_restUntil=0;                     // latest release time of a finished hidden page
const uint8_t* g_answered=nullptr;          // packet the leaving page has just taken
UINT_PTR g_timer=0;DWORD g_thread=0;bool g_armed=false,g_pumping=false;
bool g_timerObserved=false;
Tab g_armTab=Tab::Items;uint64_t g_armSession=0,g_observedSession=0;
// The World runs requests on several threads and refuses a request of an account
// while another one of the same account is in progress: one request at a time.
constexpr uint32_t kSequential=1;
uint32_t g_timeout=10000,g_limit=5000;uint16_t g_error=0;
uint64_t g_settleMs=150,g_settleUntil=0;
uint32_t g_generation=0;
struct RetiredCheck {Tab tab;Key key;};
std::vector<RetiredCheck> g_retiredChecks;
struct TestObserverState {
    uint64_t runHash=0;
    uint32_t actionSequence=0;
    uint32_t replySequence=0;
    uint32_t preflightReplySequence=0;
    uint32_t lastAction=0;
};
TestObserverState g_testObserver;

template<class T>T Read(const void* p,size_t offset=0){T v;memcpy(&v,static_cast<const uint8_t*>(p)+offset,sizeof(v));return v;}
template<class T>void Put(void* p,size_t offset,T value){memcpy(static_cast<uint8_t*>(p)+offset,&value,sizeof(value));}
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
void RecordTestReply(){if(SyncTestObserver())++g_testObserver.replySequence;}
void RecordTestPreflightReply(){if(SyncTestObserver())++g_testObserver.preflightReplySequence;}
uint64_t SessionUnsafe() {
    auto* session=g_session();if(!session || Read<int>(session,0x14)<0)return 0;
    return (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(session))<<32)|Read<uint32_t>(session,0x14);
}
uint64_t Session(){__try{return SessionUnsafe();}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}}
bool AvailableUnsafe() {
    if(!g_ui.Owns(g_service) || !g_ui.Visible())return false;
    return sdgo::inventory::MenuAvailable(g_app());
}
bool Available(){__try{return AvailableUnsafe();}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
// Requests may go out: the page is shown, or the batch continues behind it.
bool OperableUnsafe() {
    if(!g_service || !g_ui.Owns(g_service) || !sdgo::inventory::MenuAvailable(g_app()))return false;
    return g_background || g_ui.Visible();
}
bool Operable(){__try{return OperableUnsafe();}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
Tab CurrentTab(){const auto tab=Read<int>(g_service,0x15C);if(tab<0 || tab>1)throw std::runtime_error("unknown storage tab");return static_cast<Tab>(tab);}
std::vector<Entry> Snapshot(void* service,Tab tab,uint32_t& total) {
    total=Read<uint32_t>(service,0x168);const auto stride=tab==Tab::Items?28u:402u;
    auto* first=Read<uint8_t*>(service,tab==Tab::Items?0x180:0x170);
    auto* end=Read<uint8_t*>(service,tab==Tab::Items?0x184:0x174);
    const auto a=reinterpret_cast<uintptr_t>(first),b=reinterpret_cast<uintptr_t>(end);
    if(b<a || b-a>stride*5 || (b-a)%stride || total>1000000)throw std::runtime_error("invalid storage page");
    std::vector<Entry> entries;
    for(auto* p=first;p!=end;p+=stride) {
        Entry entry;
        if(tab==Tab::Items)entry.key.id=Read<uint64_t>(p);
        else{entry.key.id=Read<uint32_t>(p);entry.key.stamp=Read<uint64_t>(p,0x166);entry.claimed=Read<uint16_t>(p,0x156)!=0;}
        if(!entry.key.id)throw std::runtime_error("invalid reward identity");entries.push_back(entry);
    }
    return entries;
}
bool SendUnsafe(const Request& request,const uint8_t* data,int size) {
    if(!OperableUnsafe() || SessionUnsafe()!=g_batch.session() || CurrentTab()!=request.tab)return false;
    if(request.operation==Operation::List)Put(g_service,0x160,static_cast<int>(request.page));
    auto* session=g_session();++*reinterpret_cast<uint32_t*>(session+0x58);*reinterpret_cast<uint32_t*>(session+0x5C)+=static_cast<uint32_t>(size);
    const bool nested=std::exchange(g_native,true);
    const bool sent=g_send(session,Read<int>(session,0x14),data,size,0)!=0;
    g_native=nested;return sent;
}
bool Send(const Request& request,const std::vector<uint8_t>& bytes){__try{return SendUnsafe(request,bytes.data(),static_cast<int>(bytes.size()));}__except(EXCEPTION_EXECUTE_HANDLER){g_native=false;return false;}}
// Short enough for the 124-pixel tab-row button that carries the whole state.
std::wstring Claimed(){return std::to_wstring(g_batch.completed());}
std::wstring Result() {
    const auto left=g_batch.skipped()+g_batch.manual();
    if(!g_batch.completed() && !left)return L"无可领取";
    if(!left)return L"已领取 "+Claimed()+L" 项";
    if(!g_batch.manual())return L"已领 "+Claimed()+L" · 拒 "+std::to_wstring(g_batch.skipped());
    if(!g_batch.skipped())return L"已领 "+Claimed()+L" · 待选 "+std::to_wstring(g_batch.manual());
    return L"已领 "+Claimed()+L" · 余 "+std::to_wstring(left);
}
void DisplayState() {
    if(g_batch.Busy()) {
        const auto phase=g_batch.phase();
        if((phase==Phase::NeedList || phase==Phase::List) && !g_batch.completed())g_ui.Display(L"读取中…");
        else g_ui.Display(L"领取中 "+Claimed()+L"/"+std::to_wstring(g_batch.collected()));
        return;
    }
    if(g_batch.Outstanding()) {
        g_ui.Display(g_batch.phase()==Phase::Unknown?L"结果待确认":
                     g_batch.reason()==Reason::Timeout || g_batch.reason()==Reason::Disconnected?L"回应未确认":L"停止中…",false);
        return;
    }
    if(g_armed){g_ui.Display(L"确认领取");return;}
    std::wstring caption=L"一键领取";
    if(g_batch.phase()==Phase::Complete)caption=Result();
    else if(g_batch.phase()==Phase::Stopped || g_batch.phase()==Phase::Unknown) {
        switch(g_batch.reason()) {
        case Reason::Limit:caption=L"已领 "+Claimed()+L" · 达上限";break;
        case Reason::PageLimit:caption=L"已领 "+Claimed()+L" · 页数过多";break;
        case Reason::Changed:caption=L"列表有变化";break;
        case Reason::Timeout:caption=L"回应超时";break;
        case Reason::Disconnected:caption=L"连接中断";break;
        case Reason::SendFailed:caption=L"发送失败";break;
        case Reason::Rejected:caption=L"读取被拒";break;
        default:caption=L"已停 · 领 "+Claimed()+L" 项";break;
        }
    }
    g_ui.Display(caption);
}
// The page flags the stock service base checks before update, drawing and input.
constexpr size_t kSkipUpdate=0x28,kSkipDraw=0x29,kSkipInput=0x2B;
// Leaving a main page deletes every service without this flag; the chat bar uses it.
constexpr size_t kKeepAcrossPages=0x2D;
bool HideUnsafe(void* self) {
    auto* dialog=Read<void*>(self,0x70);if(!dialog)return false;
    for(const auto flag:{kSkipUpdate,kSkipDraw,kSkipInput,kKeepAcrossPages})Put<uint8_t>(self,flag,1);
    Put<uint8_t>(dialog,0x162,0);return true;
}
bool Hide(void* self){__try{return HideUnsafe(self);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
// The service manager's own release: unregisters the service and deletes it.
// Never call this while the manager walks its services (packets, messages).
void Release(void* service){__try{if(*g_manager)g_release(*g_manager,service);}__except(EXCEPTION_EXECUTE_HANDLER){}}
void SendHeld(uint64_t now) {
    auto* session=g_session();
    for(const auto& request:g_held.Take(now))
        if(session && Read<int>(session,0x14)==request.socket)
            g_transport(request.connection,request.socket,request.bytes.data(),static_cast<int>(request.bytes.size()),request.flags);
}
void FlushHeld(uint64_t now){if(g_held.Due(!g_batch.Outstanding() || (!g_background && !g_leaving),now))SendHeld(now);}
// A reopened page takes over once the hidden one has no request in flight.
void MoveToOpenPage() {
    auto* old=std::exchange(g_leaving,nullptr);
    g_owner=nullptr;Release(old);
    if(!g_batch.Reread())return;
    g_owner=g_service;
    if(CurrentTab()!=g_batch.tab()) {
        // The same two radio states and notification a click on the tab makes.
        const auto wanted=static_cast<size_t>(g_batch.tab());
        for(size_t n=0;n<2;++n)if(auto* radio=Read<uint8_t*>(g_service,0xB4+4*n))Put<uint16_t>(radio,0x21C,n==wanted?1:0);
        auto* radio=Read<uint8_t*>(g_service,0xB4+4*wanted);
        g_event(g_service,g_service,0x301,reinterpret_cast<uintptr_t>(radio+0x118),radio);
    }
    g_api->Log(g_mod,SDGO_LOG_INFO,"storage claim batch continues on the reopened page: %u claimed",g_batch.completed());
}
void PumpUnsafe(bool timer=false) {
    if(GetCurrentThreadId()!=g_thread || g_pumping || !g_service)return;
    g_pumping=true;
    try {
        const auto session=Session();
        if(session && g_observedSession && session!=g_observedSession) {
            for(const auto& key:g_batch.InFlight(Operation::Check)) {
                if(g_retiredChecks.size()>=64)throw std::runtime_error("too many unresolved preflight sessions");
                g_retiredChecks.push_back({g_batch.tab(),key});
            }
            g_batch=Batch{};g_armed=false;g_owner=nullptr;
        }
        if(session)g_observedSession=session;
        const auto now=GetTickCount64();
        FlushHeld(now);
        if(!session) {
            if(g_batch.Busy())g_batch.Disconnect();g_armed=false;
        }else if(g_leaving) {
            g_batch.Tick(now,g_timeout);
            // Give the reopened page its own first list before the batch asks for one.
            if(timer && (!g_batch.Outstanding() || !g_batch.Busy()) && Read<uint8_t>(g_service,0x190) && !g_busy(g_service))MoveToOpenPage();
            DisplayState();
        }else if(!Operable()) {
            // Behind another page the batch only pauses outside the menus.
            if(g_background)g_batch.Tick(now,g_timeout);
            else if(g_batch.Busy())g_batch.Disconnect();
            g_armed=false;
        }else {
            if(g_batch.Busy() && CurrentTab()!=g_batch.tab()){g_batch.Disconnect();g_armed=false;}
            g_batch.Tick(now,g_timeout);
            for(uint32_t n=0;n<Batch::kMaxDepth;++n) {
                const auto request=g_batch.Next();if(!request)break;
                if(g_background && !g_held.Quiet(now))break;
                // The game's own follow-ups of the last grant are still running:
                // its list reload (page not loaded) or storage traffic in the last moments.
                // The original callback checks native request ownership on
                // every action. A quiet receive interval alone does not prove
                // its grant/list follow-ups have finished on a slow connection.
                if(!Read<uint8_t>(g_service,0x190) || now<g_settleUntil || g_busy(g_service))break;
                if(request->operation!=Operation::List) {
                    uint32_t total=0;const auto entries=Snapshot(g_service,request->tab,total);
                    const auto entry=std::find_if(entries.begin(),entries.end(),[&](const Entry& e){return e.key==request->key && !e.claimed;});
                    // Native failure dialogs consult this row index; keep it on a real row.
                    if(entry!=entries.end())Put(g_service,0x16C,static_cast<int>(entry-entries.begin()));
                }
                const auto bytes=Packet(*request);const bool sent=Send(*request,bytes);
                g_batch.Sent(*request,now,sent);
                if(!sent)break;
                // Mirror the stock list sender: the page is reloading until its reply.
                if(request->operation==Operation::List)Put<uint8_t>(g_service,0x190,0);
            }
            DisplayState();
            if(timer && g_closing && Read<uint8_t>(g_service,0x190) && !g_busy(g_service))
                g_event(g_service,g_service,0x101,1,std::exchange(g_closing,nullptr));
        }
        if(timer && g_background && !g_batch.Busy()) {
            // Let the game's follow-ups of the last grant reach their page first.
            if(!g_restUntil)g_restUntil=now+g_timeout;
            if(now>=g_restUntil || (now>=g_settleUntil && !g_busy(g_service))) {
                g_api->Log(g_mod,SDGO_LOG_INFO,"storage claim batch finished behind another page: %u claimed, %u refused, %u to choose, reason %d",
                    g_batch.completed(),g_batch.skipped(),g_batch.manual(),static_cast<int>(g_batch.reason()));
                Release(g_service);
            }
        }
    }catch(const std::exception&){g_batch.Disconnect();g_armed=false;g_api->Log(g_mod,SDGO_LOG_WARN,"storage state changed; no automatic claim retry");}
    g_pumping=false;
}
void DisableUI() {
    __try{g_ui.Unpublish();}__except(EXCEPTION_EXECUTE_HANDLER){}
    g_ui.Detach();
}
void CALLBACK Timer(HWND,UINT,UINT_PTR,DWORD) {
    __try{
        if(!g_timerObserved){g_timerObserved=true;g_api->Log(g_mod,SDGO_LOG_INFO,"native storage UI timer active on attached thread");}
        PumpUnsafe(true);
    }__except(EXCEPTION_EXECUTE_HANDLER){g_pumping=false;g_batch.Disconnect();DisableUI();}
}
bool AttachUnsafe(void* self){return g_ui.Attach(self);}
bool Attach(void* self){__try{return AttachUnsafe(self);}__except(EXCEPTION_EXECUTE_HANDLER){g_ui.Detach();return false;}}
void __fastcall Init(void* self,void*) {
    if(g_timer){KillTimer(nullptr,g_timer);g_timer=0;}g_timerObserved=false;
    if(g_service)g_extensions.PageDetach(g_service);
    if(g_background && g_batch.Busy() && g_service!=self && !g_leaving)g_leaving=g_service;
    else {
        if(g_batch.Busy())g_batch.Stop(Reason::Changed);
        // An answer the closed page never received must not lock the new one.
        if(g_batch.Outstanding() || g_batch.phase()==Phase::Unknown)g_batch.Reset();
    }
    g_background=false;g_armed=false;g_closing=nullptr;g_restUntil=0;g_ui.Detach();
    g_init(self);g_service=self;g_thread=GetCurrentThreadId();
    ++g_generation;
    g_extensions.PageAttach(self,Read<void*>(self,0x70));
    try {
        if(Attach(self))g_timer=SetTimer(nullptr,0,75,&Timer);
        if(!g_timer){g_ui.Unpublish();g_ui.Detach();g_api->Log(g_mod,SDGO_LOG_ERROR,"storage UI unavailable; native controls preserved");}
        else g_api->Log(g_mod,SDGO_LOG_INFO,"native storage UI attached; app state %u",sdgo::inventory::AppState(g_app()));
    }catch(const std::exception&){g_ui.Detach();g_api->Log(g_mod,SDGO_LOG_ERROR,"storage UI initialization failed; native controls preserved");}
}
// The stock window is deleted when it closes. Nothing may keep its pointers.
void __fastcall Destroy(void* self,void*) {
    if(self==g_leaving) {
        g_leaving=nullptr;
        if(g_batch.Busy())g_batch.Disconnect();
    }
    if(self==g_service) {
        if(g_timer){KillTimer(nullptr,g_timer);g_timer=0;}
        g_extensions.PageDetach(self);g_ui.Detach();
        if(g_batch.Busy() && !g_leaving)g_batch.Disconnect();
        g_service=nullptr;g_background=g_armed=false;g_closing=nullptr;g_restUntil=0;
        FlushHeld(GetTickCount64());
    }
    if(self==g_owner)g_owner=nullptr;
    g_destroy(self);
}
// Message 2 asks a closed service whether it may be deleted; zero agrees.
uint32_t __fastcall Message(void* self,void*,void* message) {
    if(message && self==g_service && !g_leaving && g_batch.Busy() && Read<uint16_t>(message,4)==2) {
        if(g_background)return 1;
        if(Session()==g_batch.session() && Hide(self)) {
            g_background=true;g_armed=false;g_closing=nullptr;g_restUntil=0;
            g_extensions.PageDetach(self);
            g_api->Log(g_mod,SDGO_LOG_INFO,"storage window closed; the claim batch continues: %u claimed",g_batch.completed());
            return 1;
        }
    }
    const bool nested=std::exchange(g_native,true);
    const auto result=g_message(self,message);
    g_native=nested;return result;
}
// The transport behind the game's one send function.
int __fastcall SendPacket(void* connection,void*,int socket,const uint8_t* data,int size,int flags) {
    // Only the World connection the claims use: battle and other links pass through.
    if((g_background || g_leaving) && !g_native && GetCurrentThreadId()==g_thread) {
        auto* session=g_session();
        if(session && Read<int>(session,0x14)==socket) {
            const auto now=GetTickCount64();
            if((g_batch.Outstanding() || !g_held.Empty()) && g_held.Hold(connection,socket,data,size,flags,now))return 1;
            SendHeld(now);              // keeps the order when nothing more can be kept
        }
    }
    return g_transport(connection,socket,data,size,flags);
}
uint32_t HandleUI(void* handler,void* self,uint32_t event,uintptr_t second,void* control) {
    uint32_t extensionResult=0;
    if(g_extensions.UiEvent(handler,self,event,second,control,&extensionResult))return extensionResult;
    if(self!=g_service && event==0x101 && g_ui.Click(control))g_api->Log(g_mod,SDGO_LOG_WARN,"storage button receiver does not match attached page");
    if(self==g_service && event==0x101 && g_ui.Click(control) && !Available()) {
        g_ui.Display(L"回大厅领取");
        g_api->Log(g_mod,SDGO_LOG_WARN,"storage claim click ignored: native menu state unavailable");
        return 0;
    }
    if(self==g_service && Available()) {
        if(event==0x101 && g_ui.Click(control)) {
            g_api->Log(g_mod,SDGO_LOG_INFO,"storage claim button received; app state %u, armed %d",sdgo::inventory::AppState(g_app()),g_armed?1:0);
            if(CurrentTab()==Tab::Gifts && g_extensions.BlockClaimAll(self)) {
                g_armed=false;
                g_ui.Display(L"先处理赠礼");
                return 0;
            }
            if(g_batch.Busy()){g_batch.Stop(Reason::Cancelled);DisplayState();return 0;}
            if(g_batch.Outstanding()){DisplayState();return 0;}
            const auto session=Session();const auto tab=CurrentTab();
            if(!session || !Read<uint8_t>(self,0x190) || g_busy(self)) {g_ui.Display(L"请稍候");return 0;}
            if(!g_armed || g_armTab!=tab || g_armSession!=session) {
                g_armed=true;g_armTab=tab;g_armSession=session;DisplayState();return 0;
            }
            g_armed=false;g_error=0;g_owner=self;
            if(g_batch.Start(tab,session,Read<uint32_t>(self,0x168),g_limit,GetTickCount64(),kSequential))
                g_api->Log(g_mod,SDGO_LOG_INFO,"storage claim batch started: tab %d",static_cast<int>(tab));
            PumpUnsafe();DisplayState();return 0;
        }
        // The close buttons still work and leave the batch running. During an active batch (Busy), tab switches,
        // pagination and manual claims are blocked to avoid racing. Once a batch is in
        // Phase::Unknown (stale/unconfirmed claim), native navigation and manual UI remain
        // usable so players can switch tabs, re-query pages or close without restarting.
        const bool close=event==0x101 && (control==Read<void*>(self,0x9C) || control==Read<void*>(self,0xA0));
        if(g_batch.Busy() || (g_batch.Outstanding() && g_batch.phase()!=Phase::Unknown)) {
            if(!close)return 0;
            // The stock window ignores clicks while it loads: close as soon as it can.
            if(!Read<uint8_t>(self,0x190) || g_busy(self)){g_closing=control;return 0;}
        }
        // Native hover/leave events also arrive here between the two clicks.
        // They must not disarm the confirmation the player just requested.
        if(event==0x101 || event==0x301)g_armed=false;
    }
    return g_event(handler,self,event,second,control);
}
uint32_t __fastcall UIEvent(void* handler,void*,void* self,uint32_t event,uintptr_t second,void* control) {
    try{return HandleUI(handler,self,event,second,control);}catch(const std::exception&){g_native=false;g_batch.Disconnect();return 0;}
}
bool OwnsReply(void* self){return self==g_owner && g_batch.Outstanding() && Session()==g_batch.session();}
Key ReplyKey(Tab tab,const uint8_t* data,Key expected,bool giftClaim=false) {
    Key key;
    if(tab==Tab::Items)key.id=Read<uint64_t>(data,6);
    else {
        key.id=Read<uint32_t>(data,6);
        if(giftClaim) {
            // A native success can identify the actual gift-box entry instead
            // of its message. Match all 64 bits of the sole pending request.
            if(expected.stamp && Read<uint64_t>(data,6)==expected.stamp)return expected;
            const uint32_t high=Read<uint32_t>(data,10);
            const uint32_t sign=(static_cast<int32_t>(static_cast<uint32_t>(expected.id))<0)?UINT32_MAX:0;
            if(high!=sign)key.id=UINT64_MAX;
            key.stamp=expected.stamp;
        }else key.stamp=Read<uint64_t>(data,10);
    }
    return key;
}
// The World refused the request only because another one of this account was
// still in progress. Nothing changed, so ask again after a quiet moment.
bool Overlapped(const uint8_t* data) {
    constexpr uint16_t kAnotherRequestInProgress=2110;
    if(Read<uint16_t>(data,6)!=kAnotherRequestInProgress || !g_batch.RetryBusy())return false;
    g_settleUntil=GetTickCount64()+2*g_settleMs;return true;
}
uint32_t PacketUnsafe(void* self,uintptr_t a,uintptr_t b,uintptr_t c,uint32_t command,const uint8_t* data) {
    const auto op=static_cast<uint16_t>(command);
    // On this verified host Agent's 0x07BE route always calls SendToClient
    // with the fixed 0x07EA-byte carrier before this service callback.
    // Other native storage commands expose no trustworthy length here.
    const uint32_t fixedSize=op==0x07BE?0x07EAu:0u;
    // Every registered page receives every packet. While a batch moves to a
    // reopened page, its last answer belongs to the hidden one alone and the
    // game's follow-ups to the open one, so no grant is applied twice.
    if(g_leaving && (self==g_leaving || self==g_service)) {
        const bool claim=op==0x7E8 || op==0xA23 || op==0x8DA || op==0x53E;
        const bool check=op==0x4E7 || op==0x722 || op==0x5D9 || op==0x814;
        const bool list=op==0x7BD || op==0x7BE || op==0x8AF || op==0x8B0;
        const bool answer=(claim && g_batch.Waiting(Operation::Claim)) || (check && g_batch.Waiting(Operation::Check)) ||
            (list && g_batch.Waiting(Operation::List));
        if(self==g_service) {
            if(!list && (answer || data==g_answered)){g_answered=nullptr;return 0;}
        }else {
            if(!answer)return 0;
            g_answered=list?nullptr:data;
        }
    }
    if(self!=g_leaving && g_extensions.PacketPrefilter(op,data,fixedSize))return 0;
    // After a grant the game sends its own follow-ups (0x777 -> 0x0593/0x04E6 and a
    // list reload). The World refuses a request of an account while another one is
    // in progress, so the next batch request waits until that traffic is quiet.
    if(self==g_owner && (g_batch.Busy() || g_batch.Outstanding())) {
        const bool ownPreflight=op==0x4E7 || op==0x722 || op==0x5D9 || op==0x814;
        const bool ownList=g_batch.Waiting(Operation::List) && (op==0x7BD || op==0x7BE || op==0x8AF || op==0x8B0);
        if(!ownPreflight && !ownList)g_settleUntil=GetTickCount64()+g_settleMs;
    }
    if(op==0x4E7 || op==0x722) {
        const auto tab=op==0x4E7?Tab::Items:Tab::Gifts;
        const auto key=ReplyKey(tab,data,{});
        const auto retired=std::find_if(g_retiredChecks.begin(),g_retiredChecks.end(),[&](const RetiredCheck& p){return p.tab==tab && p.key==key;});
        if(retired!=g_retiredChecks.end()){g_retiredChecks.erase(retired);RecordTestPreflightReply();return 0;}
        if(g_batch.Waiting(Operation::Check) && g_batch.tab()==tab && key==g_batch.pending() &&
           (self!=g_owner || Session()!=g_batch.session())) {
            g_batch.Disconnect();g_batch.CheckReply(key,true);RecordTestPreflightReply();return 0;
        }
    }
    if(op==0x5D9 || op==0x814) {
        const auto tab=op==0x5D9?Tab::Items:Tab::Gifts;
        const auto retired=std::find_if(g_retiredChecks.begin(),g_retiredChecks.end(),[&](const RetiredCheck& p){return p.tab==tab;});
        if(retired!=g_retiredChecks.end()) {
            g_retiredChecks.erase(retired);
            // Error replies carry no stable ID. Stop an overlapping new
            // preflight rather than guess which session the error belonged to.
            if(g_batch.Waiting(Operation::Check) && g_batch.tab()==tab)g_batch.Stop(Reason::Changed);
            RecordTestPreflightReply();
            return 0;
        }
    }
    if(OwnsReply(self)) {
        const auto tab=g_batch.tab();
        if(g_batch.Waiting(Operation::Check)) {
            const bool success=op==(tab==Tab::Items?0x4E7:0x722);
            const bool error=op==(tab==Tab::Items?0x5D9:0x814);
            if(success) {
                const auto key=ReplyKey(tab,data,g_batch.pending());
                const bool choice=tab==Tab::Gifts && (Read<uint32_t>(data,0x32)!=0);
                g_batch.CheckReply(key,true,choice);
                RecordTestPreflightReply();
                // Our preflight is deliberately not entered into native request
                // tracking. Consume it here so cancellation/selection can never
                // fall through to the game's automatic claim sender.
                return 0;
            }
            if(error && Overlapped(data)){RecordTestPreflightReply();return 0;}
            if(error){g_error=Read<uint16_t>(data,6);g_batch.CheckReply({},false,false,g_error);RecordTestPreflightReply();return 0;}
        }
        // A refused claim changed nothing. Count it instead of opening one
        // native failure dialog per refused reward.
        if(g_batch.Waiting(Operation::Claim) && op==(tab==Tab::Items?0x8DA:0x53E)) {
            if(Overlapped(data)){RecordTestReply();return 0;}
            g_error=Read<uint16_t>(data,6);g_batch.ClaimReply({},false,g_error);RecordTestReply();return 0;
        }
    }
    const bool owned=OwnsReply(self);const auto tab=g_batch.tab();
    const bool list=owned && g_batch.Waiting(Operation::List) && op==(tab==Tab::Items?0x7BD:0x7BE);
    const bool claim=owned && g_batch.Waiting(Operation::Claim) && op==(tab==Tab::Items?0x7E8:0xA23);
    const bool nested=std::exchange(g_native,true);
    const auto result=g_packet(self,a,b,c,command,data); // native grants, inventory/UI refresh and ownership checks
    g_native=nested;
    if(self!=g_leaving)g_extensions.PacketPostfilter(self,op,data,fixedSize);
    if(list) {
        if(CurrentTab()!=tab || Read<uint32_t>(self,0x160)!=g_batch.page()){g_batch.Reject(Reason::Changed);RecordTestReply();return result;}
        uint32_t total=0;const auto entries=Snapshot(self,tab,total);
        if(g_batch.ListReply(tab,total,entries))RecordTestReply();
    }else if(claim) {
        if(g_batch.ClaimReply(ReplyKey(tab,data,g_batch.pending(),tab==Tab::Gifts),true))RecordTestReply();
    }
    else if(self==g_service && g_batch.phase()==Phase::Unknown && (op==0x7BD || op==0x7BE)) {
        const auto freshTab=CurrentTab();
        if(freshTab==g_batch.tab()) {
            uint32_t total=0;const auto entries=Snapshot(self,freshTab,total);
            if(g_batch.ReconcileList(freshTab,Read<uint32_t>(self,0x160),entries)) {
                RecordTestReply();
                DisplayState();
            }
        }
    }
    else if(owned) {
        const bool error=g_batch.Waiting(Operation::List) && op==(tab==Tab::Items?0x8AF:0x8B0);
        if(error){g_error=Read<uint16_t>(data,6);g_batch.Reject();RecordTestReply();}
    }
    return result;
}
uint32_t PacketGuard(void* self,uintptr_t a,uintptr_t b,uintptr_t c,uint32_t command,const uint8_t* data) {
    const bool owned=OwnsReply(self);
    uint32_t result=0;
    try{result=PacketUnsafe(self,a,b,c,command,data);}catch(const std::exception&){g_native=false;g_batch.Disconnect();return 0;}
    // Send the next request now instead of waiting for the next timer tick.
    if(owned && GetCurrentThreadId()==g_thread)PumpUnsafe();
    return result;
}
uint32_t __fastcall Receive(void* self,void*,uintptr_t a,uintptr_t b,uintptr_t c,uint32_t command,const uint8_t* data) {
    __try{return PacketGuard(self,a,b,c,command,data);}__except(EXCEPTION_EXECUTE_HANDLER){g_native=false;g_batch.Disconnect();return 0;}
}
uint32_t PendingOperation() {
    if(g_batch.Waiting(Operation::List))return 1;
    if(g_batch.Waiting(Operation::Check))return 2;
    if(g_batch.Waiting(Operation::Claim))return 3;
    return 0;
}
void ObserverBasicUnsafe(SdgoStorageGameTestSnapshotV1* output) {
    output->session=SessionUnsafe();
    if(!g_service || !g_ui.Owns(g_service))return;
    output->loaded=Read<uint8_t>(g_service,0x190)?1u:0u;
    output->visible=AvailableUnsafe()?1u:0u;
    output->current_tab=static_cast<uint32_t>(CurrentTab());
    output->page=Read<uint32_t>(g_service,0x160);
    output->total=Read<uint32_t>(g_service,0x168);
}
bool ObserverBasic(SdgoStorageGameTestSnapshotV1* output) {
    __try{ObserverBasicUnsafe(output);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool ObserverActionReady(void*& button) {
    if(!g_thread || GetCurrentThreadId()!=g_thread || !g_service || !g_ui.Owns(g_service) || !Available())return false;
    button=g_ui.Button();
    if(!button || !g_ui.Click(button))return false;
    if(g_batch.Busy())return true;
    if(g_batch.Outstanding())return false;
    return Session()!=0 && Read<uint8_t>(g_service,0x190)!=0 && !g_busy(g_service);
}
template<class T>bool Bind(T& fn,const char* name){fn=reinterpret_cast<T>(g_api->Symbol(g_mod,name));return fn!=nullptr;}
}

static int StorageGameTestGetSnapshot(
    SdgoStorageGameTestSnapshotV1* output) {
    if(!output || output->size<sizeof(SdgoStorageGameTestSnapshotV1) ||
       output->version!=SDGO_GAME_TEST_PAGE_OBSERVER_VERSION)return 0;
    SdgoStorageGameTestSnapshotV1 result{};
    result.size=sizeof(result);result.version=SDGO_GAME_TEST_PAGE_OBSERVER_VERSION;
    result.run_hash=SyncTestObserver();result.process_id=GetCurrentProcessId();result.ui_thread_id=g_thread;
    result.generation=g_generation;result.action_sequence=g_testObserver.actionSequence;
    result.reply_sequence=g_testObserver.replySequence;
    result.preflight_reply_sequence=g_testObserver.preflightReplySequence;
    result.last_action=g_testObserver.lastAction;
    result.batch_phase=static_cast<uint32_t>(g_batch.phase());
    result.batch_reason=static_cast<uint32_t>(g_batch.reason());
    result.completed=g_batch.completed();result.busy=g_batch.Busy()?1u:0u;
    result.armed=g_armed?1u:0u;result.outstanding=g_batch.Outstanding()?1u:0u;
    result.timer_observed=g_timerObserved?1u:0u;result.pending_operation=PendingOperation();
    const auto pending=g_batch.pending();result.pending_id=pending.id;result.pending_stamp=pending.stamp;
    result.collected=g_batch.collected();result.skipped=g_batch.skipped();result.manual=g_batch.manual();result.rounds=g_batch.rounds();
    ObserverBasic(&result);
    if(result.visible && result.loaded && g_thread && GetCurrentThreadId()==g_thread) {
        try {
            uint32_t total=0;
            const auto entries=Snapshot(g_service,static_cast<Tab>(result.current_tab),total);
            result.total=total;result.page_entry_count=static_cast<uint32_t>(entries.size());
        }catch(const std::exception&){}
    }
    memcpy(output,&result,sizeof(result));
    return 1;
}

static int StorageGameTestAction(
    uint64_t runHash,uint32_t action) {
    if(!runHash || runHash!=SyncTestObserver())return 0;
    if(action==SDGO_STORAGE_GAME_TEST_ACTION_CLOSE) {
        if(!g_thread || GetCurrentThreadId()!=g_thread || !g_service || !g_ui.Owns(g_service) ||
           !Available() || g_batch.Busy() || (g_batch.Outstanding() && g_batch.phase()!=Phase::Unknown) || g_busy(g_service))return 0;
        uint8_t* close=nullptr;
        for(const auto offset:{0x9Cu,0xA0u}) {
            auto* candidate=Read<uint8_t*>(g_service,offset);
            if(candidate && candidate[0x162] && candidate[0x163] && candidate[0x167] && Read<void*>(candidate,0x15C)==Read<void*>(g_service,0x70)){close=candidate;break;}
        }
        if(!close)return 0;
        // The shipped callback recognizes this exact cached Close button and
        // enqueues its own close. Never hide or destroy native UI in a probe.
        UIEvent(nullptr,nullptr,g_service,0x101,0,close);
        ++g_testObserver.actionSequence;g_testObserver.lastAction=action;return 1;
    }
    if(action!=SDGO_STORAGE_GAME_TEST_ACTION_CLAIM_ALL)return 0;
    void* button=nullptr;
    if(!ObserverActionReady(button))return 0;
    UIEvent(nullptr,nullptr,g_service,0x101,0,button);
    ++g_testObserver.actionSequence;g_testObserver.lastAction=action;
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl SdgoStorageGameTestGetSnapshotV1(
    SdgoStorageGameTestSnapshotV1* output) {
    __try{return StorageGameTestGetSnapshot(output);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
extern "C" __declspec(dllexport) int __cdecl SdgoStorageGameTestActionV1(
    uint64_t runHash,uint32_t action) {
    __try{return StorageGameTestAction(runHash,action);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}

static int __cdecl RegisterStorageExtension(
    const SdgoStorageExtensionSinkV1* sink) {
    return g_extensions.Register(sink);
}

static int __cdecl UnregisterStorageExtension(void* user) {
    return g_extensions.Unregister(user);
}

extern "C" __declspec(dllexport)
const SdgoStorageExtensionApiV1* __cdecl SdgoStorageGetExtensionApiV1() {
    static const SdgoStorageExtensionApiV1 api{
        sizeof(SdgoStorageExtensionApiV1),
        SDGO_STORAGE_EXTENSION_API_VERSION,
        &RegisterStorageExtension,
        &UnregisterStorageExtension};
    return &api;
}

SDGO_MOD_ENTRY {
    g_api=api;g_mod=mod;
    const int timeout=api->SettingInt(mod,"ReplyTimeoutMs",10000),limit=api->SettingInt(mod,"MaxClaims",5000);
    if(timeout<1000 || timeout>60000 || limit<1 || limit>100000)return 0;
    g_timeout=static_cast<uint32_t>(timeout);g_limit=static_cast<uint32_t>(limit);
    if(!Bind(g_session,"storage.session") || !Bind(g_app,"game.app") || !Bind(g_send,"net.send_packet") || !Bind(g_release,"storage.release_service") || !Bind(g_manager,"storage.service_manager") || !Bind(g_busy,"storage.native_busy") || !g_ui.Bind(api,mod))return 0;
    if(!api->HookCode(mod,"storage.init",reinterpret_cast<void*>(&Init),reinterpret_cast<void**>(&g_init)) ||
       !api->HookCode(mod,"storage.ui_event",reinterpret_cast<void*>(&UIEvent),reinterpret_cast<void**>(&g_event)) ||
       !api->HookCode(mod,"storage.destroy",reinterpret_cast<void*>(&Destroy),reinterpret_cast<void**>(&g_destroy)) ||
       !api->HookCode(mod,"storage.message",reinterpret_cast<void*>(&Message),reinterpret_cast<void**>(&g_message)) ||
       !api->HookSlot(mod,"storage.transport_send",reinterpret_cast<void*>(&SendPacket),reinterpret_cast<void**>(&g_transport)) ||
       !api->HookCode(mod,"storage.packet",reinterpret_cast<void*>(&Receive),reinterpret_cast<void**>(&g_packet)))return 0;
    api->Log(mod,SDGO_LOG_INFO,"ready: native storage claim-all UI; one confirmation claims the tab page by page with the original preflight/claim requests back to back; no SQL or shared message-loop hook");
    return 1;
}
