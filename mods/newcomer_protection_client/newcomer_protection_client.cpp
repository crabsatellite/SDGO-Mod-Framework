#include <windows.h>
#include <intrin.h>
#include <array>
#include <cstdint>
#include <cstring>
#include "sdgo/sdgo_api.h"
#include "sdgo/newcomer_protection_client_observer.h"
#include "policy.h"

#if !defined(_M_IX86)
#error newcomer protection client requires the verified x86 GOnline host
#endif

namespace {
using namespace sdgo::newcomer_client;

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

using ApplySourceFn = void(__thiscall*)(void*, std::uint8_t*, const std::uint8_t*, const std::uint8_t*);
using BuildDeckFn = void(__thiscall*)(std::uint8_t*);

void* g_packetDispatchSiteOriginal = nullptr;
void* g_addPlayerAfterOriginal = nullptr;
ApplySourceFn g_applySource = nullptr;
BuildDeckFn g_buildDeck = nullptr;
void* g_statMaxHpAfterOriginal = nullptr;

const DWORD g_defaultMxcsr = 0x1F80;
SRWLOCK g_lock = SRWLOCK_INIT;
BattleStartState g_start;

struct TrackedUnit {
    std::uint8_t* unit = nullptr;
    std::uint32_t objectId = 0;
    std::uint32_t pilotId = 0;
    std::uint32_t generation = 0;
    std::uint32_t advertisedMaxHp = 0;
    std::uint32_t lastUnitId = 0;
};

std::array<TrackedUnit, kMaxSlots> g_tracked{};
SdgoNewcomerProtectionClientStatusV1 g_status{
    sizeof(SdgoNewcomerProtectionClientStatusV1), 1};

constexpr std::ptrdiff_t kUnitObjectId = 0x04;
constexpr std::ptrdiff_t kUnitCurrentHp = 0x38;
constexpr std::ptrdiff_t kUnitMaxHp = 0x3C;
constexpr std::ptrdiff_t kUnitDefinition = 0x9C4;
constexpr std::ptrdiff_t kUnitPilotId = 0x2B68;
constexpr std::ptrdiff_t kUnitDeckBegin = 0x2ED0;
constexpr std::ptrdiff_t kUnitDeckEnd = 0x2ED4;
constexpr std::ptrdiff_t kUnitDeckIndex = 0x2EE4;
constexpr std::size_t kUnitDeckEntryBytes = 0x60C;
constexpr std::ptrdiff_t kDeckEntryMaxHp = 0x5EC;
constexpr std::ptrdiff_t kDeckEntryCurrentHp = 0x5F0;

struct NativeFpState {
    alignas(16) unsigned char bytes[512];
};

bool GuardedCopyStartSlots(const std::uint8_t* packet, BattleStartState* parsed) noexcept {
    __try {
        *parsed = g_start;
        if (!parsed->ParsePacket(packet)) return false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void HandleStartPacket(const void* packet) noexcept {
    if (!packet) return;
    BattleStartState next{};
    bool changed = false;
    AcquireSRWLockExclusive(&g_lock);
    changed = GuardedCopyStartSlots(static_cast<const std::uint8_t*>(packet), &next);
    if (changed) {
        g_start = next;
        g_tracked = {};
        g_status.generation = g_start.generation;
        g_status.human_slots = g_start.humanSlots;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (changed && g_api && g_api->Log) {
        if (next.humanSlots > 0) {
            const auto& s0 = next.slots[0];
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "captured 0x06C3 battle start generation=%u human_slots=%u slot0=(pilot=%u deckUnits=%u unit=%u maxHp=%u)",
                       next.generation, next.humanSlots, s0.pilotId,
                       static_cast<unsigned>(s0.deckUnits), s0.unitId[0], s0.maxHp[0]);
        } else {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "captured 0x06C3 battle start generation=%u human_slots=%u",
                       next.generation, next.humanSlots);
        }
    }
}

struct UnitFacts {
    std::uint32_t objectId = 0;
    std::uint32_t pilotId = 0;
    std::uint32_t unitId = 0;
    std::uint32_t currentHp = 0;
    std::uint32_t maxHp = 0;
    int deckSize = 0;
    int deckIndex = 0;
    std::uint8_t* deckBegin = nullptr;
};

int ComputeDeckSize(std::uintptr_t begin, std::uintptr_t end) noexcept {
    if (!begin || end <= begin || (end - begin) % kUnitDeckEntryBytes != 0) return 0;
    const std::uintptr_t count = (end - begin) / kUnitDeckEntryBytes;
    if (count > kMaxDeckSlots) return 0;
    return static_cast<int>(count);
}

bool GuardedReadUnitFacts(const std::uint8_t* unit,
                          const std::uint8_t* fullSource,
                          UnitFacts* out) noexcept {
    __try {
        if (!unit || !out) return false;
        *out = {};
        out->objectId = Read<std::uint32_t>(unit, kUnitObjectId);
        out->pilotId = Read<std::uint32_t>(unit, kUnitPilotId);
        if (!out->pilotId && fullSource) {
            out->pilotId = Read<std::uint32_t>(fullSource, 0);
        }
        if (!out->objectId || !out->pilotId || (out->pilotId & kAiPilotBit)) return false;
        const auto* def = Read<const std::uint8_t*>(unit, kUnitDefinition);
        if (def) out->unitId = Read<std::uint32_t>(def, 0);
        out->currentHp = Read<std::uint32_t>(unit, kUnitCurrentHp);
        out->maxHp = Read<std::uint32_t>(unit, kUnitMaxHp);
        const auto begin = Read<std::uintptr_t>(unit, kUnitDeckBegin);
        const auto end = Read<std::uintptr_t>(unit, kUnitDeckEnd);
        out->deckSize = ComputeDeckSize(begin, end);
        out->deckBegin = reinterpret_cast<std::uint8_t*>(begin);
        out->deckIndex = Read<std::int32_t>(unit, kUnitDeckIndex);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool GuardedWriteUnitHp(std::uint8_t* unit, std::uint32_t maxHp, bool writeCurrent) noexcept {
    __try {
        Write<std::uint32_t>(unit, kUnitMaxHp, maxHp);
        if (writeCurrent) Write<std::uint32_t>(unit, kUnitCurrentHp, maxHp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void UpsertTrackedUnit(std::uint8_t* unit, const UnitFacts& facts,
                       std::uint32_t generation, std::uint32_t advertisedMaxHp) noexcept {
    TrackedUnit* emptySlot = nullptr;
    for (auto& entry : g_tracked) {
        if (entry.unit == unit) {
            entry.objectId = facts.objectId;
            entry.pilotId = facts.pilotId;
            entry.generation = generation;
            entry.advertisedMaxHp = advertisedMaxHp;
            entry.lastUnitId = facts.unitId;
            return;
        }
        if (!entry.unit && !emptySlot) emptySlot = &entry;
    }
    if (!emptySlot) emptySlot = &g_tracked[0];
    emptySlot->unit = unit;
    emptySlot->objectId = facts.objectId;
    emptySlot->pilotId = facts.pilotId;
    emptySlot->generation = generation;
    emptySlot->advertisedMaxHp = advertisedMaxHp;
    emptySlot->lastUnitId = facts.unitId;
}

void AfterApplySource(std::uint8_t* unit, const std::uint8_t* fullSource, bool isInitialSpawn) noexcept {
    UnitFacts facts{};
    if (!GuardedReadUnitFacts(unit, fullSource, &facts)) return;

    std::uint32_t generation = 0;
    std::uint32_t advertised = 0;
    AcquireSRWLockExclusive(&g_lock);
    if (const auto* slot = g_start.FindPilot(facts.pilotId)) {
        g_start.generationConsumed = true;
        generation = g_start.generation;
        advertised = ResolveAdvertisedMaxHp(*slot, facts.deckSize, facts.deckIndex, facts.unitId);
        if (advertised) {
            UpsertTrackedUnit(unit, facts, generation, advertised);
            ++g_status.apply_calls;
            g_status.last_pilot = facts.pilotId;
            g_status.last_object = facts.objectId;
            g_status.last_unit_id = facts.unitId;
            g_status.last_advertised_max_hp = advertised;
            g_status.last_native_max_hp = facts.maxHp;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);

    if (!advertised) return;
    if (facts.maxHp != advertised || (isInitialSpawn && facts.currentHp != advertised)) {
        const bool writeCurrent = isInitialSpawn && (facts.maxHp != advertised);
        if (GuardedWriteUnitHp(unit, advertised, writeCurrent) && g_api && g_api->Log) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "synced human spawn HP: pilot=%08X unit=%u nativeMax=%u advertised=%u writeCur=%d",
                       facts.pilotId, facts.unitId, facts.maxHp, advertised, writeCurrent ? 1 : 0);
        }
    }
}

bool GuardedPatchDeckEntries(std::uint8_t* unit,
                             const UnitFacts& facts,
                             const HumanStartSlot& slot,
                             std::uint32_t* patchedCount) noexcept {
    __try {
        if (!facts.deckBegin || facts.deckSize < 1 || facts.deckSize > static_cast<int>(kMaxDeckSlots))
            return false;
        const bool isDeckSlot = (slot.deckUnits >= 1 && slot.deckUnits <= kMaxDeckSlots);
        const int slotUnits = isDeckSlot ? static_cast<int>(slot.deckUnits) : 1;
        std::uint32_t patched = 0;
        for (int i = 0; i < facts.deckSize && i < slotUnits; ++i) {
            std::uint8_t* entry = facts.deckBegin + static_cast<std::size_t>(i) * kUnitDeckEntryBytes;
            const auto* entryDef = Read<const std::uint8_t*>(entry, 0);
            const std::uint32_t entryUnitId = entryDef ? Read<std::uint32_t>(entryDef, 0) : 0;
            const std::uint32_t hp = isDeckSlot
                ? slot.maxHp[static_cast<std::size_t>(i)]
                : ResolveAdvertisedMaxHp(slot, 0, 0, entryUnitId);
            const bool unitMatches = isDeckSlot
                ? (!slot.unitId[static_cast<std::size_t>(i)] || slot.unitId[static_cast<std::size_t>(i)] == entryUnitId)
                : true;
            if (hp > 0 && hp <= kMaxSafeHp && unitMatches) {
                Write<std::uint32_t>(entry, kDeckEntryMaxHp, hp);
                Write<std::uint32_t>(entry, kDeckEntryCurrentHp, hp);
                ++patched;
            }
        }
        if (facts.deckIndex >= 0 && facts.deckIndex < facts.deckSize && facts.deckIndex < slotUnits) {
            const std::uint32_t activeHp = isDeckSlot
                ? slot.maxHp[static_cast<std::size_t>(facts.deckIndex)]
                : ResolveAdvertisedMaxHp(slot, 0, 0, facts.unitId);
            if (activeHp > 0 && activeHp <= kMaxSafeHp) {
                const std::uint32_t cur = Read<std::uint32_t>(unit, kUnitCurrentHp);
                const std::uint32_t oldMax = Read<std::uint32_t>(unit, kUnitMaxHp);
                Write<std::uint32_t>(unit, kUnitMaxHp, activeHp);
                if (cur == oldMax) {
                    Write<std::uint32_t>(unit, kUnitCurrentHp, activeHp);
                }
            }
        }
        if (patchedCount) *patchedCount = patched;
        return patched > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void AfterBuildDeck(std::uint8_t* unit) noexcept {
    UnitFacts facts{};
    if (!GuardedReadUnitFacts(unit, nullptr, &facts) || facts.deckSize < 1) return;

    HumanStartSlot slotCopy{};
    std::uint32_t generation = 0;
    bool found = false;
    AcquireSRWLockExclusive(&g_lock);
    if (const auto* slot = g_start.FindPilot(facts.pilotId)) {
        slotCopy = *slot;
        generation = g_start.generation;
        found = true;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!found) return;

    std::uint32_t patched = 0;
    if (GuardedPatchDeckEntries(unit, facts, slotCopy, &patched)) {
        const std::uint32_t activeHp =
            ResolveAdvertisedMaxHp(slotCopy, facts.deckSize, facts.deckIndex, facts.unitId);
        AcquireSRWLockExclusive(&g_lock);
        if (g_start.generation == generation && activeHp > 0 && activeHp <= kMaxSafeHp) {
            UpsertTrackedUnit(unit, facts, generation, activeHp);
        }
        ++g_status.deck_calls;
        ReleaseSRWLockExclusive(&g_lock);
        if (g_api && g_api->Log) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "synced human deck HP entries=%u pilot=%08X activeMax=%u",
                       patched, facts.pilotId, activeHp);
        }
    }
}

extern "C" void __cdecl OnStatMaxHpWritten(std::uint8_t* unit) noexcept {
    const DWORD lastError = GetLastError();
    UnitFacts facts{};
    if (GuardedReadUnitFacts(unit, nullptr, &facts)) {
        std::uint32_t restoredHp = 0;
        std::uint32_t oldMax = facts.maxHp;
        bool updated = false;
        AcquireSRWLockExclusive(&g_lock);
        for (auto& tracked : g_tracked) {
            if (tracked.unit == unit && tracked.generation == g_start.generation &&
                tracked.objectId == facts.objectId && tracked.pilotId == facts.pilotId) {
                if (const auto* slot = g_start.FindPilot(facts.pilotId)) {
                    restoredHp = ResolveAdvertisedMaxHp(*slot, facts.deckSize, facts.deckIndex, facts.unitId);
                    if (restoredHp && restoredHp != oldMax) {
                        tracked.advertisedMaxHp = restoredHp;
                        tracked.lastUnitId = facts.unitId;
                        ++g_status.form_restores;
                        g_status.last_unit_id = facts.unitId;
                        g_status.last_advertised_max_hp = restoredHp;
                        g_status.last_native_max_hp = oldMax;
                        updated = true;
                    }
                }
                break;
            }
        }
        ReleaseSRWLockExclusive(&g_lock);
        if (updated && GuardedWriteUnitHp(unit, restoredHp, false) && g_api && g_api->Log) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "restored human max HP after stat setup: pilot=%08X unit=%u %u -> %u",
                       facts.pilotId, facts.unitId, oldMax, restoredHp);
        }
    }
    SetLastError(lastError);
}

extern "C" void __cdecl OnPacketDispatched(int opcode, const void* packet) noexcept {
    const DWORD lastError = GetLastError();
    if (static_cast<std::uint16_t>(opcode) == kPacketBattleStart && packet) {
        HandleStartPacket(packet);
    }
    SetLastError(lastError);
}

__declspec(naked) void PacketDispatchSite() {
    __asm {
        pushfd
        pushad
        mov eax, esp
        sub esp, 210h
        and esp, 0FFFFFFF0h
        mov [esp + 200h], eax
        fxsave [esp]
        fninit
        ldmxcsr dword ptr [g_defaultMxcsr]
        cld
        push esi
        push ebx
        call OnPacketDispatched
        add esp, 8
        fxrstor [esp]
        mov esp, [esp + 200h]
        popad
        popfd
        jmp dword ptr [g_packetDispatchSiteOriginal]
    }
}

extern "C" void __cdecl OnAddPlayerAfter(std::uint8_t* unit) noexcept {
    const DWORD lastError = GetLastError();
    UnitFacts facts{};
    if (GuardedReadUnitFacts(unit, nullptr, &facts)) {
        HumanStartSlot slotCopy{};
        std::uint32_t generation = 0;
        std::uint32_t advertised = 0;
        AcquireSRWLockExclusive(&g_lock);
        if (const auto* slot = g_start.FindPilot(facts.pilotId)) {
            slotCopy = *slot;
            g_start.generationConsumed = true;
            generation = g_start.generation;
            advertised = ResolveAdvertisedMaxHp(*slot, facts.deckSize, facts.deckIndex, facts.unitId);
            if (advertised > 0) {
                UpsertTrackedUnit(unit, facts, generation, advertised);
                ++g_status.apply_calls;
                g_status.last_pilot = facts.pilotId;
                g_status.last_object = facts.objectId;
                g_status.last_unit_id = facts.unitId;
                g_status.last_advertised_max_hp = advertised;
                g_status.last_native_max_hp = facts.maxHp;
            }
        }
        ReleaseSRWLockExclusive(&g_lock);

        if (advertised > 0) {
            if (facts.deckSize >= 1) {
                std::uint32_t patched = 0;
                if (GuardedPatchDeckEntries(unit, facts, slotCopy, &patched) && patched > 0) {
                    AcquireSRWLockExclusive(&g_lock);
                    ++g_status.deck_calls;
                    ReleaseSRWLockExclusive(&g_lock);
                }
                GuardedWriteUnitHp(unit, advertised, true);
            } else if (facts.maxHp != advertised || facts.currentHp != advertised) {
                GuardedWriteUnitHp(unit, advertised, true);
            }
            if (g_api && g_api->Log) {
                g_api->Log(g_mod, SDGO_LOG_INFO,
                           "synced human unit on AddPlayer: pilot=%08X object=%u unit=%u nativeMax=%u advertised=%u deck=%d",
                           facts.pilotId, facts.objectId, facts.unitId, facts.maxHp, advertised, facts.deckSize);
            }
        }
    }
    SetLastError(lastError);
}

__declspec(naked) void AddPlayerAfterSite() {
    __asm {
        pushfd
        pushad
        mov eax, esp
        sub esp, 210h
        and esp, 0FFFFFFF0h
        mov [esp + 200h], eax
        fxsave [esp]
        fninit
        ldmxcsr dword ptr [g_defaultMxcsr]
        cld
        push esi
        call OnAddPlayerAfter
        add esp, 4
        fxrstor [esp]
        mov esp, [esp + 200h]
        popad
        popfd
        jmp dword ptr [g_addPlayerAfterOriginal]
    }
}

void __fastcall HookedApplySource(void* skillService, void*,
                                  std::uint8_t* unit,
                                  const std::uint8_t* fullSource,
                                  const std::uint8_t* compactSource) {
    g_applySource(skillService, unit, fullSource, compactSource);
    NativeFpState fp{};
    _fxsave(fp.bytes);
    const DWORD lastError = GetLastError();
    AfterApplySource(unit, fullSource, compactSource == nullptr);
    SetLastError(lastError);
    _fxrstor(fp.bytes);
}

void __fastcall HookedBuildDeck(std::uint8_t* unit, void*) {
    g_buildDeck(unit);
    NativeFpState fp{};
    _fxsave(fp.bytes);
    const DWORD lastError = GetLastError();
    AfterBuildDeck(unit);
    SetLastError(lastError);
    _fxrstor(fp.bytes);
}

__declspec(naked) void StatMaxHpAfterSite() {
    __asm {
        pushfd
        pushad
        mov eax, esp
        sub esp, 210h
        and esp, 0FFFFFFF0h
        mov [esp + 200h], eax
        fxsave [esp]
        fninit
        ldmxcsr dword ptr [g_defaultMxcsr]
        cld
        push esi
        call OnStatMaxHpWritten
        add esp, 4
        fxrstor [esp]
        mov esp, [esp + 200h]
        popad
        popfd
        jmp dword ptr [g_statMaxHpAfterOriginal]
    }
}

bool GuardedReadLiveHp(const TrackedUnit& tracked,
                       std::uint32_t* curHp,
                       std::uint32_t* maxHp) noexcept {
    __try {
        if (!tracked.unit || !tracked.objectId || !tracked.pilotId) return false;
        if (Read<std::uint32_t>(tracked.unit, kUnitObjectId) != tracked.objectId ||
            Read<std::uint32_t>(tracked.unit, kUnitPilotId) != tracked.pilotId) {
            return false;
        }
        *curHp = Read<std::uint32_t>(tracked.unit, kUnitCurrentHp);
        *maxHp = Read<std::uint32_t>(tracked.unit, kUnitMaxHp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace

extern "C" __declspec(dllexport) int __cdecl SdgoNewcomerProtectionClientGetStatusV1(
    SdgoNewcomerProtectionClientStatusV1* out) {
    if (!out || out->size < sizeof(SdgoNewcomerProtectionClientStatusV1)) return 0;
    SdgoNewcomerProtectionClientStatusV1 snapshot{};
    TrackedUnit trackedCopy{};
    AcquireSRWLockShared(&g_lock);
    snapshot = g_status;
    snapshot.size = sizeof(SdgoNewcomerProtectionClientStatusV1);
    snapshot.version = 1;
    for (const auto& entry : g_tracked) {
        if (entry.unit && entry.generation == g_start.generation &&
            entry.pilotId == snapshot.last_pilot) {
            trackedCopy = entry;
            break;
        }
    }
    ReleaseSRWLockShared(&g_lock);

    std::uint32_t curHp = 0, maxHp = 0;
    if (trackedCopy.unit && GuardedReadLiveHp(trackedCopy, &curHp, &maxHp)) {
        snapshot.live_pilot = trackedCopy.pilotId;
        snapshot.live_object = trackedCopy.objectId;
        snapshot.live_current_hp = curHp;
        snapshot.live_max_hp = maxHp;
    }
    *out = snapshot;
    return 1;
}

SDGO_MOD_ENTRY {
    if (!api || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) ||
        !api->HookCode || !api->HookSite || !api->Log) {
        return 0;
    }
    g_api = api;
    g_mod = mod;
    if (!api->HookSite(mod, "newcomer_protection.client_packet_dispatch",
                       reinterpret_cast<void*>(&PacketDispatchSite),
                       &g_packetDispatchSiteOriginal) ||
        !api->HookSite(mod, "newcomer_protection.client_add_player_after",
                       reinterpret_cast<void*>(&AddPlayerAfterSite),
                       &g_addPlayerAfterOriginal) ||
        !api->HookCode(mod, "newcomer_protection.client_apply_source",
                       reinterpret_cast<void*>(&HookedApplySource),
                       reinterpret_cast<void**>(&g_applySource)) ||
        !api->HookCode(mod, "newcomer_protection.client_build_deck",
                       reinterpret_cast<void*>(&HookedBuildDeck),
                       reinterpret_cast<void**>(&g_buildDeck)) ||
        !api->HookSite(mod, "newcomer_protection.client_stat_max_hp_after",
                       reinterpret_cast<void*>(&StatMaxHpAfterSite),
                       &g_statMaxHpAfterOriginal)) {
        return 0;
    }
    api->Log(mod, SDGO_LOG_INFO,
             "newcomer_protection_client loaded: syncing 32-bit server max HP across spawns, decks, respawns, and transforms");
    return 1;
}
