#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "mission_cutscene_fix DLL test requires x86");

unsigned g_checks = 0;
void Check(bool ok, const char* msg)
{
    ++g_checks;
    if (!ok)
        throw std::runtime_error(msg);
    std::printf("PASS %s\n", msg);
}

using DemoEndDetour = void(__fastcall*)(void*, void*);
using AddPlayerDetour = void(__fastcall*)(void*, void*, void*, std::uint8_t, std::uint32_t);
using PhaseHideDetour = void(__fastcall*)(void*, void*, std::uint32_t);

struct ListNode {
    ListNode* next = nullptr;
    ListNode* prev = nullptr;
    void* value = nullptr;
};

struct FakeDoc {
    std::uint8_t pad0[0x48] = {};
    ListNode* playerHead = nullptr;
    std::uint32_t playerCount = 0;
    std::uint8_t pad1[0x88 - 0x50] = {};
    void* localPlayer = nullptr;
};
static_assert(offsetof(FakeDoc, playerHead) == 0x48);
static_assert(offsetof(FakeDoc, playerCount) == 0x4C);
static_assert(offsetof(FakeDoc, localPlayer) == 0x88);

struct FakeMode {
    std::uint8_t pad[0x104] = {};
    std::uint8_t demoActive = 0;
};
static_assert(offsetof(FakeMode, demoActive) == 0x104);

struct FakeLocalPlayer {
    std::uint8_t pad0[0x2B65] = {};
    std::uint8_t inputLock = 1;
    std::uint8_t pad1[0x31E9 - 0x2B66] = {};
    std::uint8_t playControl = 0;
};
static_assert(offsetof(FakeLocalPlayer, inputLock) == 0x2B65);
static_assert(offsetof(FakeLocalPlayer, playControl) == 0x31E9);

FakeDoc g_doc{};
void* g_docPtr = &g_doc;
FakeLocalPlayer g_player{};
bool g_observer = false;
void* g_foundObject = nullptr;
unsigned g_origDemoEndCalls = 0;
unsigned g_origAddPlayerCalls = 0;
unsigned g_origPhaseHideCalls = 0;
unsigned g_setInputLockCalls = 0;
unsigned g_playControlCalls = 0;
DemoEndDetour g_demoEndHook = nullptr;
AddPlayerDetour g_addPlayerHook = nullptr;
PhaseHideDetour g_phaseHideHook = nullptr;

std::uint8_t __fastcall IsObserver(void*, void*)
{
    return g_observer ? 1u : 0u;
}

void* __fastcall FindObject(void*, void*, std::uint32_t)
{
    return g_foundObject;
}

void __fastcall SetInputLock(void* self, void*, std::uint8_t value)
{
    ++g_setInputLockCalls;
    static_cast<FakeLocalPlayer*>(self)->inputLock = value;
}

void __fastcall PlayControl(void* self, void*)
{
    ++g_playControlCalls;
    static_cast<FakeLocalPlayer*>(self)->playControl = 1;
}

void __fastcall OrigDemoEnd(void* self, void*)
{
    ++g_origDemoEndCalls;
    static_cast<FakeMode*>(self)->demoActive = 0;
}

void __fastcall OrigAddPlayer(void*, void*, void*, std::uint8_t, std::uint32_t)
{
    ++g_origAddPlayerCalls;
}

void __fastcall OrigPhaseHide(void*, void*, std::uint32_t)
{
    ++g_origPhaseHideCalls;
}

void __cdecl LogStub(SdgoMod*, int, const char*, ...) {}

void* SymbolStub(SdgoMod*, const char* name)
{
    if (!std::strcmp(name, "game.unit_manager"))
        return &g_docPtr;
    if (!std::strcmp(name, "um.is_observer"))
        return reinterpret_cast<void*>(&IsObserver);
    if (!std::strcmp(name, "um.find_object"))
        return reinterpret_cast<void*>(&FindObject);
    if (!std::strcmp(name, "mission_cutscene.local_set_input_lock"))
        return reinterpret_cast<void*>(&SetInputLock);
    if (!std::strcmp(name, "mission_cutscene.local_play_control"))
        return reinterpret_cast<void*>(&PlayControl);
    return nullptr;
}

int HookCodeStub(SdgoMod*, const char* name, void* detour, void** original)
{
    if (!std::strcmp(name, "mission_cutscene.demo_end")) {
        g_demoEndHook = reinterpret_cast<DemoEndDetour>(detour);
        *original = reinterpret_cast<void*>(&OrigDemoEnd);
        return 1;
    }
    if (!std::strcmp(name, "oc_custom.client_add_player")) {
        g_addPlayerHook = reinterpret_cast<AddPlayerDetour>(detour);
        *original = reinterpret_cast<void*>(&OrigAddPlayer);
        return 1;
    }
    if (!std::strcmp(name, "map.phase_hide")) {
        g_phaseHideHook = reinterpret_cast<PhaseHideDetour>(detour);
        *original = reinterpret_cast<void*>(&OrigPhaseHide);
        return 1;
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    try {
        if (argc != 2)
            throw std::runtime_error("pass mission_cutscene_fix.dll");
        HMODULE dll = LoadLibraryW(argv[1]);
        Check(dll != nullptr, "mission_cutscene_fix.dll loads");
        auto entry = reinterpret_cast<SdgoModLoadFn>(GetProcAddress(dll, "SdgoModLoad"));
        Check(entry != nullptr, "SdgoModLoad export present");

        SdgoApi api{};
        api.size = sizeof(api);
        api.version = SDGO_API_VERSION;
        api.Log = LogStub;
        api.Symbol = SymbolStub;
        api.HookCode = HookCodeStub;
        Check(entry(&api, reinterpret_cast<SdgoMod*>(1)) == 1,
              "mission_cutscene_fix binds cleanly");

        // 1. Natural DemoEnd transition (1 -> 0) unlocks local player
        g_doc.localPlayer = &g_player;
        g_observer = false;
        g_player.inputLock = 1;
        g_player.playControl = 0;
        FakeMode mode{};
        mode.demoActive = 1;
        g_demoEndHook(&mode, nullptr);
        Check(g_origDemoEndCalls == 1 && g_player.inputLock == 0 &&
              g_player.playControl == 1 && g_setInputLockCalls == 1 &&
              g_playControlCalls == 1,
              "natural DemoEnd 1->0 unlocks local player movement and control");

        // 2. Observer does not touch local player
        g_observer = true;
        g_player.inputLock = 1;
        g_player.playControl = 0;
        mode.demoActive = 1;
        g_demoEndHook(&mode, nullptr);
        Check(g_player.inputLock == 1 && g_player.playControl == 0,
              "observer DemoEnd leaves local player untouched");

        // 3. AddPlayer skips duplicate node already in m_lsPlayer
        ListNode sentinel{};
        ListNode existing{};
        sentinel.next = &existing;
        sentinel.prev = &existing;
        existing.next = &sentinel;
        existing.prev = &sentinel;
        existing.value = &g_player;
        g_doc.playerHead = &sentinel;
        g_doc.playerCount = 1;
        g_doc.localPlayer = nullptr;

        g_addPlayerHook(&g_doc, nullptr, &g_player, 1, 100);
        Check(g_origAddPlayerCalls == 0 && g_doc.localPlayer == &g_player,
              "AddPlayer skips duplicate m_lsPlayer entry and refreshes localPlayer");

        int otherPlayer = 0;
        g_addPlayerHook(&g_doc, nullptr, &otherPlayer, 0, 101);
        Check(g_origAddPlayerCalls == 1,
              "AddPlayer forwards distinct player object normally");

        // 4. phase_hide skips missing object id
        g_foundObject = nullptr;
        g_phaseHideHook(&mode, nullptr, 777);
        Check(g_origPhaseHideCalls == 0,
              "phase_hide skips missing object to prevent null push");

        g_foundObject = &g_player;
        g_phaseHideHook(&mode, nullptr, 777);
        Check(g_origPhaseHideCalls == 1,
              "phase_hide forwards live object normally");

        FreeLibrary(dll);
        std::printf("%u checks passed\n", g_checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
