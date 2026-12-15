#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "mission_cutscene_fix requires x86 Win32 ABI");

using DemoEndFn = void(__thiscall*)(void*);
using SetInputLockFn = void(__thiscall*)(void*, std::uint8_t);
using PlayControlFn = void(__thiscall*)(void*);
using IsObserverFn = std::uint8_t(__thiscall*)(void*);
using AddPlayerFn = void(__thiscall*)(void*, void*, std::uint8_t, std::uint32_t);
using PhaseHideFn = void(__thiscall*)(void*, std::uint32_t);
using FindObjectFn = void*(__thiscall*)(void*, std::uint32_t);
using AddPlayerPostFn = void(__cdecl*)(void* doc, void* player, int isLocal, std::uint32_t id);
using PhaseHidePostFn = void(__cdecl*)(void* mode, std::uint32_t objectId);

constexpr std::size_t kModeDemoActiveOffset = 0x104;
constexpr std::size_t kDocPlayerListHeadOffset = 0x48;
constexpr std::size_t kDocPlayerListCountOffset = 0x4C;
constexpr std::size_t kDocLocalPlayerOffset = 0x88;
constexpr std::size_t kListNodeNextOffset = 0x00;
constexpr std::size_t kListNodeValueOffset = 0x08;
constexpr std::uint32_t kMaxPlayerListWalk = 4096u;

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
void** g_unitManager = nullptr;
DemoEndFn g_originalDemoEnd = nullptr;
SetInputLockFn g_setInputLock = nullptr;
PlayControlFn g_playControl = nullptr;
IsObserverFn g_isObserver = nullptr;
AddPlayerFn g_originalAddPlayer = nullptr;
PhaseHideFn g_originalPhaseHide = nullptr;
FindObjectFn g_findObject = nullptr;
volatile LONG g_demoUnlocks = 0;
volatile LONG g_duplicatePlayersSkipped = 0;
volatile LONG g_nullPhaseHidesSkipped = 0;
constexpr LONG kMaxBrokerListeners = 8;
AddPlayerPostFn g_addPlayerListeners[kMaxBrokerListeners] = {};
volatile LONG g_addPlayerListenerCount = 0;
PhaseHidePostFn g_phaseHideListeners[kMaxBrokerListeners] = {};
volatile LONG g_phaseHideListenerCount = 0;
SRWLOCK g_brokerListenerLock = SRWLOCK_INIT;

template <class T>
T Read(const void* pointer, std::size_t offset = 0)
{
    T value{};
    std::memcpy(&value, static_cast<const std::uint8_t*>(pointer) + offset, sizeof(value));
    return value;
}

template <class T>
void Write(void* pointer, std::size_t offset, T value)
{
    std::memcpy(static_cast<std::uint8_t*>(pointer) + offset, &value, sizeof(value));
}

bool TryUnlockLocalPlayerAfterDemo()
{
    __try {
        void* doc = g_unitManager ? *g_unitManager : nullptr;
        if (!doc || !g_isObserver || !g_setInputLock || !g_playControl)
            return false;
        if (g_isObserver(doc) != 0)
            return false;
        void* localPlayer = Read<void*>(doc, kDocLocalPlayerOffset);
        if (!localPlayer)
            return false;
        g_setInputLock(localPlayer, 0);
        g_playControl(localPlayer);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall HookDemoEnd(void* self, void*)
{
    bool wasActive = false;
    if (self) {
        __try {
            wasActive = Read<std::uint8_t>(self, kModeDemoActiveOffset) != 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            wasActive = false;
        }
    }
    g_originalDemoEnd(self);
    if (!self || !wasActive)
        return;

    const DWORD error = GetLastError();
    bool ended = false;
    __try {
        ended = Read<std::uint8_t>(self, kModeDemoActiveOffset) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ended = false;
    }
    if (ended && TryUnlockLocalPlayerAfterDemo()) {
        const LONG count = InterlockedIncrement(&g_demoUnlocks);
        if (count <= 8 && g_api && g_api->Log) {
            g_api->Log(
                g_mod, SDGO_LOG_INFO,
                "restored local player input lock and control after natural mission DemoEnd; count=%ld",
                count);
        }
    }
    SetLastError(error);
}

bool PlayerListContains(const void* doc, const void* player)
{
    if (!doc || !player)
        return false;
    __try {
        const void* sentinel = Read<const void*>(doc, kDocPlayerListHeadOffset);
        const std::uint32_t declared = Read<std::uint32_t>(doc, kDocPlayerListCountOffset);
        if (!sentinel || declared == 0)
            return false;
        const std::uint32_t limit =
            declared < kMaxPlayerListWalk ? declared : kMaxPlayerListWalk;
        const void* node = Read<const void*>(sentinel, kListNodeNextOffset);
        for (std::uint32_t step = 0; node && node != sentinel && step < limit; ++step) {
            if (Read<const void*>(node, kListNodeValueOffset) == player)
                return true;
            node = Read<const void*>(node, kListNodeNextOffset);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall HookAddPlayer(
    void* doc, void*, void* player, std::uint8_t isLocal, std::uint32_t id)
{
    const DWORD error = GetLastError();
    if (doc && player && PlayerListContains(doc, player)) {
        if (isLocal != 0) {
            __try {
                Write<void*>(doc, kDocLocalPlayerOffset, player);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
        const LONG count = InterlockedIncrement(&g_duplicatePlayersSkipped);
        if (count <= 8 && g_api && g_api->Log) {
            g_api->Log(
                g_mod, SDGO_LOG_WARN,
                "prevented duplicate m_lsPlayer insertion for object %p (id=%u); count=%ld",
                player, static_cast<unsigned>(id), count);
        }
        SetLastError(error);
        return;
    }
    SetLastError(error);
    g_originalAddPlayer(doc, player, isLocal, id);
    LONG listenerCount = InterlockedCompareExchange(&g_addPlayerListenerCount, 0, 0);
    if (listenerCount > kMaxBrokerListeners) listenerCount = kMaxBrokerListeners;
    for (LONG i = 0; i < listenerCount; ++i) {
        if (auto listener = g_addPlayerListeners[i])
            listener(doc, player, static_cast<int>(isLocal), id);
    }
}

bool ObjectExists(std::uint32_t id)
{
    __try {
        void* doc = g_unitManager ? *g_unitManager : nullptr;
        return doc && g_findObject && g_findObject(doc, id) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

void __fastcall HookPhaseHide(void* self, void*, std::uint32_t id)
{
    const DWORD error = GetLastError();
    if (!ObjectExists(id)) {
        const LONG count = InterlockedIncrement(&g_nullPhaseHidesSkipped);
        if (count <= 8 && g_api && g_api->Log) {
            g_api->Log(
                g_mod, SDGO_LOG_WARN,
                "skipped phase_hide for absent object id=%u to prevent null m_vecHiddenObj entry; count=%ld",
                static_cast<unsigned>(id), count);
        }
        SetLastError(error);
        return;
    }
    SetLastError(error);
    g_originalPhaseHide(self, id);
    LONG listenerCount = InterlockedCompareExchange(&g_phaseHideListenerCount, 0, 0);
    if (listenerCount > kMaxBrokerListeners) listenerCount = kMaxBrokerListeners;
    for (LONG i = 0; i < listenerCount; ++i) {
        if (auto listener = g_phaseHideListeners[i])
            listener(self, id);
    }
}

template <class T>
bool Bind(T& output, const SdgoApi* api, SdgoMod* mod, const char* name)
{
    output = reinterpret_cast<T>(api->Symbol(mod, name));
    return output != nullptr;
}

} // namespace

extern "C" __declspec(dllexport) int __cdecl SdgoMissionCutsceneRegisterAddPlayerPostV1(
    AddPlayerPostFn listener)
{
    if (!listener || !g_originalAddPlayer)
        return 0;
    AcquireSRWLockExclusive(&g_brokerListenerLock);
    const LONG slot = g_addPlayerListenerCount;
    if (slot < 0 || slot >= kMaxBrokerListeners) {
        ReleaseSRWLockExclusive(&g_brokerListenerLock);
        return 0;
    }
    g_addPlayerListeners[slot] = listener;
    MemoryBarrier();
    InterlockedExchange(&g_addPlayerListenerCount, slot + 1);
    ReleaseSRWLockExclusive(&g_brokerListenerLock);
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl SdgoMissionCutsceneRegisterPhaseHidePostV1(
    PhaseHidePostFn listener)
{
    if (!listener || !g_originalPhaseHide)
        return 0;
    AcquireSRWLockExclusive(&g_brokerListenerLock);
    const LONG slot = g_phaseHideListenerCount;
    if (slot < 0 || slot >= kMaxBrokerListeners) {
        ReleaseSRWLockExclusive(&g_brokerListenerLock);
        return 0;
    }
    g_phaseHideListeners[slot] = listener;
    MemoryBarrier();
    InterlockedExchange(&g_phaseHideListenerCount, slot + 1);
    ReleaseSRWLockExclusive(&g_brokerListenerLock);
    return 1;
}

SDGO_MOD_ENTRY
{
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookCode) + sizeof(api->HookCode) ||
        !api->Symbol || !api->HookCode || g_originalDemoEnd)
        return 0;

    g_api = api;
    g_mod = mod;
    if (!Bind(g_unitManager, api, mod, "game.unit_manager") ||
        !Bind(g_isObserver, api, mod, "um.is_observer") ||
        !Bind(g_findObject, api, mod, "um.find_object") ||
        !Bind(g_setInputLock, api, mod, "mission_cutscene.local_set_input_lock") ||
        !Bind(g_playControl, api, mod, "mission_cutscene.local_play_control"))
        return 0;

    if (!api->HookCode(
            mod, "mission_cutscene.demo_end",
            reinterpret_cast<void*>(&HookDemoEnd),
            reinterpret_cast<void**>(&g_originalDemoEnd)) ||
        !api->HookCode(
            mod, "oc_custom.client_add_player",
            reinterpret_cast<void*>(&HookAddPlayer),
            reinterpret_cast<void**>(&g_originalAddPlayer)) ||
        !api->HookCode(
            mod, "map.phase_hide",
            reinterpret_cast<void*>(&HookPhaseHide),
            reinterpret_cast<void**>(&g_originalPhaseHide)))
        return 0;

    if (api->Log) {
        api->Log(
            mod, SDGO_LOG_INFO,
            "mission cutscene control unlock, duplicate player-list guard, and phase-hide null guard active");
    }
    return 1;
}
