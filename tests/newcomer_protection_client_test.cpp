#ifdef NDEBUG
#undef NDEBUG
#endif
#include <windows.h>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>
#include <xmmintrin.h>
#include "../mods/newcomer_protection_client/policy.h"
#include "sdgo/sdgo_api.h"
#include "sdgo/newcomer_protection_client_observer.h"

using namespace sdgo::newcomer_client;

namespace {
void* g_packetSiteHook = nullptr;
void* g_addPlayerAfterHook = nullptr;
void(__thiscall* g_applyHook)(void*, std::uint8_t*, const std::uint8_t*, const std::uint8_t*) = nullptr;
void(__thiscall* g_buildDeckHook)(std::uint8_t*) = nullptr;
void* g_statAfterHook = nullptr;

int g_mockDeckCount = 0;
std::array<std::uint8_t, 4 * 0x60C> g_mockDeckMemory{};

void __fastcall OrigApplySource(void*, void*, std::uint8_t* unit, const std::uint8_t*, const std::uint8_t* compact) {
    // Simulate GOnline 16-bit stat clamping to negative/truncated int16 on initial spawn.
    if (!compact) {
        Write<std::uint32_t>(unit, 0x3C, static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(128000))));
        Write<std::uint32_t>(unit, 0x38, 12800);
    }
}
void __fastcall OrigBuildDeck(std::uint8_t* unit, void*) {
    if (g_mockDeckCount <= 0) return;
    std::uint8_t* begin = g_mockDeckMemory.data();
    std::uint8_t* end = begin + static_cast<std::size_t>(g_mockDeckCount) * 0x60C;
    Write<std::uint8_t*>(unit, 0x2ED0, begin);
    Write<std::uint8_t*>(unit, 0x2ED4, end);
    Write<std::int32_t>(unit, 0x2EE4, 0);
    for (int i = 0; i < g_mockDeckCount; ++i) {
        std::uint8_t* entry = begin + static_cast<std::size_t>(i) * 0x60C;
        Write<std::uint32_t>(entry, 0x5EC, 11000u + static_cast<std::uint32_t>(i) * 500u);
        Write<std::uint32_t>(entry, 0x5F0, 11000u + static_cast<std::uint32_t>(i) * 500u);
    }
}
__declspec(naked) void OrigStatAfter() {
    __asm { ret }
}
__declspec(naked) void InvokePacketSite(int, const void*) {
    __asm {
        push ebp
        mov ebp, esp
        push ebx
        push esi
        mov ebx, [ebp + 8]
        mov esi, [ebp + 12]
        call dword ptr [g_packetSiteHook]
        pop esi
        pop ebx
        pop ebp
        ret
    }
}
__declspec(naked) void InvokeAddPlayerSite(std::uint8_t*) {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        mov esi, [ebp + 8]
        call dword ptr [g_addPlayerAfterHook]
        pop esi
        pop ebp
        ret
    }
}
__declspec(naked) void InvokeStatSite(std::uint8_t* unit, std::int32_t truncatedMaxHp) {
    // Expects caller to pass via EDI/ESI: set ESI=unit, simulate native mov [esi+0x3c], eax, then call g_statAfterHook.
    __asm {
        push ebp
        mov ebp, esp
        push esi
        mov esi, [ebp + 8]
        mov eax, [ebp + 12]
        mov [esi + 0x3C], eax
        call dword ptr [g_statAfterHook]
        pop esi
        pop ebp
        ret
    }
}

int HookCode(SdgoMod*, const char* name, void* detour, void** original) {
    if (std::strcmp(name, "newcomer_protection.client_apply_source") == 0) {
        g_applyHook = reinterpret_cast<decltype(g_applyHook)>(detour);
        *original = reinterpret_cast<void*>(&OrigApplySource);
    } else if (std::strcmp(name, "newcomer_protection.client_build_deck") == 0) {
        g_buildDeckHook = reinterpret_cast<decltype(g_buildDeckHook)>(detour);
        *original = reinterpret_cast<void*>(&OrigBuildDeck);
    } else {
        return 0;
    }
    return 1;
}

int HookSite(SdgoMod*, const char* name, void* detour, void** original) {
    if (std::strcmp(name, "newcomer_protection.client_packet_dispatch") == 0) {
        g_packetSiteHook = detour;
        *original = reinterpret_cast<void*>(&OrigStatAfter);
        return 1;
    }
    if (std::strcmp(name, "newcomer_protection.client_add_player_after") == 0) {
        g_addPlayerAfterHook = detour;
        *original = reinterpret_cast<void*>(&OrigStatAfter);
        return 1;
    }
    if (std::strcmp(name, "newcomer_protection.client_stat_max_hp_after") == 0) {
        g_statAfterHook = detour;
        *original = reinterpret_cast<void*>(&OrigStatAfter);
        return 1;
    }
    return 0;
}

void Log(SdgoMod*, int, const char*, ...) {}

std::vector<std::uint8_t> BuildStartPacket(std::uint32_t humanPilot,
                                           std::uint8_t deckCount,
                                           const std::array<std::uint32_t, 4>& unitIds,
                                           const std::array<std::uint32_t, 4>& maxHps) {
    std::vector<std::uint8_t> packet(kStartPacketMinBytes, 0);
    Write<std::uint16_t>(packet.data(), 0, kPacketBattleStart);
    // Slot 0: AI pilot (must be ignored by human max HP tracker).
    std::uint8_t* aiEntry = packet.data() + kStartSlotsOffset;
    Write<std::uint32_t>(aiEntry, 0, kAiPilotBit | 101u);
    Write<std::uint32_t>(aiEntry + kStartSlotUnitBlocksOffset, 0, 50001u);
    Write<std::uint32_t>(aiEntry + kStartSlotUnitBlocksOffset, kStartUnitMaxHpOffset, 25000u);
    // Slot 1: human pilot.
    std::uint8_t* entry = packet.data() + kStartSlotsOffset + kStartSlotStride;
    Write<std::uint32_t>(entry, 0, humanPilot);
    entry[kStartSlotUnitsOffset] = deckCount;
    for (std::size_t i = 0; i < 4; ++i) {
        std::uint8_t* block = entry + kStartSlotUnitBlocksOffset + i * kStartUnitBlockStride;
        Write<std::uint32_t>(block, 0, unitIds[i]);
        Write<std::uint32_t>(block, kStartUnitMaxHpOffset, maxHps[i]);
    }
    return packet;
}
} // namespace

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);

    // 1. Offline policy tests.
    BattleStartState state;
    auto missionPkt = BuildStartPacket(42u, 0, {10421u, 0, 0, 0}, {128000u, 0, 0, 0});
    assert(state.ParsePacket(missionPkt.data()));
    assert(state.generation == 1 && state.humanSlots == 1);
    assert(state.FindPilot(kAiPilotBit | 101u) == nullptr);
    const HumanStartSlot* slot = state.FindPilot(42u);
    assert(slot && slot->deckUnits == 0);
    // Works for both primary form and R-key transformed unitId in single-unit mode.
    assert(ResolveAdvertisedMaxHp(*slot, 0, 0, 10421u) == 128000u);
    assert(ResolveAdvertisedMaxHp(*slot, 0, 0, 10422u) == 128000u);
    // Exact duplicate unconsumed packet does not bump generation.
    assert(!state.ParsePacket(missionPkt.data()));
    // Consumed generation allows identical-slot next round to advance generation.
    state.generationConsumed = true;
    assert(state.ParsePacket(missionPkt.data()));
    assert(state.generation == 2);

    // 2. Live DLL loading & end-to-end hook simulation (Mission + R-transform + Mode 6 Deck).
    assert(argc == 2);
    HMODULE library = LoadLibraryW(std::filesystem::path(argv[1]).c_str());
    assert(library);
    using Entry = int(*)(const SdgoApi*, SdgoMod*);
    auto entry = reinterpret_cast<Entry>(GetProcAddress(library, "SdgoModLoad"));
    auto statusFn = reinterpret_cast<SdgoNewcomerProtectionClientStatusV1Fn>(
        GetProcAddress(library, SDGO_NEWCOMER_PROTECTION_CLIENT_STATUS_EXPORT));
    assert(entry && statusFn);

    SdgoApi api{};
    api.size = sizeof(api);
    api.version = SDGO_API_VERSION;
    api.host_key = "GOnline-54BE1568-00C97000";
    api.host_base = reinterpret_cast<void*>(0x400000);
    api.HookCode = &HookCode;
    api.HookSite = &HookSite;
    api.Log = &Log;
    assert(entry(&api, reinterpret_cast<SdgoMod*>(1)) == 1);
    assert(g_packetSiteHook && g_addPlayerAfterHook && g_applyHook && g_buildDeckHook && g_statAfterHook);

    // Scenario A: PvP/Mission spawn when [App+0x150]==0 (client_apply_source not called; AddPlayerAfterSite syncs 128,000 HP).
    const auto csr = _mm_getcsr();
    SetLastError(555);
    InvokePacketSite(kPacketBattleStart, missionPkt.data());
    assert(GetLastError() == 555 && _mm_getcsr() == csr);

    std::vector<std::uint8_t> unitDef(64, 0);
    Write<std::uint32_t>(unitDef.data(), 0, 10421u);
    std::vector<std::uint8_t> unit(0x3400, 0);
    Write<std::uint32_t>(unit.data(), 0x04, 1u);
    Write<std::uint32_t>(unit.data(), 0x2B68, 42u);
    Write<const std::uint8_t*>(unit.data(), 0x9C4, unitDef.data());
    Write<std::uint32_t>(unit.data(), 0x3C, static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(128000))));
    Write<std::uint32_t>(unit.data(), 0x38, 12800u);
    InvokeAddPlayerSite(unit.data());
    assert(Read<std::uint32_t>(unit.data(), 0x3C) == 128000u);
    assert(Read<std::uint32_t>(unit.data(), 0x38) == 128000u);

    // Also verify HookedApplySource path (custom parts [App+0x150]!=0 / respawn).
    std::vector<std::uint8_t> respawnUnit(0x3400, 0);
    Write<std::uint32_t>(respawnUnit.data(), 0x04, 1u);
    Write<std::uint32_t>(respawnUnit.data(), 0x2B68, 42u);
    Write<const std::uint8_t*>(respawnUnit.data(), 0x9C4, unitDef.data());
    g_applyHook(nullptr, respawnUnit.data(), nullptr, nullptr);
    assert(Read<std::uint32_t>(respawnUnit.data(), 0x3C) == 128000u);
    assert(Read<std::uint32_t>(respawnUnit.data(), 0x38) == 128000u);

    // Boss deals 64,000 damage -> current HP becomes 64,000; R-transform runs StatSetup -> max HP restored to 128,000 without touching current HP!
    Write<std::uint32_t>(unit.data(), 0x38, 64000u);
    Write<std::uint32_t>(unitDef.data(), 0, 10422u);
    InvokeStatSite(unit.data(), 12900);
    assert(Read<std::uint32_t>(unit.data(), 0x3C) == 128000u);
    assert(Read<std::uint32_t>(unit.data(), 0x38) == 64000u);

    SdgoNewcomerProtectionClientStatusV1 status{sizeof(status), 1};
    assert(statusFn(&status) == 1);
    assert(status.generation >= 1 && status.human_slots == 1 && status.apply_calls >= 2 && status.form_restores == 1);
    assert(status.live_pilot == 42u && status.live_current_hp == 64000u && status.live_max_hp == 128000u);

    // Scenario B: Deck spawn (Mode 6/7) where BuildDeck runs before AddPlayer sets objectId & pilotId.
    auto deckPkt = BuildStartPacket(77u, 3, {2001u, 2002u, 2003u, 0}, {100000u, 110000u, 120000u, 0});
    InvokePacketSite(kPacketBattleStart, deckPkt.data());
    std::vector<std::uint8_t> deckDef0(16, 0), deckDef1(16, 0), deckDef2(16, 0);
    Write<std::uint32_t>(deckDef0.data(), 0, 2001u);
    Write<std::uint32_t>(deckDef1.data(), 0, 2002u);
    Write<std::uint32_t>(deckDef2.data(), 0, 2003u);
    Write<const std::uint8_t*>(g_mockDeckMemory.data() + 0 * 0x60C, 0, deckDef0.data());
    Write<const std::uint8_t*>(g_mockDeckMemory.data() + 1 * 0x60C, 0, deckDef1.data());
    Write<const std::uint8_t*>(g_mockDeckMemory.data() + 2 * 0x60C, 0, deckDef2.data());
    g_mockDeckCount = 3;

    std::vector<std::uint8_t> deckUnit(0x3400, 0);
    Write<const std::uint8_t*>(deckUnit.data(), 0x9C4, deckDef0.data());
    g_buildDeckHook(deckUnit.data());
    Write<std::uint32_t>(deckUnit.data(), 0x04, 2u);
    Write<std::uint32_t>(deckUnit.data(), 0x2B68, 77u);
    InvokeAddPlayerSite(deckUnit.data());
    for (int i = 0; i < 3; ++i) {
        const std::uint8_t* entryPtr = g_mockDeckMemory.data() + static_cast<std::size_t>(i) * 0x60C;
        const std::uint32_t expected = 100000u + static_cast<std::uint32_t>(i) * 10000u;
        assert(Read<std::uint32_t>(entryPtr, 0x5EC) == expected);
        assert(Read<std::uint32_t>(entryPtr, 0x5F0) == expected);
    }
    assert(Read<std::uint32_t>(deckUnit.data(), 0x3C) == 100000u);
    assert(Read<std::uint32_t>(deckUnit.data(), 0x38) == 100000u);

    // Scenario C: Non-deck spawn (PvP Deathmatch Mode 1 / Mission Mode 5) where BuildDeck still allocates 1 deck entry.
    auto nonDeckPkt = BuildStartPacket(88u, 0, {17052u, 0, 0, 0}, {115000u, 0, 0, 0});
    BattleStartState nonDeckState;
    assert(nonDeckState.ParsePacket(nonDeckPkt.data()));
    const HumanStartSlot* nonDeckSlot = nonDeckState.FindPilot(88u);
    assert(nonDeckSlot && ResolveAdvertisedMaxHp(*nonDeckSlot, 1, 0, 17052u) == 115000u);

    InvokePacketSite(kPacketBattleStart, nonDeckPkt.data());
    std::fill(g_mockDeckMemory.begin(), g_mockDeckMemory.end(), std::uint8_t{0});
    std::vector<std::uint8_t> nonDeckDef(16, 0);
    Write<std::uint32_t>(nonDeckDef.data(), 0, 17052u);
    Write<const std::uint8_t*>(g_mockDeckMemory.data(), 0, nonDeckDef.data());
    g_mockDeckCount = 1;

    std::vector<std::uint8_t> nonDeckUnit(0x3400, 0);
    Write<const std::uint8_t*>(nonDeckUnit.data(), 0x9C4, nonDeckDef.data());
    Write<std::uint32_t>(nonDeckUnit.data(), 0x3C, static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(115000))));
    Write<std::uint32_t>(nonDeckUnit.data(), 0x38, static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(115000))));
    g_buildDeckHook(nonDeckUnit.data());
    Write<std::uint32_t>(nonDeckUnit.data(), 0x04, 3u);
    Write<std::uint32_t>(nonDeckUnit.data(), 0x2B68, 88u);
    InvokeAddPlayerSite(nonDeckUnit.data());
    assert(Read<std::uint32_t>(g_mockDeckMemory.data(), 0x5EC) == 115000u);
    assert(Read<std::uint32_t>(g_mockDeckMemory.data(), 0x5F0) == 115000u);
    assert(Read<std::uint32_t>(nonDeckUnit.data(), 0x3C) == 115000u);
    assert(Read<std::uint32_t>(nonDeckUnit.data(), 0x38) == 115000u);
    assert(statusFn(&status) == 1);
    assert(status.live_pilot == 88u && status.live_max_hp == 115000u && status.live_current_hp == 115000u);

    std::cout << "newcomer_protection_client policy and loaded DLL hook tests passed\n";
    FreeLibrary(library);
    return 0;
}
