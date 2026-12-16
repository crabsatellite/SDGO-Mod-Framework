#include "ai_test_support.h"
#include "../mods/match_ai/match_ai.cpp"
#include <algorithm>
#include <array>
#include <limits>
#include "MinHook.h"

namespace fixture {
using ai_test::Put;
using ai_test::Get;
std::array<uint8_t, 0x100> room{}, service{};
std::array<uint8_t, 0x500> mode{}, app{};
std::array<uint8_t, 0x400> camera{};
std::array<uint8_t, 0x1D40> hud{};
std::array<uint8_t, 0x3F0> rosterPanel{};
std::array<std::array<std::array<uint8_t,0x40>,12>,3> startPoints{};
int startPointCount[3]={0,12,12};
std::vector<float> createdPositions;
std::array<uint8_t, 12 * kRecordSize> humans{}, ais{};
std::array<std::array<uint8_t, 0x3400>, 12> units{};
std::array<uint8_t, 0x3400> localPlayer{};
int nativeReadyState = -1, nativeReadyCalls = 0;
bool nativeReadyEnablesControl = true;
std::array<std::array<uint8_t, 0x3400>, 2> searchHumans{};
bool searchHumanLookup = false, throwLockSearch = false;
uint32_t selectedSearchTarget = 0;
char seenSearchP2 = -1, seenSearchP3 = -1;
void* fixtureTeamTrampoline = nullptr;
uint32_t gateFrameFlags = 0, gateFrameEbx = 0, gateFrameEsi = 0, gateFrameEdi = 0, gateFrameEcx = 0;
uint32_t gateFrameFallback = 0;
uint32_t scoreboardFrameFlags = 0, scoreboardFrameEax = 0, scoreboardFrameEbx = 0;
uint32_t scoreboardFrameEcx = 0, scoreboardFrameEdx = 0, scoreboardFrameEsi = 0, scoreboardFrameEdi = 0;
uint32_t scoreboardFrameEbp = 0, scoreboardExpectedEbp = 0;
uint8_t* scoreboardFrameUnit = nullptr;
uint32_t lifeCostFrameFlags = 0, lifeCostFrameEax = 0, lifeCostFrameEcx = 0, lifeCostFrameEdx = 0;
uint32_t lifeCostFrameEdi = 0, lifeCostNativePower = 0, lifeCostNativeDivisor = 0;
uint32_t teleportFrameFlags = 0, teleportFrameEax = 0, teleportFrameEbx = 0;
uint32_t teleportFrameEcx = 0, teleportFrameEdx = 0, teleportFrameEsi = 0, teleportFrameEdi = 0;
uint32_t teleportFrameEbp = 0, teleportExpectedEbp = 0;
uint8_t* teleportFrameUnit = nullptr;
const uint8_t* teleportFramePacket = nullptr;
alignas(16) uint8_t teleportBeforeFx[512]{}, teleportAfterFx[512]{};
alignas(16) uint32_t teleportXmm[4]{
    0x12345678, 0xA0B0C0D0, 0x0BADF00D, 0xFFEEDDCC};
std::array<std::array<uint8_t, 0xA0>, 12> nodes{};
std::array<std::array<uint8_t, 0x200>, 12> npcs{};
std::array<std::array<uint8_t, 0x70>, 12> slots{};
std::array<std::array<uint8_t, 4 * kUnitDeckEntry>, 12> decks{};
std::array<void*, 32> vtable{}, hudVtable{}, rosterVtable{};
std::array<uint8_t, 0xCD4> packet{};
std::array<uint8_t, 0x100> manager{};
void* um = &manager;
bool network = true, observer = false, failAppend = false, throwCamera = false, throwUdp = false;
uint32_t createdCurrentHp = 0, createdMaxHp = 0;
LONG transitionAccessViolations=0;
LONG CALLBACK CountTransitionAccessViolation(EXCEPTION_POINTERS* exception) {
    if(exception&&exception->ExceptionRecord&&exception->ExceptionRecord->ExceptionCode==EXCEPTION_ACCESS_VIOLATION)
        InterlockedIncrement(&transitionAccessViolations);
    return EXCEPTION_CONTINUE_SEARCH;
}
int created = 0, playerCount = 0, enabled = 0, calculated = 0, hudGauge = 0, hudCalls = 0;
int switchCalls = 0, switchedForm = -1, udpCalls = 0, natCalls = 0, originalPlayback = 0;
int slotColourIndex = -1, slotColourValue = -1, originalLookups = 0, nativeSlotCalls = 0;
float seenYaw = 0, seenPitch = 0;
std::vector<std::pair<int, int>> starts;
std::vector<void*> allocations;
int allocationBudget = 12;
void* inboundAllocation = nullptr;
LONG sequenceInsideInbound = -1;
int __fastcall Inbound(void*, void*, int, int, int, int, void*) {
    sequenceInsideInbound = InterlockedCompareExchange(&g_createReplySequence, 0, 0);
    if (inboundAllocation) {
        CHECK(VirtualFree(inboundAllocation, 0, MEM_RELEASE) != 0);
        inboundAllocation = nullptr;
    }
    return 73;
}

void* recordedSlotTarget = nullptr;
void* recordedSlotField = nullptr;
int recordedSlotCost = -1;
uint32_t deadBranchAfterEbx = 0, deadBranchAfterEsi = 0, deadBranchAfterEdi = 0;

void __fastcall RecordSlotCost(void* slotTarget, void*, void* slotField, int cost) {
    recordedSlotTarget = slotTarget;
    recordedSlotField = slotField;
    recordedSlotCost = cost;
}

__declspec(naked) void InvokeDeathMatchBranch(
    void* entry, void* slotTarget, void* unit, void* playerSlot, int defaultCost) {
    __asm {
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        mov eax, [ebp+0Ch]
        mov esi, [ebp+10h]
        mov edi, [ebp+14h]
        mov ecx, [ebp+18h]
        mov ebx, 13572468h
        call dword ptr [ebp+8]
        mov deadBranchAfterEbx, ebx
        mov deadBranchAfterEsi, esi
        mov deadBranchAfterEdi, edi
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}

__declspec(naked) void InvokeTagMatchBranch(
    void* entry, void* slotTarget, void* vtblFn, void* unit, void* playerSlot, int defaultCost) {
    __asm {
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        mov ecx, [ebp+0Ch]
        mov edx, [ebp+10h]
        mov esi, [ebp+14h]
        mov edi, [ebp+18h]
        mov eax, [ebp+1Ch]
        mov ebx, 24681357h
        call dword ptr [ebp+8]
        mov deadBranchAfterEbx, ebx
        mov deadBranchAfterEsi, esi
        mov deadBranchAfterEdi, edi
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}

uint8_t* __cdecl App() { return app.data(); }
bool __cdecl Network() { return network; }
bool __fastcall Observer(void*, void*) { return observer; }
bool __fastcall FallZoneType(void*, void*, int kind) { return kind == 0x22; }
bool __fastcall FallZoneSceneType(void*, void*, int kind) { return kind == 7; }
uint8_t __fastcall FallMovementState(uint8_t*, void*) { return 8; }
bool __fastcall RecordQueuedFallState(uint8_t* fsm, void*, uint8_t* state) {
    Put(fsm, 8, state);
    return true;
}
uint8_t* __fastcall Start(void*, void*, int colour, int index) {
    starts.emplace_back(colour,index);
    return colour>=1 && colour<=2 && index>=0 && index<startPointCount[colour] ? startPoints[colour][index].data():nullptr;
}
uint8_t* __fastcall Create(uint8_t*, void*, uint32_t npc, float x, float, float, int, float, float, float) {
    if (created >= 12) return nullptr;
    auto unit = units[created].data();
    Put(unit, kUnitNpcData, npcs[created].data());
    Put(unit, kUnitNode, nodes[created].data());
    Put(unit, kUnitDeckBegin, decks[created].data());
    Put(unit, kUnitDeckEnd, decks[created].data() + kUnitDeckEntry);
    Put(unit, kUnitObjectId, 1001u + created);
    Put(unit, kUnitNpcDataId, npc);
    Put(unit, kUnitCurrentHp, createdCurrentHp);
    Put(unit, kUnitMaxHp, createdMaxHp);
    unit[0x326C] = 1; // real CNPC construction can return with AI enabled
    Put<uint32_t>(unit, kUnitPendingControl, 123);
    createdPositions.push_back(x);
    ++created;
    return unit;
}
void __fastcall AddObject(void*, void*, uint8_t*, uint32_t, int) {}
void __fastcall SetInfo(void*, void*, int slot, int, uint32_t object, uint32_t, uint8_t* record) {
    CHECK(slot >= 0 && slot < 12);
    if (slot < 0 || slot >= 12) return;
    Put(slots[slot].data(), kSlotObjectId, object);
    Put(slots[slot].data(), kSlotRecord, record);
}
uint8_t* __fastcall Slot(void*, void*, int slot) {
    ++nativeSlotCalls;
    CHECK(slot >= 0 && slot < 12);
    return slot >= 0 && slot < 12 ? slots[slot].data() : nullptr;
}
void __fastcall Assign(void* target, void*, const wchar_t* text, size_t length) {
    auto* value = static_cast<uint8_t*>(target);
    std::memset(value, 0, 0x18);
    CHECK(length <= kObserverOldStringInlineCapacity);
    if (length <= kObserverOldStringInlineCapacity)
        std::memcpy(value, text, length * sizeof(wchar_t));
    Put<uint32_t>(value, kObserverOldStringSize,
                  static_cast<uint32_t>(length));
    Put<uint32_t>(value, kObserverOldStringCapacity,
                  static_cast<uint32_t>(kObserverOldStringInlineCapacity));
}
void __fastcall AddAi(void*, void*, uint8_t*) {}
void __fastcall Calculate(void*, void*) { ++calculated; }
void __fastcall Count(void*, void*, int count) { playerCount = count; }
void __fastcall Enable(uint8_t* unit, void*) { ++enabled; unit[0x326C] = 1; }
void __fastcall Disable(uint8_t* unit, void*) { unit[0x326C] = 0; }
void __fastcall StopNativeInput(uint8_t*, void*) {}
void __fastcall NativeReady(uint8_t* svc, void*) {
    ++nativeReadyCalls;
    if (nativeReadyState >= 0) Put<uint32_t>(svc, kServiceReadyState, nativeReadyState);
    if (nativeReadyEnablesControl &&
        Get<uint32_t>(svc, kServiceReadyState) == 3)
        localPlayer[kPlayerControlEnabled] = 1;
}
int __fastcall LateNativeHealthReset(uint8_t*,void*) {
    if(!g_botTable.empty()) {
        Put<uint32_t>(g_botTable[0].unit,kUnitMaxHp,13500u);
        Put<uint32_t>(g_botTable[0].unit,kUnitCurrentHp,4000u);
    }
    return 29;
}
void __fastcall RosterInit(uint8_t*, void*, void*, void*) {}
int rosterDraws = 0;
void __fastcall RosterDraw(uint8_t*, void*, uint8_t*, int) { ++rosterDraws; }
void __fastcall Gauge(uint8_t*, void*, int value) { hudGauge = value; ++hudCalls; }
void* __fastcall Find(void*, void*, uint32_t id) {
    for (int i = 0; i < created; ++i)
        if (Get<uint32_t>(units[i].data(), kUnitObjectId) == id) return units[i].data();
    if (searchHumanLookup && id >= 1 && id <= searchHumans.size()) return searchHumans[id - 1].data();
    return nullptr;
}
uint32_t __fastcall Lookup(void*, void*, uint32_t) { ++originalLookups; return 42; }
bool __fastcall IsPlayer(void*, void*, uint32_t id) { return id >= 1 && id <= 12; }
void* __fastcall FindHuman(void*, void*, uint32_t id) {
    return searchHumanLookup && id >= 1 && id <= searchHumans.size() ? searchHumans[id - 1].data() : nullptr;
}
__declspec(naked) int NativeParticipantContinuation() { __asm { mov eax, 1 } __asm { ret } }
__declspec(naked) int NativeTeamOnlyGate() {
    __asm {
        cmp dword ptr [ecx+20h], 1
        jne use_participants
        xor eax, eax
        ret
    use_participants:
        mov eax, 1
        ret
    }
}
__declspec(naked) int InvokeTeamGate(uint8_t*) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 40h
        push ebx
        push esi
        push edi
        mov ecx, [ebp+8]
        mov dword ptr [ebp-3Ch], 12345678h
        mov ebx, 11223344h
        mov esi, 55667788h
        mov edi, 22334455h
        stc
        call NativeTeamOnlyGate
        pushfd
        pop edx
        mov gateFrameFlags, edx
        mov gateFrameEbx, ebx
        mov gateFrameEsi, esi
        mov gateFrameEdi, edi
        mov gateFrameEcx, ecx
        mov edx, [ebp-3Ch]
        mov gateFrameFallback, edx
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}
__declspec(naked) int ScoreboardGateContinuation() {
    __asm {
        push eax
        pushfd
        pop eax
        mov scoreboardFrameFlags, eax
        pop eax
        mov scoreboardFrameEax, eax
        mov scoreboardFrameEbx, ebx
        mov scoreboardFrameEcx, ecx
        mov scoreboardFrameEdx, edx
        mov scoreboardFrameEsi, esi
        mov scoreboardFrameEdi, edi
        mov scoreboardFrameEbp, ebp
        push eax
        mov eax, [ebp-84h]
        mov scoreboardFrameUnit, eax
        pop eax
        test al, al
        jne hide_npc
        mov eax, 1
        ret
    hide_npc:
        xor eax, eax
        ret
    }
}
__declspec(naked) int InvokeScoreboardGate(uint8_t*, int) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 90h
        push ebx
        push esi
        push edi
        mov edx, [ebp+8]
        mov [ebp-84h], edx
        mov scoreboardExpectedEbp, ebp
        mov eax, 0A5A5A500h
        mov al, byte ptr [ebp+0Ch]
        mov ebx, 11223344h
        mov ecx, 55667788h
        mov edx, 22334455h
        mov esi, 66778899h
        mov edi, 33445566h
        stc
        call ScoreboardNpcGate
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}
__declspec(naked) int LifeGateContinuation() {
    __asm {
        push eax
        pushfd
        pop eax
        mov scoreboardFrameFlags, eax
        pop eax
        mov scoreboardFrameEax, eax
        mov scoreboardFrameEbx, ebx
        mov scoreboardFrameEcx, ecx
        mov scoreboardFrameEdx, edx
        mov scoreboardFrameEsi, esi
        mov scoreboardFrameEdi, edi
        mov scoreboardFrameEbp, ebp
        mov scoreboardFrameUnit, esi
        test al, al
        jne hide_npc
        mov eax, 1
        ret
    hide_npc:
        xor eax, eax
        ret
    }
}
__declspec(naked) int InvokeLifeGate(uint8_t*, uint8_t*, int) {
    __asm {
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        mov scoreboardExpectedEbp, ebp
        mov esi, [ebp+8]
        mov ebx, [ebp+0Ch]
        mov eax, 0A5A5A500h
        mov al, byte ptr [ebp+10h]
        mov ecx, 55667788h
        mov edx, 22334455h
        mov edi, 33445566h
        stc
        call ScoreboardLifeNpcGate
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}
__declspec(naked) int LifeCostContinuation() {
    __asm {
        // Exact instructions relocated from 0x5395FD.
        mov [ebp-18h], edi
        mov [ebp-1Ch], ebx
        mov lifeCostFrameEax, eax
        mov lifeCostFrameEcx, ecx
        mov lifeCostFrameEdx, edx
        mov lifeCostFrameEdi, edi
        pushfd
        pop eax
        mov lifeCostFrameFlags, eax
        mov eax, [ebp-18h]
        mov lifeCostNativePower, eax
        mov eax, [ebp-1Ch]
        mov lifeCostNativeDivisor, eax
        ret
    }
}
__declspec(naked) int InvokeLifeCostGate(uint8_t*, int, int) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 30h
        push ebx
        push esi
        push edi
        mov esi, [ebp+8]
        mov ebx, [ebp+0Ch]
        mov edi, [ebp+10h]
        mov eax, 0A5A5A5A5h
        mov ecx, 55667788h
        mov edx, 22334455h
        stc
        call ScoreboardLifeCostGate
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}
__declspec(naked) int TeleportGateContinuation() {
    __asm {
        push eax
        pushfd
        pop eax
        mov teleportFrameFlags, eax
        pop eax
        mov teleportFrameEax, eax
        mov teleportFrameEbx, ebx
        mov teleportFrameEcx, ecx
        mov teleportFrameEdx, edx
        mov teleportFrameEsi, esi
        mov teleportFrameEdi, edi
        mov teleportFrameEbp, ebp
        mov teleportFrameUnit, edi
        push eax
        mov eax, [ebp-70h]
        mov teleportFramePacket, eax
        pop eax
        test al, al
        jne native_npc_path
        mov eax, 1
        ret
    native_npc_path:
        xor eax, eax
        ret
    }
}
__declspec(naked) int InvokeTeleportGate(uint8_t*, const uint8_t*, int) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 80h
        push ebx
        push esi
        push edi
        mov edi, [ebp+8]
        mov eax, [ebp+0Ch]
        mov [ebp-70h], eax
        mov teleportExpectedEbp, ebp
        mov eax, 0A5A5A500h
        mov al, byte ptr [ebp+10h]
        mov ebx, 11223344h
        mov ecx, 55667788h
        mov edx, 22334455h
        mov esi, 66778899h
        fninit
        fld1
        fldpi
        movdqu xmm0, xmmword ptr [teleportXmm]
        fxsave [teleportBeforeFx]
        stc
        std
        call TeleportNpcGate
        fxsave [teleportAfterFx]
        cld
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}
int __fastcall NativeLockSearch(void*, void*, uint32_t sourceId, char p2, char p3) {
    seenSearchP2 = p2; seenSearchP3 = p3;
    if (throwLockSearch) RaiseException(0xE0000003, 0, 0, nullptr);
    auto source = static_cast<uint8_t*>(Find(um, nullptr, sourceId));
    selectedSearchTarget = 0;
    double distance = std::numeric_limits<double>::infinity();
    if (!source) return 0;
    if (!InvokeTeamGate(source)) return 0; // the native team-1 NPC-only exit
    CHECK(gateFrameEbx == 0x11223344 && gateFrameEsi == 0x55667788 && gateFrameEdi == 0x22334455);
    CHECK(gateFrameEcx == reinterpret_cast<uint32_t>(source));
    if (g_targetSearchUm) {
        CHECK((gateFrameFlags & 1) != 0);
        CHECK(gateFrameFallback == 0);
    } else CHECK(gateFrameFallback == 0x12345678);
    // The pinned native function enumerates compact 1..playerCount, then uses
    // the returned unit's real +4 id. Model that seam, not the game's combat.
    for (int index = 1; index <= playerCount; ++index) {
        auto candidate = static_cast<uint8_t*>(FindPlayer(um, nullptr, index));
        // The real native eligibility and visibility helpers repeat the lookup
        // through FindObject with the compact index. Both must agree.
        if (candidate != FindObjectForSearch(um, nullptr, index)) continue;
        if (candidate && Get<int>(candidate, 0xEC4) == 0) continue;
        if (!candidate || candidate == source || Get<int>(candidate, 0x38) <= 0 ||
            Get<int>(candidate, 0x20) == Get<int>(source, 0x20)) continue;
        const double next = std::abs(Get<float>(candidate, 0x40) - Get<float>(source, 0x40));
        if (next < distance) { distance = next; selectedSearchTarget = Get<uint32_t>(candidate, 4); }
    }
    return selectedSearchTarget ? 1 : 0;
}
void __fastcall Colour(void*, void*, int index, int colour) { slotColourIndex = index; slotColourValue = colour; }
void* __cdecl Grid() { return &manager; }
int __fastcall GridFind(void*, void*, const uint8_t** record, uint32_t id, int, char) {
    if (id < 100 || id >= 112) return 0;
    *record = npcs[id - 100].data(); return 1;
}
void __fastcall Append(uint8_t* unit, void*, uint32_t) {
    if (!failAppend) Put(unit, kUnitDeckEnd, Get<uint8_t*>(unit, kUnitDeckEnd) + kUnitDeckEntry);
}
void __fastcall Switch(uint8_t*, void*, int form, char) { ++switchCalls; switchedForm = form; }
int __fastcall Playback(void*, void*, uint8_t*) { ++originalPlayback; return 17; }
int missionReadyCalls = 0, missionReadySucceedsAfter = 1;
bool missionReadySawRelease = false;
int missionRespawnCalls = 0;
void* missionRespawnUm = nullptr;
uint32_t missionRespawnObject = 0;
SdgoAceAiMissionPlaybackContextV1 missionPlaybackSeen{};
int missionPlaybackQueryResult = 0;
uint32_t __cdecl MissionObjectForPilot(void*, uint32_t pilot) {
    return pilot == (kAiPilotBit | 77u) ? 1001u : 0u;
}
int __cdecl MissionSlotForObject(void*, uint32_t object) {
    return object == 1001u ? 4 : -1;
}
int __cdecl MissionKeepDead(uint8_t*) { return 0; }
void __cdecl MissionRespawnComplete(void* managerValue, uint32_t object) {
    ++missionRespawnCalls;
    missionRespawnUm = managerValue;
    missionRespawnObject = object;
    missionPlaybackSeen = {
        sizeof(missionPlaybackSeen), SDGO_ACE_AI_OBSERVER_VERSION};
    missionPlaybackQueryResult =
        SdgoMatchAiGetMissionPlaybackContextV1(&missionPlaybackSeen);
}
int __cdecl MissionReady(uint8_t* readyMode) {
    ++missionReadyCalls;
    missionReadySawRelease = readyMode == mode.data() &&
        Get<uint32_t>(service.data(), kServiceReadyState) == 3 &&
        g_missionPostNativeReadyMode == readyMode;
    return missionReadyCalls >= missionReadySucceedsAfter ? 1 : 0;
}
void __fastcall Udp(uint8_t* wait, void*) {
    ++udpCalls;
    CHECK(Get<uint32_t>(wait, kWaitRoomSlots) == 7);
    CHECK(Get<uint32_t>(wait, kWaitRoomSlots + kWaitRoomSlotStride) == 0);
    if (throwUdp) RaiseException(0xE0000002, 0, 0, nullptr);
}
bool CallUdp(uint8_t* wait) {
    __try { UdpSetup(wait, nullptr); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void __fastcall Nat(uint8_t*, void*) { ++natCalls; }
void* __cdecl Allocate(size_t size) {
    if (allocationBudget-- <= 0) return nullptr;
    void* p = std::malloc(size); allocations.push_back(p); return p;
}
void __fastcall Camera(uint8_t* cam, void*) {
    auto target = Get<uint8_t*>(cam, kCameraTarget);
    seenYaw = Get<float>(target, kUnitAimYaw); seenPitch = Get<float>(target, kUnitAimPitch);
    if (throwCamera) RaiseException(0xE0000001, 0, 0, nullptr);
}
bool CallCamera() {
    __try { TrackingUpdate(camera.data(), nullptr); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void Records(int humanCount, int aiCount) {
    Put(room.data(), kRoomHumansBegin, humans.data());
    Put(room.data(), kRoomHumansEnd, humans.data() + humanCount * kRecordSize);
    Put(room.data(), kRoomAiBegin, ais.data());
    Put(room.data(), kRoomAiEnd, ais.data() + aiCount * kRecordSize);
    for (int i = 0; i < humanCount; ++i) {
        auto rec = humans.data() + i * kRecordSize;
        Put(rec, kRecordServerId, 7u + i); rec[kRecordTeam] = 1; rec[kRecordColour] = 2;
    }
    for (int i = 0; i < aiCount; ++i) {
        auto rec = ais.data() + i * kRecordSize;
        Put(rec, kRecordServerId, kAiPilotBit | (100u + i));
        Put(rec, kRecordNpcData, 100u + i);
        rec[kRecordTeam] = 2; rec[kRecordColour] = 1;
    }
    Put(room.data(), kRoomLocalPlayer, 7u);
    humans[kRecordMaster] = 1;
}
void Reset(int classIndex = 0, int roomMode = 1) {
    for (void* p : allocations) std::free(p);
    allocations.clear(); allocationBudget = 12;
    createdPositions.clear();startPointCount[1]=startPointCount[2]=12;startPoints={};
    for(int colour=1;colour<=2;++colour)for(int i=0;i<12;++i)
        Put<float>(startPoints[colour][i].data(),kStartPointPos,static_cast<float>(colour*100+i));
    room.fill(0); service.fill(0); mode.fill(0); app.fill(0); camera.fill(0); hud.fill(0);
    humans.fill(0); ais.fill(0); packet.fill(0); units = {}; slots = {}; decks = {}; nodes = {}; npcs = {};
    for (int i = 0; i < 12; ++i) { Put<int32_t>(npcs[i].data(), kNpcPoints, 4); Put<uint32_t>(npcs[i].data(), kNpcUnitDataId, 2000u + i); }
    vtable.fill(nullptr); hudVtable.fill(nullptr); rosterVtable.fill(nullptr); rosterPanel.fill(0);
    g_rosterInit = reinterpret_cast<RosterInitFn>(&RosterInit);
    g_originalRosterRow = reinterpret_cast<RosterRowFn>(&RosterDraw); rosterDraws = 0;
    rosterVtable[10] = reinterpret_cast<void*>(g_rosterInit);
    Put(rosterPanel.data(), 0, rosterVtable.data()); Put(hud.data(), 0x1C08, rosterPanel.data());
    vtable[kModeCreateNpcSlot] = reinterpret_cast<void*>(&Create);
    hudVtable[kInterfaceSetGaugeSlot] = reinterpret_cast<void*>(&Gauge);
    Put(mode.data(), 0, vtable.data()); Put(mode.data(), kModeRoom, room.data());
    Put(mode.data(), kModeInterface, hud.data()); Put(hud.data(), 0, hudVtable.data());
    Put(service.data(), kServiceMode, mode.data()); Put(app.data(), kAppGameMain, service.data());
    localPlayer.fill(0); manager.fill(0); Put(manager.data(), kManagerPlayer, localPlayer.data());
    nativeReadyState = -1; nativeReadyCalls = 0;
    nativeReadyEnablesControl = true;
    g_originalGameReady = reinterpret_cast<GameReadyFn>(&NativeReady);
    Put<uint16_t>(room.data(), kModeRoomMode, static_cast<uint16_t>(roomMode));
    std::fill(std::begin(g_vtables), std::end(g_vtables), nullptr); g_vtables[classIndex] = vtable.data();
    g_api = &ai_test::api; g_gameApp = &App; g_game.unitManager = &um;
    g_game.isNetwork = &Network; g_game.isObserver = reinterpret_cast<IsObserverFn>(&Observer);
    g_game.findStartPoint = reinterpret_cast<FindStartPointFn>(&Start);
    g_game.baseCreateNpc = reinterpret_cast<CreateNpcFn>(&Create);
    g_game.setPlayerInfo = reinterpret_cast<SetPlayerInfoFn>(&SetInfo);
    g_game.playerSlot = reinterpret_cast<PlayerSlotFn>(&Slot);
    g_game.assign = reinterpret_cast<WStringAssignFn>(&Assign);
    g_game.addAiUnit = reinterpret_cast<AddAiUnitFn>(&AddAi);
    g_game.addObject = reinterpret_cast<AddObjectFn>(&AddObject);
    g_game.calculateTeam = reinterpret_cast<CalculateTeamFn>(&Calculate);
    g_game.enableAi = reinterpret_cast<EnableAiFn>(&Enable);
    g_game.disableAi = reinterpret_cast<EnableAiFn>(&Disable);
    g_game.releaseAttack = g_game.moveStop = g_game.resetInputs = reinterpret_cast<EnableAiFn>(&StopNativeInput);
    g_setPlayerCount = reinterpret_cast<SetPlayerCountFn>(&Count);
    g_originalPlayerSlot = reinterpret_cast<PlayerSlotFn>(&Slot);
    g_findObject = reinterpret_cast<FindObjectFn>(&Find);
    g_originalFindObject = reinterpret_cast<FindObjectFn>(&Find);
    g_originalObjectIdFromPilot = reinterpret_cast<ObjectIdFromPilotFn>(&Lookup);
    g_originalIsPlayerObject = reinterpret_cast<IsPlayerObjectFn>(&IsPlayer);
    g_originalFindPlayer = reinterpret_cast<FindPlayerFn>(&FindHuman);
    g_originalSetSlotColour = reinterpret_cast<SetSlotColourFn>(&Colour);
    g_gridData = &Grid; g_gridFind = reinterpret_cast<GridFindFn>(&GridFind);
    g_addDeckUnit = reinterpret_cast<AddDeckUnitFn>(&Append); g_switchDeck = reinterpret_cast<SwitchDeckFn>(&Switch);
    g_originalPlaybackUnit = reinterpret_cast<PlaybackUnitFn>(&Playback);
    g_originalUdpSetup = reinterpret_cast<UdpSetupFn>(&Udp); g_originalNatCheck = reinterpret_cast<NatCheckFn>(&Nat);
    g_gameNew = &Allocate; g_originalTrackingUpdate = reinterpret_cast<CameraUpdateFn>(&Camera);
    g_botTable.clear(); g_botMode = nullptr; g_cameraAim = {}; g_soloAiMode = nullptr;
    g_missionLifecycle = nullptr;
    g_missionRespawnPending.clear();
    g_missionPlaybackContext = {};
    missionPlaybackSeen = {};
    missionPlaybackQueryResult = 0;
    g_missionReadyMode = nullptr;
    g_missionPostNativeReadyMode = nullptr;
    g_missionReadyComplete = false;
    missionReadyCalls = 0;
    missionReadySucceedsAfter = 1;
    missionReadySawRelease = false;
    missionRespawnCalls = 0;
    missionRespawnUm = nullptr;
    missionRespawnObject = 0;
    std::memset(g_startDecks, 0, sizeof(g_startDecks));
    created = playerCount = enabled = calculated = hudCalls = hudGauge = 0;
    switchCalls = udpCalls = natCalls = originalPlayback = originalLookups = nativeSlotCalls = 0;
    switchedForm = slotColourIndex = slotColourValue = -1;
    g_aiEnabled = false; g_logDiagnostics = false; g_viewStateLogs = g_deadViewLogs = 0;
    searchHumanLookup = throwLockSearch = false; searchHumans = {}; selectedSearchTarget = 0;
    g_targetSearchUm = nullptr; g_lockFaults = 0;
    g_targetTeamOriginal = fixtureTeamTrampoline ? fixtureTeamTrampoline : reinterpret_cast<void*>(&NativeTeamOnlyGate);
    g_targetParticipants = reinterpret_cast<void*>(&NativeParticipantContinuation);
    g_scoreboardNpcGateOriginal = reinterpret_cast<void*>(&ScoreboardGateContinuation);
    g_scoreboardLifeNpcOriginal = reinterpret_cast<void*>(&LifeGateContinuation);
    g_scoreboardLifeCostOriginal = reinterpret_cast<void*>(&LifeCostContinuation);
    g_teleportNpcGateOriginal = reinterpret_cast<void*>(&TeleportGateContinuation);
    network = true; observer = failAppend = throwCamera = throwUdp = false; starts.clear();
    createdCurrentHp = createdMaxHp = 0;
}
void StartEntry(int slot, uint32_t id, int count, std::initializer_list<uint32_t> ids,
                std::initializer_list<uint32_t> maximums = {}) {
    auto entry = packet.data() + kStartPacketSlots + slot * kStartSlotStride;
    Put(entry, 0, id); entry[kStartSlotUnits] = static_cast<uint8_t>(count); entry[kStartSlotPoints] = 9;
    int i = 0; auto maximum = maximums.begin(); for (auto npc : ids) {
        auto block = entry + kStartSlotUnitBlocks + i * kStartUnitBlock;
        Put(block, 0, npc);
        if (maximum != maximums.end()) { Put(block, kStartUnitMaxHp, *maximum); ++maximum; }
        Put<uint16_t>(block, kStartUnitLifeCost, static_cast<uint16_t>(455 + i)); ++i;
    }
}
void Spawn(int classIndex = 0, int roomMode = 1, int humanCount = 1, int aiCount = 2) {
    Reset(classIndex, roomMode); Records(humanCount, aiCount); SpawnAiPlayers(mode.data(), "test");
}
bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }
std::array<uint8_t,0x13> deliveredTransform{};
int deliveredTransformCalls=0;
DWORD transformIncomingError=0;
bool deliverTransformMessage=false,transformLateRespawn=false;
uint16_t transformMessageType=0x1D;
uint32_t transformMessageMode=1;
int localTransformMessages=0,networkTransformMessages=0;
std::array<uint8_t,0x20> deliveredTransformMessage{};
void __fastcall NativeTransformCombatEvent(uint8_t* unit,void*,const uint8_t* message) {
    ++localTransformMessages;std::memcpy(deliveredTransformMessage.data(),message,deliveredTransformMessage.size());
    // This is the original local receiver's Msg1D mode admission, simulated
    // only in the fixture. Production invokes that receiver without writes.
    auto* movement=Get<uint8_t*>(unit,0x9C8);
    Put(movement,0x2C0,Get<uint32_t>(message,0x10));
}
void __fastcall NativeTransformNetworkMessage(uint8_t* unit,void*,const uint8_t* message) {
    ++networkTransformMessages;
    if(Get<uint16_t>(message,0)==0x1D&&Get<uint32_t>(message,0x10)!=2) {
        auto* movement=Get<uint8_t*>(unit,0x9C8);
        Put(movement,8,movement+0xD4);
    }
}
int __stdcall NativeTransformNotice(const uint8_t* noticeData) {
    ++deliveredTransformCalls;transformIncomingError=GetLastError();
    std::memcpy(deliveredTransform.data(),noticeData,deliveredTransform.size());
    if(deliverTransformMessage) {
        std::array<uint8_t,0x20> message{};
        Put(message.data(),0,transformMessageType);Put(message.data(),0x10,transformMessageMode);
        Put(message.data(),0x14,Get<uint32_t>(noticeData,0xA));message[0x18]=noticeData[0xE];
        auto* unit=g_botTable[0].unit;
        if(transformLateRespawn)Put(unit,0x9D8,uint32_t(6));
        UnitNetworkMessage(unit,nullptr,message.data());
    }
    SetLastError(0x4455u);return 0x3344;
}
uint32_t hostForwarded=0;
int hostForwardCalls=0;
bool hostNativeResult=true;
uint8_t* __fastcall HostRoomInfo(uint8_t* model,void*) { return Get<uint8_t*>(model,4); }
uint32_t __fastcall HostGetter(uint8_t*,void*) { return 0; }
bool __fastcall NativeHostChange(uint8_t*,void*,uint32_t pilot) {
    ++hostForwardCalls;hostForwarded=pilot;return hostNativeResult;
}
void TestHumanHost() {
    Reset();
    std::array<uint8_t,0x3D00> packed{};
    uint8_t model[0x30]{};void* modelVtable[29]{};
    modelVtable[7]=reinterpret_cast<void*>(&HostRoomInfo);
    modelVtable[28]=reinterpret_cast<void*>(&HostGetter);
    Put(model,0,static_cast<void**>(modelVtable));Put(model,4,packed.data());
    Put(model,0x24,uint32_t{31});
    g_roomHost.roomInfo=reinterpret_cast<match_ai_host::RoomInfo>(&HostRoomInfo);
    g_roomHost.hostGetter=modelVtable[28];
    g_changeRoomHost=reinterpret_cast<ChangeRoomHostFn>(&NativeHostChange);
    Put(packed.data(),0x4CE,uint32_t{31});Put(packed.data(),0x95C,uint32_t{31});
    Put(packed.data(),0x95C+6*0x48E,uint32_t{0x80000002u});
    hostForwardCalls=0;hostNativeResult=true;
    for(uint8_t modeId:{uint8_t{1},uint8_t{3},uint8_t{6},uint8_t{7},uint8_t{9}}) {
        packed[5]=modeId;
        CHECK(ChangeRoomHost(model,nullptr,0x80000002u));
        CHECK(hostForwarded==31);
    }
    CHECK(hostForwardCalls==5);
    hostNativeResult=false;
    CHECK(!ChangeRoomHost(model,nullptr,0x80000002u) && hostForwarded==31);
    hostNativeResult=true;
    Put(packed.data(),0x95C+0x48E,uint32_t{32});
    CHECK(ChangeRoomHost(model,nullptr,32) && hostForwarded==32);
    Put(packed.data(),0x95C,uint32_t{0});
    CHECK(ChangeRoomHost(model,nullptr,0x80000002u) && hostForwarded==32);
    Put(packed.data(),0x95C+0x48E,uint32_t{0});
    const int before=hostForwardCalls;
    CHECK(!ChangeRoomHost(model,nullptr,0x80000002u) && hostForwardCalls==before);
    packed[5]=5;
    CHECK(ChangeRoomHost(model,nullptr,0x80000002u) && hostForwarded==0x80000002u);
    packed[5]=3;modelVtable[28]=nullptr;
    CHECK(ChangeRoomHost(model,nullptr,0x80000002u) && hostForwarded==0x80000002u);
    g_roomHost={};g_changeRoomHost=nullptr;
}
}

int main() {
    using namespace fixture;
    SCENARIO("mission lifecycle V2 retries ready after native release and completes exact respawns");
    Reset(0, 5);
    SdgoMissionClientLifecycleV1 missionV1{
        sizeof(missionV1), 1, &MissionObjectForPilot,
        &MissionSlotForObject, &MissionKeepDead};
    CHECK(SdgoMatchAiRegisterMissionV1(&missionV1) == 1);
    g_missionLifecycle = nullptr;
    SdgoMissionClientLifecycleV2 missionV2{
        sizeof(missionV2), 2, &MissionObjectForPilot,
        &MissionSlotForObject, &MissionKeepDead,
        &MissionRespawnComplete, &MissionReady};
    auto truncatedMissionV2 = missionV2;
    truncatedMissionV2.size = sizeof(SdgoMissionClientLifecycleV1);
    CHECK(SdgoMatchAiRegisterMissionV1(
              reinterpret_cast<const SdgoMissionClientLifecycleV1*>(
                  &truncatedMissionV2)) == 0);
    CHECK(SdgoMatchAiRegisterMissionV1(
              reinterpret_cast<const SdgoMissionClientLifecycleV1*>(
                  &missionV2)) == 1);
    Put<uint32_t>(service.data(), kServiceReadyState, 3);
    CHECK(SdgoMatchAiMissionTickV1(mode.data()) == 1 &&
          missionReadyCalls == 0 &&
          g_missionPostNativeReadyMode == nullptr);
    Put<uint32_t>(service.data(), kServiceReadyState, 2);
    SetSlotColour(um, nullptr, 1000, 2);
    CHECK(slotColourIndex == 4 && slotColourValue == 2);
    CHECK(g_missionRespawnPending.size() == 1 &&
          missionRespawnCalls == 0);
    CHECK(PlaybackUnit(nullptr, nullptr, nullptr) == 17);
    CHECK(g_missionRespawnPending.empty() && missionRespawnCalls == 1 &&
          missionRespawnUm == um && missionRespawnObject == 1001u);
    CHECK(missionPlaybackQueryResult == 1 &&
          missionPlaybackSeen.active == 1 &&
          missionPlaybackSeen.object_id == 1001u &&
          missionPlaybackSeen.colour == 2u &&
          missionPlaybackSeen.native_result == 17u);
    SdgoAceAiMissionPlaybackContextV1 inactivePlayback{
        sizeof(inactivePlayback), SDGO_ACE_AI_OBSERVER_VERSION};
    CHECK(SdgoMatchAiGetMissionPlaybackContextV1(&inactivePlayback) == 0);
    inactivePlayback.size = sizeof(inactivePlayback) - 1;
    CHECK(SdgoMatchAiGetMissionPlaybackContextV1(&inactivePlayback) == 0);
    missionReadySucceedsAfter = 2;
    nativeReadyState = 3;
    nativeReadyEnablesControl = false;
    GameReady(service.data(), nullptr);
    CHECK(missionReadyCalls == 1 && missionReadySawRelease &&
          localPlayer[kPlayerControlEnabled] == 0 &&
          g_missionPostNativeReadyMode == mode.data() &&
          !g_missionReadyComplete);
    CHECK(SdgoMatchAiMissionTickV1(mode.data()) == 1);
    CHECK(missionReadyCalls == 2 && g_missionReadyComplete);
    CHECK(SdgoMatchAiMissionTickV1(mode.data()) == 1 &&
          missionReadyCalls == 2);
    CHECK(!MissionControlReleased(room.data()) &&
          g_missionPostNativeReadyMode == nullptr);

    SCENARIO("same-target native transform notices preserve the locally owned AI controller");
    const int transformModes[]={1,3,6,9,7};
    for(int modeIndex=0;modeIndex<5;++modeIndex) {
        Spawn(modeIndex,transformModes[modeIndex]);
        auto& bot=g_botTable[0];auto* unit=bot.unit;
        std::array<uint8_t,0x300> movement{};
        Put(unit,0x9C8,movement.data());Put(movement.data(),0x21C,unit);
        Put(movement.data(),4,movement.data()+0xD4);Put(movement.data(),8,uint32_t(0));
        Put(movement.data(),0x2B0,uint32_t(10209));Put(unit,0xEC4,uint32_t(1));Put(unit,0x9D8,uint32_t(1));
        std::array<uint8_t,0x13> notice{};Put(notice.data(),0,uint16_t(0xA44));
        Put(notice.data(),6,bot.pilotId);Put(notice.data(),0xA,uint32_t(10209));notice[0xE]=1;
        Put(notice.data(),0xF,uint32_t(0xAABBCCDD));
        g_originalTransformNotice=&NativeTransformNotice;deliveredTransformCalls=0;
        SetLastError(0x2233u);
        CHECK(TransformNotice(notice.data())==0x3344&&deliveredTransformCalls==1);
        CHECK(deliveredTransform[0xE]==0&&notice[0xE]==1);
        CHECK(transformIncomingError==0x2233u&&GetLastError()==0x4455u);
        for(size_t n=0;n<notice.size();++n)if(n!=0xE)CHECK(deliveredTransform[n]==notice[n]);
        CHECK(Get<uint8_t*>(movement.data(),4)==movement.data()+0xD4&&
              Get<uint32_t>(movement.data(),8)==0&&Get<uint32_t>(movement.data(),0x2B0)==10209);
        g_originalUnitNetworkMessage=reinterpret_cast<UnitMessageFn>(&NativeTransformNetworkMessage);
        g_unitCombatEvent=reinterpret_cast<UnitMessageFn>(&NativeTransformCombatEvent);
        deliverTransformMessage=true;
        for(uint8_t replay:{uint8_t(0),uint8_t(1)}) {
            notice[0xE]=replay;localTransformMessages=networkTransformMessages=0;
            Put(movement.data(),0x2C0,uint32_t(0));Put(movement.data(),8,uint32_t(0));
            CHECK(TransformNotice(notice.data())==0x3344);
            CHECK(localTransformMessages==1&&networkTransformMessages==0);
            CHECK(Get<uint32_t>(movement.data(),0x2C0)==1&&Get<uint32_t>(movement.data(),8)==0);
            CHECK(Get<uint8_t*>(movement.data(),4)==movement.data()+0xD4&&Get<uint32_t>(movement.data(),0x2B0)==10209);
            CHECK(deliveredTransformMessage[0x18]==0&&Get<uint32_t>(deliveredTransformMessage.data(),0x14)==10209);
            CHECK(!g_transformConfirmation.active&&notice[0xE]==replay);
        }
        // TransformInit can switch the active definition before D4 Release.
        // The native notice then emits mode2 for this same in-flight target.
        const auto previousDefinition=Get<uint8_t*>(unit,0x9C4);
        std::array<uint8_t,4> committedDefinition{};
        Put(committedDefinition.data(),0,uint32_t(10209));Put(unit,0x9C4,committedDefinition.data());
        transformMessageMode=2;localTransformMessages=networkTransformMessages=0;
        Put(movement.data(),0x2C0,uint32_t(0));Put(movement.data(),8,uint32_t(0));
        CHECK(TransformNotice(notice.data())==0x3344);
        CHECK(localTransformMessages==1&&networkTransformMessages==0);
        CHECK(Get<uint32_t>(movement.data(),0x2C0)==2&&Get<uint32_t>(movement.data(),8)==0);
        CHECK(Get<uint32_t>(deliveredTransformMessage.data(),0x10)==2&&
              Get<uint32_t>(deliveredTransformMessage.data(),0x14)==10209);
        CHECK(Get<uint8_t*>(unit,0x9C4)==committedDefinition.data()&&Get<uint32_t>(committedDefinition.data(),0)==10209);
        Put(committedDefinition.data(),0,uint32_t(10208));
        localTransformMessages=networkTransformMessages=0;Put(movement.data(),0x2C0,uint32_t(0));
        CHECK(TransformNotice(notice.data())==0x3344);
        CHECK(localTransformMessages==0&&networkTransformMessages==1&&Get<uint32_t>(movement.data(),0x2C0)==0);
        Put(unit,0x9C4,previousDefinition);transformMessageMode=1;
        for(int negative=0;negative<3;++negative) {
            localTransformMessages=networkTransformMessages=0;
            transformMessageMode=negative==0?2u:1u;
            transformMessageType=negative==1?0x18:0x1D;
            transformLateRespawn=negative==2;
            TransformNotice(notice.data());
            CHECK(localTransformMessages==0&&networkTransformMessages==1);
            Put(unit,0x9D8,uint32_t(1));Put(movement.data(),8,uint32_t(0));
        }
        deliverTransformMessage=false;transformLateRespawn=false;transformMessageMode=1;transformMessageType=0x1D;
        notice[0xE]=1;CHECK(!g_transformConfirmation.active);
        for(int condition=0;condition<10;++condition) {
            const auto saved=notice;
            switch(condition) {
            case 0:unit[kUnitRemote]=1;break;
            case 1:humans[kRecordMaster]=0;break;
            case 2:observer=true;break;
            case 3:network=false;break;
            case 4:Put(unit,0x9D8,uint32_t(6));break;
            case 5:Put(notice.data(),0xA,uint32_t(10208));break;
            case 6:Put(movement.data(),4,movement.data()+0x20);break;
            case 7:Put(notice.data(),6,uint32_t(7));break;
            case 8:Put(unit,0x9D8,uint32_t(3));break;
            case 9:Put(unit,0x9D8,uint32_t(4));break;
            }
            CHECK(TransformNotice(notice.data())==0x3344);
            CHECK(deliveredTransform==notice);
            notice=saved;unit[kUnitRemote]=0;humans[kRecordMaster]=1;observer=false;network=true;
            Put(unit,0x9D8,uint32_t(1));Put(movement.data(),4,movement.data()+0xD4);
        }
        // Pending-only D4 has not run Entry and its latch can be stale.
        // An ordinary acknowledgement already carrying zero needs no change.
        Put(movement.data(),4,movement.data()+0x20);Put(movement.data(),8,movement.data()+0xD4);
        CHECK(TransformNotice(notice.data())==0x3344&&deliveredTransform==notice);
        notice[0xE]=0;CHECK(TransformNotice(notice.data())==0x3344&&deliveredTransform==notice);

        // Regression coverage for Mode 6 100Hz transform loop & forced server transforms:
        // 1) replay==0 confirmation while in D4 with hurtState in {3,4,6} still reuses local receiver.
        deliverTransformMessage=true;transformMessageType=0x1D;transformMessageMode=1;
        Put(movement.data(),4,movement.data()+0xD4);Put(movement.data(),8,uint32_t(0));
        Put(movement.data(),0x2B0,uint32_t(10209));
        for(uint32_t h:{uint32_t(3),uint32_t(4),uint32_t(6)}) {
            notice[0xE]=0;localTransformMessages=networkTransformMessages=0;
            Put(unit,0x9D8,h);Put(movement.data(),0x2C0,uint32_t(0));
            CHECK(TransformNotice(notice.data())==0x3344);
            CHECK(localTransformMessages==1&&networkTransformMessages==0);
            CHECK(Get<uint32_t>(movement.data(),0x2C0)==1&&Get<uint32_t>(movement.data(),8)==0);
        }
        // 2) replay==1 outside D4 (move+4!=D4) with hurtState in {1,3,4} preserves replay=1 and routes forced via local receiver.
        Put(movement.data(),4,movement.data()+0x20);
        for(uint32_t h:{uint32_t(1),uint32_t(3),uint32_t(4)}) {
            notice[0xE]=1;localTransformMessages=networkTransformMessages=0;
            Put(unit,0x9D8,h);Put(movement.data(),0x2C0,uint32_t(0));
            CHECK(TransformNotice(notice.data())==0x3344);
            CHECK(deliveredTransform==notice);
            CHECK(localTransformMessages==1&&networkTransformMessages==0);
            CHECK(deliveredTransformMessage[0x18]==1&&Get<uint32_t>(movement.data(),0x2C0)==1);
        }
        // 3) replay==1 with hurtState==6 stays on generic network receiver.
        notice[0xE]=1;localTransformMessages=networkTransformMessages=0;
        Put(unit,0x9D8,uint32_t(6));Put(movement.data(),0x2C0,uint32_t(0));
        CHECK(TransformNotice(notice.data())==0x3344);
        CHECK(deliveredTransform==notice);
        CHECK(localTransformMessages==0&&networkTransformMessages==1);
        deliverTransformMessage=false;
        // 4) Standalone UnitNetworkMessage deferred forced transform end (0x31C4==1, Msg1D+19==1) routes to local receiver.
        Put(unit,0x9D8,uint32_t(1));
        std::array<uint8_t,0x20> deferredMsg{};
        Put(deferredMsg.data(),0,uint16_t(0x1D));Put(deferredMsg.data(),0x10,uint32_t(1));
        Put(deferredMsg.data(),0x14,uint32_t(10209));deferredMsg[0x19]=1;
        localTransformMessages=networkTransformMessages=0;unit[0x31C4]=1;
        UnitNetworkMessage(unit,nullptr,deferredMsg.data());
        CHECK(localTransformMessages==1&&networkTransformMessages==0);
        localTransformMessages=networkTransformMessages=0;unit[0x31C4]=0;
        UnitNetworkMessage(unit,nullptr,deferredMsg.data());
        CHECK(localTransformMessages==0&&networkTransformMessages==1);
    }
    SCENARIO("AI MVP cannot own a player room; native human transfers and no-change results are preserved");
    TestHumanHost();
    CHECK(MH_Initialize() == MH_OK);
    CHECK(MH_CreateHook(reinterpret_cast<void*>(&NativeTeamOnlyGate), reinterpret_cast<void*>(&TargetTeamGate), &fixtureTeamTrampoline) == MH_OK);
    CHECK(MH_EnableHook(reinterpret_cast<void*>(&NativeTeamOnlyGate)) == MH_OK);
    SCENARIO("master, remote, slot cap and AI enable once");
    Spawn(); CHECK(g_botTable.size() == 2 && playerCount == 3 && calculated == 1);
    CHECK(!units[0][0x326C] && !units[1][0x326C]);
    CHECK(Get<uint32_t>(units[0].data(), kUnitPendingControl) == 0);
    CHECK(g_soloAiMode == mode.data());
    CHECK(units[0][kUnitRemote] == 0 && units[0][kUnitLocalControl] == 1 && units[0][kUnitMasterNpc] == 1);
    CHECK(starts[0] == std::make_pair(1, 0) && starts[1] == std::make_pair(1, 1));
    Put<uint32_t>(service.data(), kServiceReadyState, 3);
    EnableBots(service.data()); EnableBots(service.data()); CHECK(enabled == 2);
    Reset(); Records(2, 1); humans[kRecordMaster] = 0; SpawnAiPlayers(mode.data(), "remote");
    CHECK(units[0][kUnitRemote] == 1 && units[0][kUnitLocalControl] == 0);
    Spawn(0, 1, 11, 3); CHECK(g_botTable.size() == 1 && playerCount == 12);
    Reset(); Records(1, 2); network = false; SpawnAiPlayers(mode.data(), "offline"); CHECK(created == 0);
    Reset(); Records(1, 0); SpawnAiPlayers(mode.data(), "none"); CHECK(g_botTable.empty());

    SCENARIO("Ace client snapshot reads native selected form, canonical machine and actual slot record");
    Spawn(0, 1, 1, 1);
    auto& aceBot = g_botTable[0];
    const uint32_t nativePilot = aceBot.pilotId;
    const uint32_t acePilot = nativePilot |
        battle_ai::ace::kAcePilotBit |
        (static_cast<uint32_t>(battle_ai::Difficulty::Hard) << 28);
    aceBot.pilotId = acePilot;
    aceBot.ace = true;
    aceBot.effectiveDifficulty = battle_ai::Difficulty::Hard;
    aceBot.generation = 77;
    aceBot.acePilotName = L"王牌甲";
    Put<uint32_t>(aceBot.unit, kUnitServerId, acePilot);
    Put<int>(aceBot.unit, kUnitDeckIndex, 0);
    Put<uint32_t>(aceBot.unit, 0x38, 960u);
    Put<uint32_t>(aceBot.unit, 0x3C, 1200u);
    auto* aceRecord = Get<uint8_t*>(slots[aceBot.slot].data(), kSlotRecord);
    Put<uint32_t>(aceRecord, kRecordServerId, acePilot);
    aceRecord[kRecordTeam] = 1;
    aceRecord[kRecordColour] = 2;
    Assign(slots[aceBot.slot].data() + kSlotName, nullptr,
           L"王牌甲", 3);
    SdgoAceAiPvpClientSnapshotV1 aceSnapshot{
        sizeof(aceSnapshot), SDGO_ACE_AI_OBSERVER_VERSION};
    CHECK(SdgoMatchAiGetAceSnapshotV1(&aceSnapshot) == 1);
    CHECK(aceSnapshot.unit_count == 1 &&
          aceSnapshot.units[0].pilot_id == acePilot &&
          aceSnapshot.units[0].native_pilot_id == nativePilot &&
          aceSnapshot.units[0].object_id == aceBot.objectId &&
          aceSnapshot.units[0].npc_id == aceBot.deckNpc[0] &&
          aceSnapshot.units[0].machine_id == 2000u &&
          aceSnapshot.units[0].generation == 77u &&
          aceSnapshot.units[0].current_hp == 960u &&
          aceSnapshot.units[0].max_hp == 1200u &&
          aceSnapshot.units[0].slot == aceBot.slot &&
          aceSnapshot.units[0].form == 0 &&
          aceSnapshot.units[0].effective_difficulty == 2 &&
          aceSnapshot.units[0].ace == 1 &&
          aceSnapshot.units[0].team == 1 &&
          aceSnapshot.units[0].colour == 2 &&
          aceSnapshot.units[0].active == 1 &&
          aceSnapshot.units[0].slot_name_valid == 1 &&
          aceSnapshot.units[0].name_matches == 1 &&
          !wcscmp(aceSnapshot.units[0].expected_name, L"王牌甲") &&
          !wcscmp(aceSnapshot.units[0].slot_name, L"王牌甲"));
    aceSnapshot.size = sizeof(aceSnapshot) - 1;
    CHECK(SdgoMatchAiGetAceSnapshotV1(&aceSnapshot) == 0);

    SCENARIO("seven enemies cycle native map start points without changing UM slots or colours");
    for(int points:{1,2,4,6})for(bool remote:{false,true}) {
        Reset();Records(1,7);startPointCount[1]=points;humans[kRecordMaster]=remote ? 0:1;
        SpawnAiPlayers(mode.data(),"asymmetric map");
        CHECK(created==7 && playerCount==8 && g_botTable.size()==7);
        for(int i=0;i<7;++i) {
            CHECK(createdPositions[i]==static_cast<float>(100+i%points));
            CHECK(g_botTable[i].slot==i+1);
            auto record=Get<uint8_t*>(slots[i+1].data(),kSlotRecord);
            CHECK(record[kRecordColour]==1 && record[kRecordTeam]==2);
        }
    }
    Reset();Records(1,7);startPointCount[1]=0;SpawnAiPlayers(mode.data(),"missing map colour");
    CHECK(created==0 && g_botTable.empty());
    CHECK(AiStartPoint(um,0,0)==nullptr && AiStartPoint(um,1,-1)==nullptr && AiStartPoint(um,1,12)==nullptr);

    SCENARIO("PvP playback keeps AI off native start points assigned to humans");
    Reset();
    Records(1, 3);
    humans[kRecordColour] = 1;
    SpawnAiPlayers(mode.data(), "respawn starts");
    CHECK(!g_botTable.empty());
    auto& first = g_botTable.front();
    CHECK(first.colour == 1 && first.startIndex == 1);
    CHECK(AssignedAiRespawnPoint(um, first, room.data(), 1, 0) == startPoints[1][1].data());
    CHECK(AssignedAiRespawnPoint(um, first, room.data(), 1, 1) == nullptr);
    CHECK(AssignedAiRespawnPoint(um, first, room.data(), 2, 0) == nullptr);
    startPointCount[1] = 1;
    CHECK(AssignedAiRespawnPoint(um, first, room.data(), 1, 0) == nullptr);

    SCENARIO("all five PvP modes freeze bots through waiting/countdown and release on the native player frame");
    const int nativeModes[] = {1, 3, 6, 9, 7};
    for (int i = 0; i < 5; ++i) {
        Spawn(i, nativeModes[i]);
        for (uint32_t phase : {0u, 1u, 2u, 2u}) {
            Put(service.data(), kServiceReadyState, phase);
            GameReady(service.data(), nullptr);
            CHECK(enabled == 0 && !g_aiEnabled && !units[0][0x326C] && !units[1][0x326C]);
        }
        SdgoPvpAiClientStartStatusV1 status{};
        status.size = sizeof(status); status.version = SDGO_PVP_AI_CLIENT_OBSERVER_VERSION;
        CHECK(SdgoPvpAiClientGetStartStatusV1(&status) == 1);
        CHECK(status.frozen_update_count == 4 && status.early_enabled_count == 0 && status.release_count == 0);
        // The original routine changes 2 -> 3 and releases the player inside this call.
        nativeReadyState = 3;
        GameReady(service.data(), nullptr);
        CHECK(nativeReadyCalls == 5 && localPlayer[kPlayerControlEnabled] && enabled == 2 && g_aiEnabled);
        CHECK(SdgoPvpAiClientGetStartStatusV1(&status) == 1);
        CHECK(status.release_count == 1 && status.release_ready_state == 3 && status.player_control_enabled == 1);
        CHECK(status.ai_enabled_count == 2 && status.early_enabled_count == 0);
        GameReady(service.data(), nullptr); CHECK(enabled == 2);
        // A subsequent battle resets the gate, even with reused mode/unit addresses.
        SpawnAiPlayers(mode.data(), "next battle");
        Put<uint32_t>(service.data(), kServiceReadyState, 2); nativeReadyState = -1;
        GameReady(service.data(), nullptr);
        CHECK(!g_aiEnabled && g_startStatus.release_count == 0);
    }
    CHECK(SdgoPvpAiClientGetStartStatusV1(nullptr) == 0);

    SCENARIO("all PvP TAB rosters refresh the cached human-only count and render real AI stats on both teams");
    for (int i = 0; i < 5; ++i) {
        Reset(i, nativeModes[i]); Records(1, 2);
        ais[kRecordTeam] = 1; ais[kRecordSize + kRecordTeam] = 2;
        Put<int32_t>(rosterPanel.data(), 0x150, 1);
        Put<float>(rosterPanel.data(), 0x48, -300.0f);
        SpawnAiPlayers(mode.data(), "native TAB");
        CHECK(Get<int32_t>(rosterPanel.data(), 0x150) == 3);
        CHECK(Get<float>(rosterPanel.data(), 0x170 + 12) == -300.0f);
        CHECK(Get<float>(rosterPanel.data(), 0x170 + 24) == -300.0f);
        rosterPanel[0x3C] = rosterPanel[0x3D] = 1; Put<uint32_t>(rosterPanel.data(), 0x38, 2);
        for (size_t j = 0; j < g_botTable.size(); ++j) {
            auto slot = slots[g_botTable[j].slot].data();
            Put<int32_t>(slot, 0x4C, 7 + static_cast<int>(j));
            Put<int32_t>(slot, 0x54, 2 + static_cast<int>(j));
            Put<int32_t>(slot, 0x58, 200 + static_cast<int>(j));
            ScoreboardRow(rosterPanel.data(), nullptr, slot, static_cast<int>(j + 1));
        }
        SdgoPvpAiClientScoreboardStatusV1 status{};
        status.size = sizeof(status); status.version = SDGO_PVP_AI_CLIENT_OBSERVER_VERSION;
        CHECK(SdgoPvpAiClientGetScoreboardStatusV1(&status) == 1);
        CHECK(status.native_row_count == 3 && status.original_row_count == 1 && status.roster_sync_count == 1);
        CHECK(status.panel_visible && status.panel_state == 2 && status.bot_count == 2 && rosterDraws == 2);
        CHECK(status.bots[0].team == 1 && status.bots[1].team == 2);
        CHECK(status.bots[0].kills == 7 && status.bots[1].assists == 3 && status.bots[1].points == 201);
        const uint32_t priorDraws = status.bots[0].render_count;
        Put<uint32_t>(slots[g_botTable[0].slot].data(), kSlotObjectId, 9000);
        ScoreboardRow(rosterPanel.data(), nullptr, slots[g_botTable[0].slot].data(), 1);
        CHECK(g_scoreboardStatus.bots[0].render_count == priorDraws);
    }
    CHECK(SdgoPvpAiClientGetScoreboardStatusV1(nullptr) == 0);

    SCENARIO("record and deck ranges reject partial records and impossible counts");
    Reset(); Records(1, 0);
    Put(room.data(), kRoomHumansEnd, humans.data() + kRecordSize + 1);
    CHECK(RecordCount(room.data(), kRoomHumansBegin, kRoomHumansEnd) == 0);
    Put(room.data(), kRoomHumansEnd, humans.data() + humans.size());
    CHECK(RecordCount(room.data(), kRoomHumansBegin, kRoomHumansEnd) == 12);
    Put(room.data(), kRoomHumansEnd, reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(humans.data()) + 13 * kRecordSize));
    CHECK(RecordCount(room.data(), kRoomHumansBegin, kRoomHumansEnd) == 0);
    Put(units[0].data(), kUnitDeckBegin, decks[0].data());
    Put(units[0].data(), kUnitDeckEnd, decks[0].data() + kUnitDeckEntry + 1);
    CHECK(DeckSize(units[0].data()) == 0);

    SCENARIO("identity mappings survive death but reject reused slots");
    Spawn(); auto bot = g_botTable.front();
    CHECK(ObjectIdFromPilot(um, nullptr, bot.pilotId) == bot.objectId);
    CHECK(IsPlayerObject(um, nullptr, bot.objectId));
    CHECK(PlayerSlot(um, nullptr, static_cast<int>(bot.objectId - 1)) == slots[bot.slot].data());
    CHECK(FindPlayer(um, nullptr, bot.objectId) == bot.unit);
    Put<uint32_t>(slots[bot.slot].data(), kSlotObjectId, 9);
    CHECK(BotByObject(um, bot.objectId) == nullptr);
    CHECK(ObjectIdFromPilot(um, nullptr, bot.pilotId) == 42 && originalLookups == 1);
    const int slotCalls = nativeSlotCalls;
    CHECK(PlayerSlot(um, nullptr, 9999) == g_scratchSlot);
    CHECK(nativeSlotCalls <= slotCalls + static_cast<int>(g_botTable.size()));
    SetSlotColour(um, nullptr, 9999, 2); CHECK(slotColourIndex == -1);

    SCENARIO("scoreboard includes registered AI on both teams but preserves the native NPC filter");
    Reset(); Records(1, 2);
    ais[kRecordTeam] = 1;
    ais[kRecordSize + kRecordTeam] = 2;
    SpawnAiPlayers(mode.data(), "scoreboard");
    CHECK(g_botTable.size() == 2);
    for (const Bot& scoreboardBot : g_botTable) {
        CHECK(InvokeScoreboardGate(scoreboardBot.unit, 1) == 1);
        CHECK(scoreboardFrameUnit == scoreboardBot.unit && scoreboardFrameEbp == scoreboardExpectedEbp);
        CHECK(scoreboardFrameEax == 0xA5A5A500 && scoreboardFrameEbx == 0x11223344);
        CHECK(scoreboardFrameEcx == 0x55667788 && scoreboardFrameEdx == 0x22334455);
        CHECK(scoreboardFrameEsi == 0x66778899 && scoreboardFrameEdi == 0x33445566);
        CHECK((scoreboardFrameFlags & 1) != 0);
    }
    Put<uint32_t>(units[10].data(), kUnitObjectId, 1011);
    CHECK(InvokeScoreboardGate(units[10].data(), 1) == 0);
    CHECK(scoreboardFrameEax == 0xA5A5A501 && scoreboardFrameUnit == units[10].data());
    CHECK(InvokeScoreboardGate(searchHumans[0].data(), 0) == 1);
    const Bot staleScoreboardBot = g_botTable[0];
    Put<uint32_t>(slots[staleScoreboardBot.slot].data(), kSlotObjectId, 9999);
    CHECK(InvokeScoreboardGate(staleScoreboardBot.unit, 1) == 0);

    SCENARIO("the separate native life-cache pass admits both AI teams and preserves the native filter ABI");
    Spawn(1, 3, 1, 2);
    Put<uint32_t>(hud.data(), 0x30, 3);
    std::array<uint8_t, 0x200> lifeData{};
    Put<int16_t>(lifeData.data(), 0x137, 500);
    for (const Bot& lifeParticipant : g_botTable) {
        Put(lifeParticipant.unit, kUnitData, lifeData.data());
        CHECK(InvokeLifeGate(lifeParticipant.unit, hud.data(), 1) == 1);
        CHECK(scoreboardFrameUnit == lifeParticipant.unit && scoreboardFrameEbp == scoreboardExpectedEbp);
        CHECK(scoreboardFrameEax == 0xA5A5A500 && scoreboardFrameEbx == reinterpret_cast<uint32_t>(hud.data()));
        CHECK(scoreboardFrameEsi == reinterpret_cast<uint32_t>(lifeParticipant.unit));
        CHECK(scoreboardFrameEcx == 0x55667788 && scoreboardFrameEdx == 0x22334455);
        CHECK(scoreboardFrameEdi == 0x33445566 && (scoreboardFrameFlags & 1));
    }
    Put<uint32_t>(units[10].data(), kUnitObjectId, 1011);
    CHECK(InvokeLifeGate(units[10].data(), hud.data(), 1) == 0);
    CHECK(scoreboardFrameEax == 0xA5A5A501);
    CHECK(InvokeLifeGate(searchHumans[0].data(), hud.data(), 0) == 1);
    auto lifeBot = g_botTable[0];
    StartEntry(0, lifeBot.pilotId, 1, {100});
    ReadStartDecks(packet.data());
    CHECK(ScoreboardLifeCost(lifeBot.unit, 500) == 455);
    CHECK(AiDeathCost(lifeBot.unit, 500) == 455);
    CHECK(ScoreboardLifeCost(units[10].data(), 606) == 606);
    CHECK(ScoreboardLifeCost(searchHumans[0].data(), 331) == 331);
    CHECK(InvokeLifeCostGate(lifeBot.unit, 500, 1000) == 455);
    CHECK(lifeCostNativePower == 1000 && lifeCostNativeDivisor == 455);
    CHECK(lifeCostFrameEax == 0xA5A5A5A5 && lifeCostFrameEcx == 0x55667788);
    CHECK(lifeCostFrameEdx == 0x22334455 && lifeCostFrameEdi == 1000 && (lifeCostFrameFlags & 1));
    CHECK(InvokeLifeCostGate(searchHumans[0].data(), 331, 669) == 331);

    SCENARIO("native life-cache calculation follows server power across deaths without a respawn refund");
    int priorLives = -1;
    for (const int power : {1000, 545, 90, 0}) {
        Put<int32_t>(slots[lifeBot.slot].data(), kSlotScore, power);
        Put<int32_t>(lifeBot.unit, 0x2F9C, 2); // native CNPC constructor's old, stale value
        if (InvokeLifeGate(lifeBot.unit, hud.data(), 1)) {
            const int divisor = InvokeLifeCostGate(lifeBot.unit, 500, power);
            // The unchanged native pass divides slot power by its cost and
            // rounds a remainder up before writing this display cache.
            Put<int32_t>(lifeBot.unit, 0x2F9C, power / divisor + (power % divisor != 0));
        }
        const int lives = Get<int32_t>(lifeBot.unit, 0x2F9C);
        CHECK(lives == (power == 1000 ? 3 : power == 545 ? 2 : power == 90 ? 1 : 0));
        CHECK(priorLives < 0 || lives < priorLives);
        priorLives = lives;
    }
    const int depleted = Get<int32_t>(slots[lifeBot.slot].data(), kSlotScore);
    SetSlotColour(um, nullptr, static_cast<int>(lifeBot.objectId - 1), 0);
    CHECK(Get<int32_t>(slots[lifeBot.slot].data(), kSlotScore) == depleted);
    Put<uint32_t>(slots[lifeBot.slot].data(), kSlotObjectId, 9999);
    CHECK(InvokeLifeGate(lifeBot.unit, hud.data(), 1) == 0);
    CHECK(ScoreboardLifeCost(lifeBot.unit, 500) == 500);

    SCENARIO("native life-cache branches keep deck and configured-life calculations and reject invalid divisors");
    Spawn(1, 3, 1, 1);
    auto freshLifeBot = g_botTable[0];
    Put<uint32_t>(hud.data(), 0x30, 3);
    Put(freshLifeBot.unit, kUnitData, lifeData.data());
    Put<int16_t>(lifeData.data(), 0x137, 0);
    CHECK(InvokeLifeGate(freshLifeBot.unit, hud.data(), 1) == 0);
    StartEntry(0, freshLifeBot.pilotId, 1, {100});
    ReadStartDecks(packet.data());
    CHECK(InvokeLifeGate(freshLifeBot.unit, hud.data(), 1) == 1);
    CHECK(InvokeLifeCostGate(freshLifeBot.unit, 0, 1000) == 455);
    for (uint32_t displayMode : {4u, 7u}) {
        Put<uint32_t>(hud.data(), 0x30, displayMode);
        CHECK(InvokeLifeGate(freshLifeBot.unit, hud.data(), 1) == 1);
    }
    Put<uint32_t>(hud.data(), 0x30, 3);
    Put<uint8_t*>(freshLifeBot.unit, kUnitData, nullptr);
    CHECK(InvokeLifeGate(freshLifeBot.unit, hud.data(), 1) == 0);
    Spawn(1, 3, 1, 1);
    CHECK(Get<int32_t>(slots[g_botTable[0].slot].data(), kSlotScore) == 1000);

    SCENARIO("Teleport relocation uses the native player path only for the exact local PvP AI");
    Spawn();
    CHECK(g_botTable.size() == 2);
    g_aiEnabled = true;
    std::array<uint8_t, 11> teleport{};
    Put<uint16_t>(teleport.data(), 0, kTeleportRelocationOpcode);
    Put<uint32_t>(teleport.data(), 2, 0);
    Put<uint32_t>(teleport.data(), 6, g_botTable[0].pilotId);
    teleport[10] = 4;
    Bot teleportBot = g_botTable[0];
    Put<int32_t>(teleportBot.unit, 0x38, 7777);
    SetLastError(0x1234);
    const int teleportResult = InvokeTeleportGate(teleportBot.unit, teleport.data(), 1);
    const DWORD teleportLastError = GetLastError();
    CHECK(teleportResult == 1);
    CHECK(teleportFrameUnit == teleportBot.unit && teleportFramePacket == teleport.data());
    CHECK(teleportFrameEbp == teleportExpectedEbp && teleportFrameEax == 0xA5A5A500);
    CHECK(teleportFrameEbx == 0x11223344 && teleportFrameEcx == 0x55667788);
    CHECK(teleportFrameEdx == 0x22334455 && teleportFrameEsi == 0x66778899);
    CHECK(teleportFrameEdi == reinterpret_cast<uint32_t>(teleportBot.unit));
    CHECK((teleportFrameFlags & 1) != 0 && Get<int32_t>(teleportBot.unit, 0x38) == 7777);
    CHECK((teleportFrameFlags & 0x400) != 0);
    CHECK(!memcmp(teleportBeforeFx, teleportAfterFx, sizeof(teleportBeforeFx)));
    CHECK(teleportLastError == 0x1234);

    // A native human result is left unchanged, while every incomplete or stale
    // PvP identity keeps the stock NPC branch.
    CHECK(InvokeTeleportGate(searchHumans[0].data(), teleport.data(), 0) == 1);
    units[0][kUnitRemote] = 1;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    units[0][kUnitRemote] = 0;
    units[0][kUnitLocalControl] = 0;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    units[0][kUnitLocalControl] = 1;
    units[0][kUnitMasterNpc] = 0;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    units[0][kUnitMasterNpc] = 1;
    g_botTable[0].generation = 0;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    g_botTable[0].generation = teleportBot.generation;
    g_botTable.erase(g_botTable.begin());
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    g_botTable.insert(g_botTable.begin(), teleportBot);
    Put<uint32_t>(slots[teleportBot.slot].data(), kSlotObjectId, 9999);
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    Put<uint32_t>(slots[teleportBot.slot].data(), kSlotObjectId, teleportBot.objectId);
    g_botMode = nullptr;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    g_botMode = mode.data();
    g_vtables[0] = nullptr;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    g_vtables[0] = vtable.data();
    g_aiEnabled = false;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    g_aiEnabled = true;
    Put<uint16_t>(teleport.data(), 0, 0x07D3);
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    Put<uint16_t>(teleport.data(), 0, kTeleportRelocationOpcode);
    Put<uint32_t>(teleport.data(), 2, 1);
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 1);
    Put<uint32_t>(teleport.data(), 6, g_botTable[1].pilotId);
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    Put<uint32_t>(teleport.data(), 6, teleportBot.pilotId);
    teleport[10] = kTeleportRelocationPointCount;
    CHECK(InvokeTeleportGate(teleportBot.unit, teleport.data(), 1) == 0);
    teleport[10] = 4;
    CHECK(Get<int32_t>(teleportBot.unit, 0x38) == 7777);

    SCENARIO("native search sees real human and AI ids through a scoped participant adapter");
    Spawn(0, 1, 2, 2); searchHumanLookup = true;
    auto searchSource = g_botTable[0].unit; auto searchAi = g_botTable[1].unit;
    Put<int>(searchSource, 0x20, 2); Put<int>(searchSource, 0x38, 100); Put<float>(searchSource, 0x40, 0);
    Put<int>(searchAi, 0x20, 1); Put<int>(searchAi, 0x38, 100); Put<float>(searchAi, 0x40, 200);
    Put<int>(searchAi, 0xEC4, 1);
    for (int i = 0; i < 2; ++i) {
        Put<uint32_t>(searchHumans[i].data(), 4, i + 1); Put<int>(searchHumans[i].data(), 0x20, 1);
        Put<int>(searchHumans[i].data(), 0x38, 100); Put<float>(searchHumans[i].data(), 0x40, 1000.0f - i * 300);
        Put<int>(searchHumans[i].data(), 0xEC4, 1);
    }
    g_lockTarget = reinterpret_cast<LockTargetFn>(&NativeLockSearch);
    CHECK(NativeLockSearch(nullptr, nullptr, g_botTable[0].objectId, 1, 0) == 1 && selectedSearchTarget == 2);
    CHECK(FindPlayer(um, nullptr, g_botTable[1].slot + 1) == nullptr);
    CHECK(FindObjectForSearch(um, nullptr, g_botTable[1].slot + 1) == nullptr);
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 1 && selectedSearchTarget == g_botTable[1].objectId);
    CHECK(seenSearchP2 == 1 && seenSearchP3 == 0 && g_targetSearchUm == nullptr);
    Put<int>(searchAi, 0xEC4, 0);
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 1 && selectedSearchTarget == 2);
    Put<int>(searchAi, 0xEC4, 1);
    Put<int>(searchAi, 0x38, 0);
    CHECK(LockTarget(g_botTable[0].objectId, 0, 2) == 1 && selectedSearchTarget == 2);
    CHECK(seenSearchP2 == 0 && seenSearchP3 == 2);
    Put<int>(searchHumans[1].data(), 0x38, 0);
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 1 && selectedSearchTarget == 1);
    Put<int>(searchSource, 0x20, 1); Put<int>(searchAi, 0x20, 2); Put<int>(searchAi, 0x38, 100);
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 1 && selectedSearchTarget == g_botTable[1].objectId);
    Put<int>(searchAi, 0x38, 0);
    Put<int>(searchHumans[0].data(), 0x20, 2); Put<int>(searchHumans[1].data(), 0x20, 2);
    Put<int>(searchHumans[1].data(), 0x38, 100);
    CHECK(NativeLockSearch(nullptr, nullptr, g_botTable[0].objectId, 1, 0) == 0);
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 1 && selectedSearchTarget == 2);
    Put<int>(searchHumans[1].data(), 0x38, 0);
    CHECK(LockTarget(g_botTable[0].objectId, 0, 2) == 1 && selectedSearchTarget == 1);
    CHECK(Get<int>(searchSource, 0x20) == 1 && g_targetSearchUm == nullptr);
    const Bot registeredSource = g_botTable[0];
    g_botTable.erase(g_botTable.begin());
    CHECK(LockTarget(registeredSource.objectId, 1, 0) == 0);
    CHECK(gateFrameFallback == 0x12345678 && g_targetSearchUm == nullptr);
    g_botTable.insert(g_botTable.begin(), registeredSource);
    Put<int>(searchHumans[0].data(), 0x20, 1); Put<int>(searchHumans[1].data(), 0x20, 1);
    Put<int>(searchAi, 0x38, 100);
    Put<uint32_t>(slots[g_botTable[1].slot].data(), kSlotObjectId, 9999);
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 0);
    CHECK(FindPlayer(um, nullptr, g_botTable[1].slot + 1) == nullptr);
    throwLockSearch = true;
    CHECK(LockTarget(g_botTable[0].objectId, 1, 0) == 0 && g_targetSearchUm == nullptr);

    SCENARIO("grid HUD gauge includes human and AI teams");
    const int expected[] = {0, 80, 80, 60, 80, 120, 160,160};
    for (int n = 1; n <= 7; ++n) {
        Reset(2, 6); Records(1, n); SetGridGauge(mode.data());
        CHECK(Get<int32_t>(mode.data(), kModeGridGauge) == expected[n]);
        CHECK(hudGauge == expected[n] && hudCalls == 1);
    }
    Reset(2, 6); Records(1, 1); Put<uint8_t*>(mode.data(), kModeInterface, nullptr);
    SetGridGauge(mode.data()); CHECK(Get<int32_t>(mode.data(), kModeGridGauge) == 80 && hudCalls == 0);

    SCENARIO("slot scores and tag divisor");
    for (int index : {1, 2, 4}) {
        Spawn(index, index == 4 ? 7 : 1); int score = Get<int32_t>(slots[1].data(), kSlotScore);
        CHECK(score == (index == 1 ? 1000 : index == 2 ? 1 : 400));
        if (index == 4) CHECK(Get<int32_t>(ais.data(), kRecordTagCost) == 4);
    }
    SCENARIO("tag score always has a positive divisor and cannot overflow");
    Reset(4, 7); Put(slots[0].data(), kSlotRecordCopy, ais.data());
    InitAiSlot(4, slots[0].data(), units[0].data());
    CHECK(Get<int32_t>(ais.data(), kRecordTagCost) > 0);
    CHECK(Get<int32_t>(slots[0].data(), kSlotScore) > 0);
    Put<int32_t>(ais.data(), kRecordTagCost, 0);
    Put(units[0].data(), kUnitNpcData, npcs[0].data());
    Put<int32_t>(npcs[0].data(), kNpcPoints, INT32_MAX);
    InitAiSlot(4, slots[0].data(), units[0].data());
    CHECK(Get<int32_t>(slots[0].data(), kSlotScore) == 1000);

    SCENARIO("tag match death and map hazard costs use real unit points and prevent early empty bars");
    {
        Spawn(4, 7);
        Bot& tagBot = g_botTable[0];
        tagBot.units = 4;
        tagBot.form = 0;
        std::array<uint8_t, 0x200> unitData{};
        Put(tagBot.unit, kUnitData, unitData.data());
        Put(slots[1].data(), kSlotRecordCopy, ais.data());
        // Deck = 2 + 2 + 3 + 3 = 10; stale npcData[+0xF1] == 4 must not over-deduct.
        Put<int32_t>(npcs[0].data(), kNpcPoints, 4);
        Put<int32_t>(ais.data(), kRecordTagCost, 10);
        Put<int32_t>(slots[1].data(), kSlotScore, 1000);

        unitData[0x139] = 2;
        CHECK(AiTagDeathCost(tagBot.unit, slots[1].data(), 400) == 200);
        CHECK(AiMapDeathCost(tagBot.unit, slots[1].data(), 4) == 200);

        // Simulated penultimate death never zeros the bar while next form remains.
        tagBot.form = 2;
        unitData[0x139] = 3;
        Put<int32_t>(slots[1].data(), kSlotScore, 250);
        CHECK(AiTagDeathCost(tagBot.unit, slots[1].data(), 400) == 249);

        // Final unit death clears any residual score cleanly.
        tagBot.form = 3;
        Put<int32_t>(slots[1].data(), kSlotScore, 300);
        CHECK(AiTagDeathCost(tagBot.unit, slots[1].data(), 100) == 300);

        // Partial <10-pt human deck (initial 700 = 5 + 2): 5pt first death deducts 500, not 710.
        Put<int32_t>(ais.data(), kRecordTagCost, 7);
        Put(slots[2].data(), kSlotRecordCopy, ais.data());
        Put<int32_t>(slots[2].data(), kSlotScore, 700);
        std::array<uint8_t, 0x1000> humanUnit{};
        std::array<uint8_t, 0x200> humanUnitData{};
        humanUnitData[0x139] = 5;
        Put(humanUnit.data(), kUnitData, humanUnitData.data());
        CHECK(AiTagDeathCost(humanUnit.data(), slots[2].data(), 710) == 500);
        CHECK(AiMapDeathCost(humanUnit.data(), slots[2].data(), 5) == 500);
    }

    SCENARIO("dead_unit_tag_cost at merge target avoids Death Match EB 2C clobber and passes scaled costs");
    {
        auto* code = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, 0x100, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        CHECK(code != nullptr);
        std::memset(code, 0x90, 0x100);
        // Exact GOnline.exe 0x004D92A9..0x004D92B2 (death match) and 0x004D92DE..0x004D92E4 (tag match).
        const uint8_t dmBytes[] = {0x8B, 0x10, 0x8B, 0x52, 0x24, 0x51, 0x8B, 0xC8, 0xEB, 0x2C};
        const uint8_t tagBytes[] = {0x50, 0x83, 0xC7, 0x48, 0x57, 0xFF, 0xD2};
        std::memcpy(code + 0x00, dmBytes, sizeof(dmBytes));
        std::memcpy(code + 0x35, tagBytes, sizeof(tagBytes));
        code[0x3C] = 0xC3; // return to Invoke* harness after call edx
        // Verify EB 2C lands at offset 0x36 (0x004D92DF), not 0x35 (0x004D92DE).
        CHECK(0x0A + static_cast<int>(static_cast<int8_t>(code[0x09])) == 0x36);

        void* dmTarget = code + 0x00;
        void* tagTarget = code + 0x36;
        CHECK(MH_CreateHook(dmTarget, reinterpret_cast<void*>(&DeathCostDetour),
                            &g_deathCostResume) == MH_OK);
        CHECK(MH_CreateHook(tagTarget, reinterpret_cast<void*>(&TagDeathCostDetour),
                            &g_tagDeathCostResume) == MH_OK);
        CHECK(MH_EnableHook(dmTarget) == MH_OK);
        CHECK(MH_EnableHook(tagTarget) == MH_OK);
        // Leading 1-byte `push eax` at 0x35 must remain untouched when hooking 0x36.
        CHECK(code[0x35] == 0x50);

        std::array<void*, 16> slotVtable{};
        slotVtable[9] = reinterpret_cast<void*>(&fixture::RecordSlotCost);
        void* slotVtablePtr = slotVtable.data();
        void* slotTarget = &slotVtablePtr;

        // 1. Death Match AI death via DM entry -> jmp 0x36 -> TagDeathCostDetour pass-through -> RecordSlotCost.
        Spawn(1, 2);
        const auto dmBot = g_botTable[0];
        packet.fill(0);
        StartEntry(0, dmBot.pilotId, 1, {100});
        ReadStartDecks(packet.data());
        g_startDecks[0].lifeCost[0] = 334;
        fixture::recordedSlotTarget = nullptr;
        fixture::recordedSlotField = nullptr;
        fixture::recordedSlotCost = -1;
        fixture::InvokeDeathMatchBranch(
            dmTarget, slotTarget, dmBot.unit, slots[0].data(), 100);
        CHECK(fixture::recordedSlotTarget == slotTarget);
        CHECK(fixture::recordedSlotField == slots[0].data() + 0x48);
        CHECK(fixture::recordedSlotCost == 334);
        CHECK(fixture::deadBranchAfterEbx == 0x13572468u);
        CHECK(fixture::deadBranchAfterEsi == reinterpret_cast<uintptr_t>(dmBot.unit));
        CHECK(fixture::deadBranchAfterEdi == reinterpret_cast<uintptr_t>(slots[0].data() + 0x48));

        // 2. Tag Match AI death via 0x35 (`push eax`) -> 0x36 TagDeathCostDetour -> scaled 200 -> RecordSlotCost.
        Spawn(4, 7);
        Bot& tagBot = g_botTable[0];
        tagBot.units = 4;
        tagBot.form = 0;
        std::array<uint8_t, 0x200> tagUnitData{};
        tagUnitData[0x139] = 2;
        Put(tagBot.unit, kUnitData, tagUnitData.data());
        Put(slots[1].data(), kSlotRecordCopy, ais.data());
        Put<int32_t>(ais.data(), kRecordTagCost, 10);
        Put<int32_t>(slots[1].data(), kSlotScore, 1000);
        fixture::recordedSlotTarget = nullptr;
        fixture::recordedSlotField = nullptr;
        fixture::recordedSlotCost = -1;
        fixture::InvokeTagMatchBranch(
            code + 0x35, slotTarget, slotVtable[9], tagBot.unit, slots[1].data(), 400);
        CHECK(fixture::recordedSlotTarget == slotTarget);
        CHECK(fixture::recordedSlotField == slots[1].data() + 0x48);
        CHECK(fixture::recordedSlotCost == 200);
        CHECK(fixture::deadBranchAfterEbx == 0x24681357u);
        CHECK(fixture::deadBranchAfterEsi == reinterpret_cast<uintptr_t>(tagBot.unit));
        CHECK(fixture::deadBranchAfterEdi == reinterpret_cast<uintptr_t>(slots[1].data() + 0x48));

        CHECK(MH_DisableHook(tagTarget) == MH_OK);
        CHECK(MH_DisableHook(dmTarget) == MH_OK);
        CHECK(MH_RemoveHook(tagTarget) == MH_OK);
        CHECK(MH_RemoveHook(dmTarget) == MH_OK);
        g_deathCostResume = nullptr;
        g_tagDeathCostResume = nullptr;
        CHECK(VirtualFree(code, 0, MEM_RELEASE) != 0);
    }

    SCENARIO("battle start packet replaces prior decks and catches unreadable input");
    Reset(); StartEntry(2, kAiPilotBit | 100, 3, {100, 101, 102}); ReadStartDecks(packet.data());
    const StartDeck* deck = FindStartDeck(kAiPilotBit | 100);
    CHECK(deck && deck->units == 3 && deck->npc[2] == 102 && deck->lifeCost[2] == 457);
    CHECK(!FindStartDeck(7)); packet.fill(0); ReadStartDecks(packet.data()); CHECK(!FindStartDeck(kAiPilotBit | 100));
    CHECK(!GuardedReadStartDecks(nullptr)); CHECK(!FindStartDeck(kAiPilotBit | 100));

    SCENARIO("read-only start-unit bridge validates Ace identity, generation, form, mode, NPC and maximum");
    Reset(0, 1);
    const uint32_t startAcePilot = kAiPilotBit |
        battle_ai::ace::kAcePilotBit |
        (static_cast<uint32_t>(battle_ai::Difficulty::Hard) << 28) | 77u;
    StartEntry(0, startAcePilot, 0, {100}, {16200});
    ReadStartDecks(packet.data());
    SdgoAiStartUnitV1 startUnit{
        sizeof(startUnit), SDGO_AI_START_UNIT_VERSION,
        startAcePilot, 100u, 0, 0, 0xaaaaaaaau, 0xbbbbbbbbu};
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 1);
    const uint32_t startGeneration = startUnit.generation;
    CHECK(startGeneration != 0 && startUnit.max_hp == 16200u &&
          startUnit.pilot_id == startAcePilot && startUnit.npc_id == 100u &&
          startUnit.form == 0 && startUnit.expected_generation == 0);
    startUnit.expected_generation = startGeneration;
    startUnit.generation = 0;
    startUnit.max_hp = 0;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 1 &&
          startUnit.generation == startGeneration && startUnit.max_hp == 16200u);
    startUnit.expected_generation = startGeneration + 1;
    startUnit.generation = 0x11111111u;
    startUnit.max_hp = 0x22222222u;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0 &&
          startUnit.generation == 0x11111111u && startUnit.max_hp == 0x22222222u);
    startUnit.expected_generation = 0;
    startUnit.npc_id = 101;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    startUnit.npc_id = 100;
    startUnit.form = 1;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    startUnit.form = 0;
    startUnit.pilot_id &= ~battle_ai::ace::kAcePilotBit;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    startUnit.pilot_id = startAcePilot | battle_ai::ace::kAceDifficultyMask;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    startUnit.pilot_id = startAcePilot;
    startUnit.size = sizeof(startUnit) - 1;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    startUnit.size = sizeof(startUnit);
    startUnit.version = SDGO_AI_START_UNIT_VERSION + 1;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    CHECK(SdgoMatchAiGetStartUnitV1(nullptr) == 0);

    Reset(0, 5);
    StartEntry(0, startAcePilot, 0, {100}, {16200});
    ReadStartDecks(packet.data());
    startUnit = {sizeof(startUnit), SDGO_AI_START_UNIT_VERSION,
        startAcePilot, 100u, 0, 0, 0, 0};
    CHECK(g_botMode == nullptr &&
          SdgoMatchAiGetStartUnitV1(&startUnit) == 1 &&
          startUnit.max_hp == 16200u);

    Reset(2, 6);
    StartEntry(0, startAcePilot, 0, {100}, {16200});
    ReadStartDecks(packet.data());
    startUnit = {sizeof(startUnit), SDGO_AI_START_UNIT_VERSION,
        startAcePilot, 100u, 0, 0, 0x33333333u, 0x44444444u};
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0 &&
          startUnit.generation == 0x33333333u &&
          startUnit.max_hp == 0x44444444u);

    Reset(4, 7);
    StartEntry(0, startAcePilot, 2, {100, 101}, {16200, 17000});
    ReadStartDecks(packet.data());
    startUnit = {sizeof(startUnit), SDGO_AI_START_UNIT_VERSION,
        startAcePilot, 101u, 1, 0, 0, 0};
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 1 &&
          startUnit.max_hp == 17000u);
    startUnit.form = 2;
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0);
    packet.fill(0);
    StartEntry(0, startAcePilot, 1, {100}, {0x80000000u});
    ReadStartDecks(packet.data());
    startUnit = {sizeof(startUnit), SDGO_AI_START_UNIT_VERSION,
        startAcePilot, 100u, 0, 0, 0x55555555u, 0x66666666u};
    CHECK(SdgoMatchAiGetStartUnitV1(&startUnit) == 0 &&
          startUnit.generation == 0x55555555u &&
          startUnit.max_hp == 0x66666666u);

    SCENARIO("ordinary-mode Ace health accepts the native zero-count active unit and seeds a fresh full actor");
    Reset(0, 1); Records(1, 1);
    const uint32_t aceHealthPilot = Get<uint32_t>(ais.data(), kRecordServerId) |
        battle_ai::ace::kAcePilotBit |
        (static_cast<uint32_t>(battle_ai::Difficulty::Hard) << 28);
    Put<uint32_t>(ais.data(), kRecordServerId, aceHealthPilot);
    createdCurrentHp = createdMaxHp = 13500;
    StartEntry(0, aceHealthPilot, 0, {100}, {16200});
    ReadStartDecks(packet.data());
    const uint32_t advertisedGeneration = FindStartDeck(aceHealthPilot)->generation;
    SpawnAiPlayers(mode.data(), "ace health");
    CHECK(g_botTable.size() == 1 &&
          g_botTable[0].startDeckGeneration == advertisedGeneration);
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 16200u);
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitCurrentHp) == 16200u);

    SCENARIO("native mode completion restores an Ace maximum reset after playback without healing");
    g_aiEnabled=true;
    g_classes[0].updateOriginal=reinterpret_cast<decltype(g_classes[0].updateOriginal)>(&LateNativeHealthReset);
    CHECK(ModeUpdate<0>(mode.data(),nullptr)==29);
    CHECK(Get<uint32_t>(g_botTable[0].unit,kUnitMaxHp)==16200u &&
          Get<uint32_t>(g_botTable[0].unit,kUnitCurrentHp)==4000u);
    CHECK(ModeUpdate<0>(mode.data(),nullptr)==29);
    CHECK(Get<uint32_t>(g_botTable[0].unit,kUnitMaxHp)==16200u &&
          Get<uint32_t>(g_botTable[0].unit,kUnitCurrentHp)==4000u);
    const auto healthBinding=g_botTable[0].startDeckGeneration;
    ++g_botTable[0].startDeckGeneration;
    CHECK(ModeUpdate<0>(mode.data(),nullptr)==29);
    CHECK(Get<uint32_t>(g_botTable[0].unit,kUnitMaxHp)==13500u);
    g_botTable[0].startDeckGeneration=healthBinding;

    SCENARIO("zero-count health remains fail-closed without a valid first block and in deck modes");
    Reset(0, 1); Records(1, 1); Put<uint32_t>(ais.data(), kRecordServerId, aceHealthPilot);
    createdCurrentHp = createdMaxHp = 13500;
    StartEntry(0, aceHealthPilot, 0, {100}, {0}); ReadStartDecks(packet.data());
    SpawnAiPlayers(mode.data(), "zero maximum ace health");
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 13500u);

    Reset(4, 7); Records(1, 1); Put<uint32_t>(ais.data(), kRecordServerId, aceHealthPilot);
    createdCurrentHp = createdMaxHp = 13500;
    StartEntry(0, aceHealthPilot, 0, {100}, {16200}); ReadStartDecks(packet.data());
    SpawnAiPlayers(mode.data(), "zero deck count ace health");
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 13500u);

    SCENARIO("Ace health preserves partial current HP and refuses non-Ace, stale, mismatched and invalid advertisements");
    Reset(); Records(1, 1);
    const uint32_t partialAcePilot = Get<uint32_t>(ais.data(), kRecordServerId) |
        battle_ai::ace::kAcePilotBit |
        (static_cast<uint32_t>(battle_ai::Difficulty::Hard) << 28);
    Put<uint32_t>(ais.data(), kRecordServerId, partialAcePilot);
    createdCurrentHp = 9000; createdMaxHp = 13500;
    StartEntry(0, partialAcePilot, 1, {100}, {16200}); ReadStartDecks(packet.data());
    SpawnAiPlayers(mode.data(), "partial ace health");
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 16200u);
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitCurrentHp) == 9000u);

    Reset(); Records(1, 1); createdCurrentHp = createdMaxHp = 13500;
    const uint32_t ordinaryPilot = Get<uint32_t>(ais.data(), kRecordServerId);
    StartEntry(0, ordinaryPilot, 1, {100}, {16200}); ReadStartDecks(packet.data());
    SpawnAiPlayers(mode.data(), "ordinary health");
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 13500u &&
          Get<uint32_t>(g_botTable[0].unit, kUnitCurrentHp) == 13500u);

    Reset(); Records(1, 1);
    const uint32_t rejectedAcePilot = Get<uint32_t>(ais.data(), kRecordServerId) |
        battle_ai::ace::kAcePilotBit |
        (static_cast<uint32_t>(battle_ai::Difficulty::Hard) << 28);
    Put<uint32_t>(ais.data(), kRecordServerId, rejectedAcePilot);
    createdCurrentHp = createdMaxHp = 13500;
    StartEntry(0, rejectedAcePilot, 1, {101}, {16200}); ReadStartDecks(packet.data());
    SpawnAiPlayers(mode.data(), "mismatched ace health");
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 13500u);
    Reset(); Records(1, 1); Put<uint32_t>(ais.data(), kRecordServerId, rejectedAcePilot);
    createdCurrentHp = createdMaxHp = 13500;
    StartEntry(0, rejectedAcePilot, 1, {100}, {0x80000000u}); ReadStartDecks(packet.data());
    SpawnAiPlayers(mode.data(), "invalid ace health");
    CHECK(Get<uint32_t>(g_botTable[0].unit, kUnitMaxHp) == 13500u);

    SCENARIO("Ace deck respawn applies the exact advertised form maximum without healing or compounding");
    Reset(4, 7); Records(1, 1);
    const uint32_t deckAcePilot = Get<uint32_t>(ais.data(), kRecordServerId) |
        battle_ai::ace::kAcePilotBit |
        (static_cast<uint32_t>(battle_ai::Difficulty::Hard) << 28);
    Put<uint32_t>(ais.data(), kRecordServerId, deckAcePilot);
    createdCurrentHp = createdMaxHp = 13500;
    StartEntry(0, deckAcePilot, 3, {100, 101, 102}, {16200, 16800, 17400});
    ReadStartDecks(packet.data()); SpawnAiPlayers(mode.data(), "ace deck health");
    auto& deckAce = g_botTable[0];
    Put<uint32_t>(deckAce.unit, kUnitCurrentHp, 5000u);
    Put<uint32_t>(deckAce.unit, kUnitMaxHp, 13500u);
    SetSlotColour(um, nullptr, static_cast<int>(deckAce.objectId - 1), 2);
    CHECK(PlaybackUnit(nullptr, nullptr, nullptr) == 17);
    CHECK(deckAce.form == 2 && Get<uint32_t>(deckAce.unit, kUnitMaxHp) == 17400u);
    CHECK(Get<uint32_t>(deckAce.unit, kUnitCurrentHp) == 5000u);
    Put<uint32_t>(deckAce.unit, kUnitCurrentHp, 4000u);
    Put<uint32_t>(deckAce.unit, kUnitMaxHp, 13500u);
    SetSlotColour(um, nullptr, static_cast<int>(deckAce.objectId - 1), 2);
    CHECK(PlaybackUnit(nullptr, nullptr, nullptr) == 17);
    CHECK(Get<uint32_t>(deckAce.unit, kUnitMaxHp) == 17400u &&
          Get<uint32_t>(deckAce.unit, kUnitCurrentHp) == 4000u);
    const uint32_t priorDeckGeneration = deckAce.startDeckGeneration;
    packet.fill(0);
    StartEntry(0, deckAcePilot, 3, {100, 101, 102}, {20000, 21000, 22000});
    ReadStartDecks(packet.data());
    CHECK(FindStartDeck(deckAcePilot)->generation != priorDeckGeneration);
    Put<uint32_t>(deckAce.unit, kUnitMaxHp, 13500u);
    deckAce.pendingInitialize = true;
    CHECK(PlaybackUnit(nullptr, nullptr, nullptr) == 17);
    CHECK(Get<uint32_t>(deckAce.unit, kUnitMaxHp) == 13500u);

    SCENARIO("deck respects declared unit count, not unused packet blocks");
    Spawn(4, 7, 1, 1); StartEntry(0, g_botTable[0].pilotId, 2, {100, 101, 102, 103}); ReadStartDecks(packet.data());
    BuildAiDeck(g_botTable[0], 100); CHECK(g_botTable[0].units == 2 && DeckSize(g_botTable[0].unit) == 2);

    SCENARIO("missing NPC does not compact server deck indices");
    Spawn(4, 7, 1, 1); StartEntry(0, g_botTable[0].pilotId, 3, {100, 99999, 102}); ReadStartDecks(packet.data());
    BuildAiDeck(g_botTable[0], 100); CHECK(g_botTable[0].units == 1 && DeckSize(g_botTable[0].unit) == 1);

    SCENARIO("failed native deck append does not invent metadata");
    Spawn(4, 7, 1, 1); StartEntry(0, g_botTable[0].pilotId, 2, {100, 101}); ReadStartDecks(packet.data());
    failAppend = true; BuildAiDeck(g_botTable[0], 100); CHECK(g_botTable[0].units == 1);

    SCENARIO("respawn sets NPC before native playback and switches deck afterwards");
    Spawn(4, 7, 1, 1); StartEntry(0, g_botTable[0].pilotId, 3, {100, 101, 102}); ReadStartDecks(packet.data());
    BuildAiDeck(g_botTable[0], 100);
    auto& b = g_botTable[0]; SetSlotColour(um, nullptr, static_cast<int>(b.objectId - 1), 2);
    CHECK(b.pendingForm == 2 && b.form == 0 && Get<uint32_t>(b.unit, kUnitNpcDataId) == 102);
    CHECK(slotColourIndex == b.slot && slotColourValue == 2);
    CHECK(PlaybackUnit(nullptr, nullptr, nullptr) == 17 && originalPlayback == 1);
    CHECK(b.form == 2 && b.pendingForm == -1 && switchCalls == 1 && switchedForm == 2);
    CHECK(AiDeathCost(b.unit, 606) == 457);
    GuardedSwitchDecks(); CHECK(switchCalls == 1);
    SetSlotColour(um, nullptr, static_cast<int>(b.objectId - 1), 4); CHECK(b.pendingForm == -1);
    Put<uint8_t*>(service.data(), kServiceMode, nullptr); CHECK(AiDeathCost(b.unit, 606) == 606);

    SCENARIO("map death admission belongs to the registered local PvP bot controller");
    Spawn(1, 3);
    g_aiEnabled = true;
    std::array<uint8_t, 0x230> fallMovement{};
    auto& falling = g_botTable[0];
    Put(fallMovement.data(), kMovementOwner, falling.unit);
    Put(falling.unit, kUnitMovementController, fallMovement.data());
    CHECK(OwnsMapDeathActor(fallMovement.data()) == 1);
    void* zoneTable[] = {nullptr, reinterpret_cast<void*>(&FallZoneType)};
    void** zone = zoneTable;
    void* sceneTable[6]{};
    sceneTable[5] = reinterpret_cast<void*>(&FallZoneSceneType);
    std::array<uint8_t, 0xD4> zoneScene{};
    using battle_ai::native::Aabb;
    Put(zoneScene.data(), 0, static_cast<void**>(sceneTable));
    Put(zoneScene.data(), battle_ai::native::detail::kSceneBackPointer, &zone);
    Put(zoneScene.data(), battle_ai::native::detail::kSceneAabb, Aabb{{0, 0, 0}, {50, 50, 50}});
    CHECK(IsDeathZone(zoneScene.data(), Aabb{{10, 10, 10}, {20, 20, 20}}));
    CHECK(!IsDeathZone(zoneScene.data(), Aabb{{51, 10, 10}, {60, 20, 20}}));
    CHECK(!IsDeathZone(nullptr, Aabb{}));
    std::array<uint8_t, 0x60> fallHurt{};
    std::array<uint8_t, 0x20> activeDocument{};
    uint8_t* document = activeDocument.data();
    uint8_t* fallScenes[] = {zoneScene.data()};
    g_npcCollisionScenes = fallScenes;
    g_mapDeathDocument = &document;
    g_movementState = reinterpret_cast<NativeStateFn>(&FallMovementState);
    g_mapDeathQueueState = reinterpret_cast<QueueStateFn>(&RecordQueuedFallState);
    Put(falling.unit, kUnitHurtController, fallHurt.data());
    Put<int32_t>(falling.unit, kUnitCurrentHp, 100);
    const Aabb fallingBounds{{10, 10, 10}, {20, 20, 20}};
    activeDocument[0x11] = 1;
    CheckNpcDeathZones(falling.unit, &fallingBounds, 1);
    CHECK(Get<uint8_t*>(fallMovement.data(), 8) == nullptr);
    activeDocument[0x11] = 0;
    CheckNpcDeathZones(falling.unit, &fallingBounds, 1);
    CHECK(Get<uint8_t*>(fallMovement.data(), 8) == fallMovement.data() + kMapDeathState);
    CHECK(Get<uint8_t*>(fallHurt.data(), 8) == fallHurt.data() + 0x20);
    observer = true;
    CHECK(OwnsMapDeathActor(fallMovement.data()) == 1);
    falling.unit[kUnitRemote] = 1;
    CHECK(OwnsMapDeathActor(fallMovement.data()) == 0);
    Put<uint8_t*>(fallMovement.data(), 8, nullptr);
    CheckNpcDeathZones(falling.unit, &fallingBounds, 1);
    CHECK(Get<uint8_t*>(fallMovement.data(), 8) == nullptr);
    falling.unit[kUnitRemote] = 0;
    humans[kRecordMaster] = 0;
    CHECK(OwnsMapDeathActor(fallMovement.data()) == 0);
    humans[kRecordMaster] = 1;
    Put<uint32_t>(falling.unit, kUnitServerId, falling.pilotId + 1);
    CHECK(OwnsMapDeathActor(fallMovement.data()) == 0);
    g_npcCollisionScenes = nullptr;
    g_mapDeathDocument = nullptr;
    g_mapDeathQueueState = nullptr;
    g_movementState = nullptr;

    SCENARIO("confirmed playback restores terminal control for a newly live retained bot");
    Spawn(1, 3);
    auto& revived = g_botTable[0];
    Put<uint16_t>(revived.unit, 0x1C, 0x0100);
    Put<uint32_t>(revived.unit, kUnitCurrentHp, 12000);
    Put<uint32_t>(revived.unit, kUnitControlWord, 6);
    Put(revived.unit, kUnitMovementController, fallMovement.data());
    Put(fallMovement.data(), kMovementOwner, revived.unit);
    fallMovement[kMapDeathRequested] = 1;
    PlaybackUnit(nullptr, nullptr, nullptr);
    CHECK(Get<uint32_t>(revived.unit, kUnitControlWord) == 6);
    CHECK(fallMovement[kMapDeathRequested] == 1);
    const auto lifeBefore = revived.generation;
    SetSlotColour(um, nullptr, static_cast<int>(revived.objectId - 1), 0);
    PlaybackUnit(nullptr, nullptr, nullptr);
    CHECK(Get<uint32_t>(revived.unit, kUnitControlWord) == 1 && revived.generation != lifeBefore);
    CHECK(Get<uint32_t>(revived.unit, kUnitCurrentHp) == 12000);
    CHECK(fallMovement[kMapDeathRequested] == 0);
    Put<uint32_t>(revived.unit, kUnitControlWord, 4);
    SetSlotColour(um, nullptr, static_cast<int>(revived.objectId - 1), 0);
    PlaybackUnit(nullptr, nullptr, nullptr);
    CHECK(Get<uint32_t>(revived.unit, kUnitControlWord) == 4);

    SCENARIO("UDP temporarily hides bots; solo NAT exception is scoped");
    Spawn(); std::vector<uint8_t> wait(0xA00 + 12 * kWaitRoomSlotStride);
    Put<uint32_t>(wait.data(), kWaitRoomSlots, 7);
    Put<uint32_t>(wait.data(), kWaitRoomSlots + kWaitRoomSlotStride, kAiPilotBit | 100);
    UdpSetup(wait.data(), nullptr); CHECK(udpCalls == 1);
    CHECK(Get<uint32_t>(wait.data(), kWaitRoomSlots + kWaitRoomSlotStride) == (kAiPilotBit | 100));
    throwUdp = true; CHECK(!CallUdp(wait.data()));
    CHECK(Get<uint32_t>(wait.data(), kWaitRoomSlots + kWaitRoomSlotStride) == (kAiPilotBit | 100));
    NatCheck(service.data(), nullptr); CHECK(natCalls == 0);
    g_soloAiMode = nullptr; NatCheck(service.data(), nullptr); CHECK(natCalls == 1);

    SCENARIO("dead-view linked list remains valid and duplicate-free");
    Spawn(); ListNode head{nullptr, nullptr, nullptr}; head.next = head.prev = &head; UnitList list{&head, 0};
    AddAiToDeadView(&list); CHECK(list.size == 2);
    CHECK(head.next->prev == &head && head.prev->next == &head && head.next->next == head.prev);
    AddAiToDeadView(&list); CHECK(list.size == 2);
    Reset(); Records(1, 2); SpawnAiPlayers(mode.data(), "list"); allocationBudget = 1;
    head.next = head.prev = &head; list = {&head, 0}; AddAiToDeadView(&list);
    CHECK(list.size == 1 && head.next == head.prev && head.next->next == &head);

    SCENARIO("camera yaw, height, clamping, easing and restoring actual unit aim");
    Spawn(); auto u = units[0].data();
    Put<uint32_t>(u, kUnitLockTarget, 1002); Put<float>(u, kUnitAimYaw, 2); Put<float>(u, kUnitAimPitch, 0.4f);
    Put<float>(nodes[1].data(), kNodePosition, 10); Put(camera.data(), kCameraTarget, u);
    TrackingUpdate(camera.data(), nullptr); CHECK(Near(seenYaw, kPi * 0.5f) && Near(seenPitch, 0));
    CHECK(Near(Get<float>(u, kUnitAimYaw), 2) && Near(Get<float>(u, kUnitAimPitch), 0.4f));
    Put<float>(nodes[1].data(), kNodePosition + 4, 10000); g_cameraAim = {};
    TrackingUpdate(camera.data(), nullptr); CHECK(Near(seenPitch, -0.87f));
    throwCamera = true; CHECK(!CallCamera()); CHECK(Near(Get<float>(u, kUnitAimYaw), 2) && Near(Get<float>(u, kUnitAimPitch), 0.4f));
    CHECK(Near(AngleDelta(-3.0f, 3.0f), 2 * kPi - 6.0f));
    CHECK(Near(AngleDelta(3.0f, -3.0f), 6.0f - 2 * kPi));
    CHECK(std::isfinite(AngleDelta(std::numeric_limits<float>::quiet_NaN(), 0)));
    CHECK(AngleDelta(std::numeric_limits<float>::infinity(), 0) == 0);
    CHECK(std::fabs(AngleDelta(100000000.0f, 0)) <= kPi);
    CHECK(std::fabs(AngleDelta(std::numeric_limits<float>::max(), -std::numeric_limits<float>::max())) <= kPi);
    SCENARIO("room rejection observation reads only the native header and preserves dispatch ownership");
    g_originalServicePacket = reinterpret_cast<PacketDispatchFn>(&Inbound);
    InterlockedExchange(&g_createReplyVersion, 0); InterlockedExchange(&g_createReplySequence, 0);
    SYSTEM_INFO system{}; GetSystemInfo(&system);
    const size_t page = system.dwPageSize;
    inboundAllocation = VirtualAlloc(nullptr, page * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(inboundAllocation != nullptr);
    DWORD previousProtection = 0;
    CHECK(VirtualProtect(static_cast<uint8_t*>(inboundAllocation) + page, page, PAGE_NOACCESS, &previousProtection) != 0);
    uint8_t* rejection = static_cast<uint8_t*>(inboundAllocation) + page - 8;
    Put<uint16_t>(rejection, 6, 0x0BC2);
    CHECK(ServicePacket(nullptr, nullptr, 0, 0, 0, 0x0A0A, rejection) == 73);
    CHECK(sequenceInsideInbound == 0 && g_createReplySequence == 1);
    CHECK((static_cast<uint32_t>(g_createReplyDetails) >> 16) == 0x0BC2 && g_createReplyRoom == 0);
    inboundAllocation = VirtualAlloc(nullptr, page * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(inboundAllocation != nullptr);
    CHECK(VirtualProtect(static_cast<uint8_t*>(inboundAllocation) + page, page, PAGE_NOACCESS, &previousProtection) != 0);
    uint8_t* accepted = static_cast<uint8_t*>(inboundAllocation) + page - 10;
    Put<uint32_t>(accepted, 6, 37);
    CHECK(ServicePacket(nullptr, nullptr, 0, 0, 0, 0x0918, accepted) == 73);
    CHECK(sequenceInsideInbound == 1 && g_createReplySequence == 2 && g_createReplyRoom == 37);
    CHECK(static_cast<uint32_t>(g_createReplyDetails) == 0x0918);
    CHECK(ServicePacket(nullptr, nullptr, 0, 0, 0, 0x1234, nullptr) == 73);
    CHECK(g_createReplySequence == 2);
    Bot& mapBot = g_botTable[0];
    SCENARIO("forced-pad V2 retains the exact selected-pad payload through ACK and invalidates it on generation change");
    CHECK(sizeof(SdgoPvpAiClientForcedPadBotStatusV2) == 76);
    CHECK(sizeof(SdgoPvpAiClientForcedPadStatusV2) == 936);
    ForcedPadState& padState = mapBot.forcedPad;
    padState.generation = mapBot.generation;
    padState.outstandingGeneration = mapBot.generation;
    InterlockedExchange(&padState.outstanding, 1);
    InterlockedIncrement(&padState.requestVersion);
    padState.request = {};
    padState.request.opcode =
        battle_ai::native::kForceMoveRequestOpcode;
    padState.request.routeId = 0;
    padState.request.pilotId = mapBot.pilotId;
    padState.request.speed = 37.5f;
    padState.request.durationUpdates = 44.0f;
    padState.request.direction = {0.25f, -0.5f, 1.0f};
    padState.requestTick = 12345;
    padState.padObjectId = 0x778899u;
    padState.requestCount = 9;
    padState.requestSequence = 9;
    InterlockedIncrement(&padState.requestVersion);
    padState.noticeCount = 8;
    CHECK(ClearForcedPadOutstanding(
        mapBot, ForcedPadClearReason::Notice));
    SdgoPvpAiClientForcedPadStatusV2 padV2{
        sizeof(padV2),
        SDGO_PVP_AI_CLIENT_FORCED_PAD_STATUS_V2_VERSION};
    CHECK(SdgoPvpAiClientGetForcedPadStatusV2(&padV2) == 1);
    CHECK(padV2.bot_count != 0 &&
          padV2.bots[0].pilot_id == mapBot.pilotId &&
          padV2.bots[0].generation == mapBot.generation &&
          padV2.bots[0].request_count == 9 &&
          padV2.bots[0].notice_count == 8 &&
          padV2.bots[0].outstanding == 0 &&
          padV2.bots[0].payload_valid == 1 &&
          padV2.bots[0].pad_object_valid == 1 &&
          padV2.bots[0].pad_object_id == 0x778899u &&
          padV2.bots[0].request_pilot_id == mapBot.pilotId &&
          Near(padV2.bots[0].speed, 37.5f) &&
          Near(padV2.bots[0].duration_updates, 44.0f) &&
          Near(padV2.bots[0].direction_x, 0.25f) &&
          Near(padV2.bots[0].direction_y, -0.5f) &&
          Near(padV2.bots[0].direction_z, 1.0f));
    SCENARIO("mission forced-pad V2 uses the same exact payload contract and keeps the mode-object gate");
    CHECK(sizeof(SdgoMissionAiClientForcedPadBotStatusV2) == 76);
    CHECK(sizeof(SdgoMissionAiClientForcedPadStatusV2) == 936);
    g_missionPadBots.clear();
    g_missionPadBots.push_back(mapBot);
    g_missionPadMode = mode.data();
    SdgoMissionAiClientForcedPadStatusV2 missionPadV2{
        sizeof(missionPadV2),
        SDGO_MISSION_AI_CLIENT_FORCED_PAD_STATUS_V2_VERSION};
    CHECK(SdgoMissionAiClientGetForcedPadStatusV2(&missionPadV2) == 1);
    CHECK(missionPadV2.mode_object ==
              static_cast<uint32_t>(
                  reinterpret_cast<uintptr_t>(mode.data())) &&
          missionPadV2.bot_count == 1 &&
          missionPadV2.bots[0].pilot_id == mapBot.pilotId &&
          missionPadV2.bots[0].generation == mapBot.generation &&
          missionPadV2.bots[0].request_count == 9 &&
          missionPadV2.bots[0].notice_count == 8 &&
          missionPadV2.bots[0].outstanding == 0 &&
          missionPadV2.bots[0].payload_valid == 1 &&
          missionPadV2.bots[0].pad_object_valid == 1 &&
          missionPadV2.bots[0].pad_object_id == 0x778899u &&
          missionPadV2.bots[0].request_pilot_id == mapBot.pilotId &&
          Near(missionPadV2.bots[0].speed, 37.5f) &&
          Near(missionPadV2.bots[0].duration_updates, 44.0f) &&
          Near(missionPadV2.bots[0].direction_x, 0.25f) &&
          Near(missionPadV2.bots[0].direction_y, -0.5f) &&
          Near(missionPadV2.bots[0].direction_z, 1.0f));
    ++g_missionPadBots[0].generation;
    ResetForcedPadGeneration(g_missionPadBots[0]);
    missionPadV2 = {
        sizeof(missionPadV2),
        SDGO_MISSION_AI_CLIENT_FORCED_PAD_STATUS_V2_VERSION};
    CHECK(SdgoMissionAiClientGetForcedPadStatusV2(&missionPadV2) == 1 &&
          missionPadV2.bots[0].payload_valid == 0 &&
          missionPadV2.bots[0].pad_object_valid == 0);
    CHECK(SdgoMissionAiClientGetForcedPadStatusV2(nullptr) == 0);
    missionPadV2.size = sizeof(missionPadV2) - 1;
    CHECK(SdgoMissionAiClientGetForcedPadStatusV2(&missionPadV2) == 0);
    missionPadV2.size = sizeof(missionPadV2);
    missionPadV2.version =
        SDGO_MISSION_AI_CLIENT_FORCED_PAD_STATUS_V2_VERSION + 1;
    CHECK(SdgoMissionAiClientGetForcedPadStatusV2(&missionPadV2) == 0);
    g_missionPadBots.clear();
    g_missionPadMode = nullptr;
    ++mapBot.generation;
    ResetForcedPadGeneration(mapBot);
    padV2 = {
        sizeof(padV2),
        SDGO_PVP_AI_CLIENT_FORCED_PAD_STATUS_V2_VERSION};
    CHECK(SdgoPvpAiClientGetForcedPadStatusV2(&padV2) == 1 &&
          padV2.bots[0].payload_valid == 0 &&
          padV2.bots[0].pad_object_valid == 0);
    CHECK(SdgoPvpAiClientGetForcedPadStatusV2(nullptr) == 0);
    padV2.size = sizeof(padV2) - 1;
    CHECK(SdgoPvpAiClientGetForcedPadStatusV2(&padV2) == 0);
    padV2.size = sizeof(padV2);
    padV2.version =
        SDGO_PVP_AI_CLIENT_FORCED_PAD_STATUS_V2_VERSION + 1;
    CHECK(SdgoPvpAiClientGetForcedPadStatusV2(&padV2) == 0);
    SCENARIO("Lua observation survives missing battle objects and preserves the published room ABI");
    CHECK(sizeof(SdgoPvpAiClientSnapshotV1) == 1280);
    CHECK(sizeof(SdgoPvpAiClientLuaStatusV1) == 20);
    auto savedApp = g_gameApp;
    g_gameApp = nullptr;
    InterlockedExchange(&g_receivedBattleStartCount, 37);
    InterlockedExchange(&g_luaErrors, 4);
    InterlockedExchange(&g_luaErrorObserverAvailable, 1);
    SdgoPvpAiClientLuaStatusV1 lua{sizeof(lua), SDGO_PVP_AI_CLIENT_OBSERVER_VERSION, 0, 0, 0};
    CHECK(SdgoPvpAiClientGetLuaStatusV1(&lua) == 1);
    CHECK(lua.battle_start_sequence == 37 && lua.error_count == 4 && lua.observer_available == 1);
    InterlockedExchange(&g_luaErrors, 0);
    CHECK(SdgoPvpAiClientGetLuaStatusV1(&lua) == 1 && lua.error_count == 0);
    auto savedLuaError = g_originalLuaOnError;
    const bool savedDiagnostics = g_logDiagnostics;
    g_originalLuaOnError = +[](lua_State*) -> int { return 73; };
    g_logDiagnostics = false;
    for (unsigned i = 0; i < 47; ++i)
        CHECK(LuaOnError(nullptr) == 73);
    CHECK(SdgoPvpAiClientGetLuaStatusV1(&lua) == 1 && lua.error_count == 47);
    g_originalLuaOnError = savedLuaError;
    g_logDiagnostics = savedDiagnostics;
    InterlockedExchange(&g_luaErrorObserverAvailable, 0);
    CHECK(SdgoPvpAiClientGetLuaStatusV1(&lua) == 1 && lua.observer_available == 0);
    CHECK(SdgoPvpAiClientGetLuaStatusV1(nullptr) == 0);
    lua.size = sizeof(lua) - 1;
    CHECK(SdgoPvpAiClientGetLuaStatusV1(&lua) == 0);
    lua.size = sizeof(lua); lua.version = SDGO_PVP_AI_CLIENT_OBSERVER_VERSION + 1;
    CHECK(SdgoPvpAiClientGetLuaStatusV1(&lua) == 0);
    g_gameApp = savedApp;

    SCENARIO("battle-start mode observation rejects an unreadable transition pointer without an access violation");
    auto modeApp=g_gameApp;g_gameApp=&App;
    Put(app.data(),kAppGameMain,service.data());Put(service.data(),kServiceMode,mode.data());
    Put(mode.data(),kModeRoom,room.data());Put(room.data(),kModeRoomMode,uint16_t(3));
    CHECK(ReadReceivedBattleMode()==3);
    Put(service.data(),kServiceMode,reinterpret_cast<uint8_t*>(1));
    transitionAccessViolations=0;auto exceptionObserver=AddVectoredExceptionHandler(1,&CountTransitionAccessViolation);
    CHECK(exceptionObserver!=nullptr);
    CHECK(ReadReceivedBattleMode()==0&&transitionAccessViolations==0);
    CHECK(RemoveVectoredExceptionHandler(exceptionObserver)!=0);
    Put(service.data(),kServiceMode,mode.data());g_gameApp=modeApp;
    CHECK(MH_DisableHook(reinterpret_cast<void*>(&NativeTeamOnlyGate)) == MH_OK);
    CHECK(MH_Uninitialize() == MH_OK);
    for (void* p : allocations) std::free(p); allocations.clear();
    return ai_test::Finish();
}
