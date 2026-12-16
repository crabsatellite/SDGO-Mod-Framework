#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <tuple>
#include <unordered_map>

#include "combat_mechanics_gate.h"
#include "sdgo/native_unit_form_bank.h"

namespace unit_catalog_server {

namespace {

using namespace sdgo::combat_mechanics;
using WeaponFindFn = const void*(__thiscall*)(void* registry, std::uint32_t id);
using CalcShieldDamageFn = std::uint32_t(__thiscall*)(
    void* self, void* formBank, const void* weaponDef, std::uint32_t unk,
    std::uint32_t damage, void* targetPilot, void* attackerPilot);

CombatMechanicsBundle g_bundle;
void* g_weaponRegistry = nullptr;
WeaponFindFn g_findFn = nullptr;
const void* g_mapHash = nullptr;
const void* g_mapCompare = nullptr;

void* g_rangedWeaponOrig = nullptr;
void* g_rangedWeaponCont = nullptr;
void* g_stealWeaponOrig = nullptr;
void* g_stealWeaponCont = nullptr;
void* g_fangLaunchOrig = nullptr;
void* g_fangLaunchCont = nullptr;
void* g_fangHitOrig = nullptr;
void* g_fangHitCont = nullptr;
void* g_fangUpdateOrig = nullptr;
void* g_fangUpdateCont = nullptr;
void* g_hullDamageOrig = nullptr;
CalcShieldDamageFn g_calcShieldOrig = nullptr;
ServerScriptIncomingDamageFn g_scriptDamageHook = nullptr;

struct ServerUnitKey {
    const void* room = nullptr;
    const void* slot = nullptr;
    std::uint32_t rootUnitId = 0;

    bool operator==(const ServerUnitKey& other) const noexcept {
        return room == other.room && slot == other.slot && rootUnitId == other.rootUnitId;
    }
};

struct ServerUnitKeyHash {
    std::size_t operator()(const ServerUnitKey& key) const noexcept {
        const auto h1 = reinterpret_cast<std::uintptr_t>(key.room);
        const auto h2 = reinterpret_cast<std::uintptr_t>(key.slot);
        return h1 ^ (h2 * 1315423911u) ^ (static_cast<std::size_t>(key.rootUnitId) * 2654435761u);
    }
};

struct ServerMantleState {
    std::uint32_t remainingCapacity = 0;
    std::uint32_t lastPostHitHp = 0;
    bool initialized = false;
};

struct ServerHpLockState {
    std::uint32_t lastObservedHp = 0;
    bool initialized = false;
    bool lockedThisLife = false;
};

SRWLOCK g_gateLock = SRWLOCK_INIT;
std::unordered_map<ServerUnitKey, ServerMantleState, ServerUnitKeyHash> g_serverMantles;
std::unordered_map<ServerUnitKey, ServerHpLockState, ServerUnitKeyHash> g_serverHpLocks;

template <typename T>
T ReadPtrAt(std::uintptr_t addr) {
    T val{};
    std::memcpy(&val, reinterpret_cast<const void*>(addr), sizeof(T));
    return val;
}

template <typename T>
void WritePtrAt(std::uintptr_t addr, T val) {
    std::memcpy(reinterpret_cast<void*>(addr), &val, sizeof(T));
}

bool WeaponRegistryReady() {
    if (!g_weaponRegistry || !g_findFn || !g_mapHash || !g_mapCompare) return false;
    const auto* map = static_cast<const std::uint8_t*>(g_weaponRegistry) + 0x18;
    const auto buckets = sdgo::unit_forms::Read32(map + 0x1C);
    return sdgo::unit_forms::Read32(map + 8) == 4 &&
           sdgo::unit_forms::Read32(map + 0x14) == reinterpret_cast<std::uintptr_t>(g_mapHash) &&
           sdgo::unit_forms::Read32(map + 0x18) == reinterpret_cast<std::uintptr_t>(g_mapCompare) &&
           buckets > 0 && buckets <= 1048576u &&
           sdgo::unit_forms::Read32(map + 0x20) != 0;
}

const void* SafeFindWeaponRecord(std::uint32_t weaponId) {
    __try {
        if (!WeaponRegistryReady()) return nullptr;
        const void* record = g_findFn(g_weaponRegistry, weaponId);
        if (!WeaponRegistryReady() || !record) return nullptr;
        return sdgo::unit_forms::Read32(static_cast<const std::uint8_t*>(record)) == weaponId
                   ? record
                   : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool __cdecl TryAuthorizeChargedRangedWeapon(std::uintptr_t ebpVal) {
    if (!ebpVal || g_bundle.holdChargeRules.empty()) return false;

    const auto* baseWeaponDef = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x10);
    const auto* packet = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x1F0);
    const std::uint8_t slotIndex = ReadPtrAt<std::uint8_t>(ebpVal - 0x205);
    auto* activeBank = ReadPtrAt<std::uint8_t*>(ebpVal - 0x1E0);
    if (!baseWeaponDef || !packet || !activeBank || slotIndex > 4) return false;

    const std::uint32_t baseWeaponId = sdgo::unit_forms::Read32(baseWeaponDef);
    const std::uint32_t packetWeaponId = sdgo::unit_forms::Read32(packet + 0x0A);
    const std::uint32_t unitId = sdgo::unit_forms::Read32(activeBank);
    if (!CanAuthorizeChargedRangedWeapon(g_bundle, unitId, slotIndex, baseWeaponId, packetWeaponId)) {
        return false;
    }

    const void* chargedDef = SafeFindWeaponRecord(packetWeaponId);
    if (!chargedDef) return false;

    WritePtrAt<const void*>(ebpVal - 0x10, chargedDef);
    WritePtrAt<void*>(ebpVal - 0x20C, activeBank + static_cast<std::size_t>(slotIndex) * 0x94u + 0x10u);
    return true;
}

__declspec(naked) void RangedWeaponCheckSite() {
    __asm {
        pushfd
        pushad
        push ebp
        call TryAuthorizeChargedRangedWeapon
        add esp, 4
        test al, al
        popad
        jz use_orig_ranged
        popfd
        jmp dword ptr [g_rangedWeaponCont]
    use_orig_ranged:
        popfd
        jmp dword ptr [g_rangedWeaponOrig]
    }
}

bool __cdecl TryAuthorizeFangSteal(std::uintptr_t ebpVal) {
    if (!ebpVal || g_bundle.fangVolleyRules.empty()) return false;

    const auto* weaponDef = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x04);
    const std::uint8_t fangIndex = ReadPtrAt<std::uint8_t>(ebpVal - 0x11);
    const auto* funnelBank = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x30);
    const auto* ownerBank = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x34);
    if (!weaponDef || !funnelBank || !ownerBank || fangIndex >= 6) return false;

    const std::uint32_t ownerUnitId = sdgo::unit_forms::Read32(ownerBank);
    const std::uint32_t weaponId = sdgo::unit_forms::Read32(weaponDef);
    const std::uint8_t weaponKind = weaponDef[0x38];
    const auto* funnelRecord = funnelBank + static_cast<std::size_t>(fangIndex) * 0x17u;
    const std::uint8_t funnelState = funnelRecord[0x13];
    const std::uint32_t currentHijacker = sdgo::unit_forms::Read32(funnelRecord + 0x14);
    const std::uint16_t maxAmmo = ReadPtrAt<std::uint16_t>(reinterpret_cast<std::uintptr_t>(weaponDef) + 0x44);

    return CanAuthorizeFangSteal(g_bundle, ownerUnitId, weaponId, weaponKind, fangIndex,
                                 funnelState, currentHijacker) &&
           CanAuthorizeFangVolleyIndex(g_bundle, ownerUnitId, weaponId, weaponKind, maxAmmo, fangIndex);
}

__declspec(naked) void StealWeaponCheckSite() {
    __asm {
        pushfd
        pushad
        push ebp
        call TryAuthorizeFangSteal
        add esp, 4
        test al, al
        popad
        jz use_orig_steal
        popfd
        jmp dword ptr [g_stealWeaponCont]
    use_orig_steal:
        popfd
        jmp dword ptr [g_stealWeaponOrig]
    }
}

bool CheckVolleyFromPointers(const std::uint8_t* ownerBank, const std::uint8_t* weaponDef, std::uint8_t fangIndex) {
    if (!ownerBank || !weaponDef || g_bundle.fangVolleyRules.empty()) return false;
    const std::uint32_t ownerUnitId = sdgo::unit_forms::Read32(ownerBank);
    const std::uint32_t weaponId = sdgo::unit_forms::Read32(weaponDef);
    const std::uint8_t weaponKind = weaponDef[0x38];
    const std::uint16_t maxAmmo = ReadPtrAt<std::uint16_t>(reinterpret_cast<std::uintptr_t>(weaponDef) + 0x44);
    return CanAuthorizeFangVolleyIndex(g_bundle, ownerUnitId, weaponId, weaponKind, maxAmmo, fangIndex);
}

bool __cdecl TryAuthorizeFangLaunchVolley(std::uintptr_t ebpVal) {
    if (!ebpVal) return false;
    const auto* weaponDef = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x10);
    const auto* packet = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x328F0);
    const auto* ownerBank = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x328B0);
    if (!packet) return false;
    return CheckVolleyFromPointers(ownerBank, weaponDef, packet[0x0E]);
}

bool __cdecl TryAuthorizeFangHitVolley(std::uintptr_t ebpVal) {
    if (!ebpVal) return false;
    const auto* weaponDef = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x0C);
    const std::uint8_t fangIndex = ReadPtrAt<std::uint8_t>(ebpVal - 0x11);
    const auto* ownerBank = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x30);
    return CheckVolleyFromPointers(ownerBank, weaponDef, fangIndex);
}

bool __cdecl TryAuthorizeFangUpdateVolley(std::uintptr_t ebpVal) {
    if (!ebpVal) return false;
    const auto* weaponDef = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x08);
    const auto* packet = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x30);
    const auto* pilot = ReadPtrAt<const std::uint8_t*>(ebpVal - 0x2C);
    const std::uint8_t bankIndex = ReadPtrAt<std::uint8_t>(ebpVal - 0x32);
    if (!packet || !pilot || bankIndex > 1) return false;
    const std::uint8_t slotIndex = pilot[0x33C];
    if (slotIndex > 2) return false;
    const auto* ownerBank =
        pilot + 0x340u + static_cast<std::size_t>(slotIndex) * 0x658u +
        0x64u + static_cast<std::size_t>(bankIndex) * 0x2F0u;
    return CheckVolleyFromPointers(ownerBank, weaponDef, packet[0x0E]);
}

__declspec(naked) void FangLaunchAmmoCheckSite() {
    __asm {
        pushfd
        pushad
        push ebp
        call TryAuthorizeFangLaunchVolley
        add esp, 4
        test al, al
        popad
        jz use_orig_fl
        popfd
        jmp dword ptr [g_fangLaunchCont]
    use_orig_fl:
        popfd
        jmp dword ptr [g_fangLaunchOrig]
    }
}

__declspec(naked) void FangHitAmmoCheckSite() {
    __asm {
        pushfd
        pushad
        push ebp
        call TryAuthorizeFangHitVolley
        add esp, 4
        test al, al
        popad
        jz use_orig_fh
        popfd
        jmp dword ptr [g_fangHitCont]
    use_orig_fh:
        popfd
        jmp dword ptr [g_fangHitOrig]
    }
}

__declspec(naked) void FangUpdateAmmoCheckSite() {
    __asm {
        pushfd
        pushad
        push ebp
        call TryAuthorizeFangUpdateVolley
        add esp, 4
        test al, al
        popad
        jz use_orig_fu
        popfd
        jmp dword ptr [g_fangUpdateCont]
    use_orig_fu:
        popfd
        jmp dword ptr [g_fangUpdateOrig]
    }
}

struct HullSiteFrame {
    void* room = nullptr;
    void* pilot = nullptr;
    void* slot = nullptr;
    void* formBank = nullptr;
    std::uint32_t pilotId = 0;
    std::uint32_t attackerPilotId = 0;
    std::uint32_t attackerUnitId = 0;
    std::uint32_t weaponId = 0;
    std::uint32_t rootUnitId = 0;
    std::uint32_t activeUnitId = 0;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t postShieldDamage = 0;
    std::uint32_t instantKill = 0;
    std::uint8_t rangeType = 0;
    std::uint8_t hitType = 0;
};

std::uint32_t TryReadPilotActiveUnitId(const std::uint8_t* pilot) {
    if (!pilot) return 0;
    __try {
        const std::uint8_t slotIndex = pilot[0x33C];
        if (slotIndex > 2) return 0;
        const auto* slot = pilot + 0x340u + static_cast<std::size_t>(slotIndex) * 0x658u;
        const std::uint32_t active = sdgo::unit_forms::Read32(slot + 0x60);
        if (active > 1) return 0;
        return sdgo::unit_forms::Read32(slot + 0x64u + static_cast<std::size_t>(active) * 0x2F0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool TryReadHullSite(std::uintptr_t ebpVal, HullSiteFrame& out) {
    out = {};
    if (!ebpVal) return false;
    __try {
        out.room = ReadPtrAt<void*>(ebpVal - 0x480);
        auto* pilot = ReadPtrAt<std::uint8_t*>(ebpVal - 0x240);
        auto* targetUnit = ReadPtrAt<std::uint8_t*>(ebpVal - 0x21C);
        auto* formBank = ReadPtrAt<std::uint8_t*>(ebpVal - 0x224);
        const auto* attackerPilot = ReadPtrAt<const std::uint8_t*>(ebpVal + 0x10);
        const auto* weaponDef = ReadPtrAt<const std::uint8_t*>(ebpVal + 0x14);
        if (!out.room || !pilot || !targetUnit || !formBank) return false;
        out.pilot = pilot;
        out.formBank = formBank;
        out.pilotId = sdgo::unit_forms::Read32(pilot);
        out.attackerPilotId = attackerPilot ? sdgo::unit_forms::Read32(attackerPilot) : 0;
        out.attackerUnitId = TryReadPilotActiveUnitId(attackerPilot);
        out.rootUnitId = sdgo::unit_forms::Read32(targetUnit);
        out.hp = sdgo::unit_forms::Read32(targetUnit + 0x34);
        const std::uint32_t maxHp04 = sdgo::unit_forms::Read32(targetUnit + 0x04);
        const std::uint32_t maxHp38 = sdgo::unit_forms::Read32(targetUnit + 0x38);
        out.maxHp = maxHp04 ? maxHp04 : maxHp38;
        out.activeUnitId = sdgo::unit_forms::Read32(formBank);
        out.postShieldDamage = ReadPtrAt<std::uint32_t>(ebpVal + 0x20);
        out.instantKill = ReadPtrAt<std::uint32_t>(ebpVal + 0x2C);
        out.slot = targetUnit;
        if (weaponDef) {
            out.weaponId = sdgo::unit_forms::Read32(weaponDef);
            out.rangeType = weaponDef[0x38];
            out.hitType = weaponDef[0x39];
        }
        return out.rootUnitId != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryWriteHullDamage(std::uintptr_t ebpVal, std::uint32_t value) {
    __try {
        WritePtrAt<std::uint32_t>(ebpVal + 0x20, value);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryWriteInstantKill(std::uintptr_t ebpVal, std::uint32_t value) {
    __try {
        WritePtrAt<std::uint32_t>(ebpVal + 0x2C, value);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadServerSlotLockContext(const void* room, std::uint32_t humanIndex, const void* expectedSlot,
                                  std::uint32_t ownerId, std::uint32_t& rootUnitId,
                                  std::uint32_t& currentUnitId, std::uint32_t& hp, std::uint32_t& maxHp) {
    rootUnitId = 0;
    currentUnitId = 0;
    hp = 0;
    maxHp = 0;
    if (!room || !expectedSlot || humanIndex >= 12 || (ownerId & 0x80000000u)) return false;
    __try {
        const auto* slot = static_cast<const std::uint8_t*>(expectedSlot);
        rootUnitId = sdgo::unit_forms::Read32(slot);
        hp = sdgo::unit_forms::Read32(slot + 0x34);
        maxHp = sdgo::unit_forms::Read32(slot + 0x38);
        const std::uint32_t active = sdgo::unit_forms::Read32(slot + 0x60);
        if (active > 1) return false;
        currentUnitId = sdgo::unit_forms::Read32(slot + 0x64u + static_cast<std::size_t>(active) * 0x2F0u);
        return rootUnitId != 0 && currentUnitId != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsBeamWeaponServer(std::uint8_t rangeType, std::uint8_t hitType) {
    return hitType == 3 && (rangeType == 2 || rangeType == 3 || rangeType == 4);
}

void __cdecl ProcessHullDamageSite(std::uintptr_t ebpVal) {
    const bool hasScriptHook = g_scriptDamageHook != nullptr;
    if (g_bundle.abcMantleRules.empty() && g_bundle.hpFormLockRules.empty() && !hasScriptHook) return;
    HullSiteFrame f{};
    if (!TryReadHullSite(ebpVal, f)) return;

    const ServerUnitKey key{f.room, f.slot, f.rootUnitId};
    std::uint32_t finalDamage = f.postShieldDamage;
    bool clearInstantKill = false;

    const auto* mantleRule = g_bundle.FindAbcMantle(f.activeUnitId);
    const auto* lockRule = g_bundle.FindHpFormLock(f.rootUnitId);

    const bool npcSuicide = f.instantKill != 0 && (f.pilotId & 0x80000000u) != 0;
    const bool isBeam = IsBeamWeaponServer(f.rangeType, f.hitType);

    if (mantleRule || lockRule) {
        AcquireSRWLockExclusive(&g_gateLock);
        if (mantleRule) {
            ServerMantleState& mState = g_serverMantles[key];
            const bool respawned =
                !mState.initialized ||
                (mState.lastPostHitHp == 0 && f.hp > 0) ||
                (f.maxHp > 0 && f.hp == f.maxHp && mState.lastPostHitHp < f.maxHp);
            if (respawned) {
                mState.remainingCapacity = mantleRule->maxCapacity;
                mState.initialized = true;
            }
            if (f.instantKill == 0 && f.postShieldDamage > 0) {
                const std::uint8_t beamPiercePercent =
                    ResolveServerBeamPiercePercent(g_bundle, f.attackerUnitId, f.weaponId);
                const AbcMantleDamageDecision d = ComputeServerAbcMantleHullDamage(
                    mantleRule, mState.remainingCapacity, isBeam, f.postShieldDamage, beamPiercePercent);
                mState.remainingCapacity = d.newRemainingCapacity;
                finalDamage = d.finalHullDamage;
            }
            mState.lastPostHitHp = npcSuicide ? 0 : (f.hp > finalDamage ? f.hp - finalDamage : 0);
        }
        if (lockRule) {
            ServerHpLockState& lState = g_serverHpLocks[key];
            const std::uint32_t postHp = npcSuicide ? 0 : (f.hp > finalDamage ? f.hp - finalDamage : 0);
            const bool respawned =
                !lState.initialized ||
                (lState.lastObservedHp == 0 && f.hp > 0) ||
                (f.maxHp > 0 && f.hp == f.maxHp && lState.lastObservedHp < f.maxHp);
            if (respawned) {
                lState.lockedThisLife = false;
                lState.initialized = true;
            }
            if (postHp == 0) {
                lState.lockedThisLife = false;
            } else if (f.maxHp > 0 &&
                       static_cast<std::uint64_t>(postHp) * 100ull <=
                           static_cast<std::uint64_t>(f.maxHp) * static_cast<std::uint64_t>(lockRule->thresholdPercent)) {
                lState.lockedThisLife = true;
            }
            lState.lastObservedHp = postHp;
        }
        ReleaseSRWLockExclusive(&g_gateLock);
    }

    if (hasScriptHook && !npcSuicide) {
        bool scriptClearIk = false;
        if (g_scriptDamageHook(f.room, f.pilot, f.slot, f.formBank, f.attackerPilotId, f.weaponId,
                               f.rangeType, f.hitType, f.hp, f.maxHp, f.instantKill != 0,
                               finalDamage, scriptClearIk)) {
            if (scriptClearIk) clearInstantKill = true;
        }
    }

    if (clearInstantKill && f.instantKill != 0) {
        TryWriteInstantKill(ebpVal, 0);
    }
    if (finalDamage != f.postShieldDamage && (f.instantKill == 0 || clearInstantKill)) {
        TryWriteHullDamage(ebpVal, finalDamage);
    }
}

__declspec(naked) void HullDamageSite() {
    __asm {
        pushfd
        pushad
        push ebp
        call ProcessHullDamageSite
        add esp, 4
        popad
        popfd
        jmp dword ptr [g_hullDamageOrig]
    }
}

} // namespace

bool CanAuthorizeChargedRangedWeapon(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                                     std::uint32_t unitId,
                                     std::uint32_t slotIndex,
                                     std::uint32_t baseWeaponId,
                                     std::uint32_t packetWeaponId) {
    if (unitId == 0 || slotIndex > 4 || baseWeaponId == 0 || packetWeaponId == 0 ||
        baseWeaponId == packetWeaponId) {
        return false;
    }
    const auto* rule = bundle.FindHoldCharge(unitId, slotIndex);
    return rule != nullptr &&
           rule->requiredHoldUpdates > 0 &&
           rule->baseWeaponId == baseWeaponId &&
           rule->chargedWeaponId == packetWeaponId;
}

bool CanAuthorizeFangSteal(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                           std::uint32_t ownerUnitId,
                           std::uint32_t weaponId,
                           std::uint8_t weaponKind,
                           std::uint8_t fangIndex,
                           std::uint8_t funnelState,
                           std::uint32_t currentHijackerPilotId) {
    if (weaponKind != 5 || fangIndex >= 6 || funnelState != 5 || currentHijackerPilotId != 0) {
        return false;
    }
    const auto* rule = bundle.FindFangVolley(ownerUnitId, weaponId);
    return rule != nullptr && rule->feature39Hijackable != 0;
}

bool CanAuthorizeFangVolleyIndex(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                                 std::uint32_t ownerUnitId,
                                 std::uint32_t weaponId,
                                 std::uint8_t weaponKind,
                                 std::uint16_t weaponMaxAmmo,
                                 std::uint8_t fangIndex) {
    if (weaponKind != 5 || fangIndex >= 6) return false;
    const auto* rule = bundle.FindFangVolley(ownerUnitId, weaponId);
    if (!rule) return false;
    const std::uint32_t limit = (std::min)(6u, (std::max)(static_cast<std::uint32_t>(weaponMaxAmmo),
                                                          rule->volleyCount));
    return static_cast<std::uint32_t>(fangIndex) < limit;
}

std::uint32_t __fastcall CalcShieldDamageDetour(
    void* self, void* /*edx*/, void* formBank, const void* weaponDef, std::uint32_t unk,
    std::uint32_t damage, void* targetPilot, void* attackerPilot) {
    if (damage > 0 && weaponDef && !g_bundle.holdChargeRules.empty()) {
        std::uint32_t weaponId = 0;
        __try {
            weaponId = sdgo::unit_forms::Read32(static_cast<const std::uint8_t*>(weaponDef));
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            weaponId = 0;
        }
        const std::uint32_t attackerUnitId = TryReadPilotActiveUnitId(
            static_cast<const std::uint8_t*>(attackerPilot));
        if (ShouldBypassServerShield(g_bundle, attackerUnitId, weaponId)) {
            return damage;
        }
    }
    return g_calcShieldOrig(self, formBank, weaponDef, unk, damage, targetPilot, attackerPilot);
}

bool ShouldBypassServerShield(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                              std::uint32_t attackerUnitId,
                              std::uint32_t weaponId) {
    const auto* rule = bundle.FindChargedPierce(attackerUnitId, weaponId);
    return rule != nullptr && rule->chargedPierceShield != 0;
}

std::uint8_t ResolveServerBeamPiercePercent(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                                            std::uint32_t attackerUnitId,
                                            std::uint32_t weaponId) {
    const auto* rule = bundle.FindChargedPierce(attackerUnitId, weaponId);
    if (!rule) return 0;
    return (std::min)(static_cast<std::uint8_t>(100u), rule->chargedBeamPiercePercent);
}

AbcMantleDamageDecision ComputeServerAbcMantleHullDamage(
    const sdgo::combat_mechanics::AbcMantleRule* rule,
    std::uint32_t remainingCapacity,
    bool isBeamWeapon,
    std::uint32_t postShieldHullDamage,
    std::uint8_t beamPiercePercent) {

    AbcMantleDamageDecision out{};
    out.newRemainingCapacity = remainingCapacity;
    out.finalHullDamage = postShieldHullDamage;
    out.mantleActiveBeforeHit = remainingCapacity > 0;
    if (!rule || !isBeamWeapon || remainingCapacity == 0 || postShieldHullDamage == 0) {
        return out;
    }
    const std::uint8_t pierce = (std::min)(static_cast<std::uint8_t>(100u), beamPiercePercent);
    if (pierce == 100u) {
        return out;
    }
    const std::uint32_t effectivePoolInput =
        (pierce == 0u)
            ? postShieldHullDamage
            : static_cast<std::uint32_t>(
                  (static_cast<std::uint64_t>(postShieldHullDamage) * static_cast<std::uint64_t>(100u - pierce) + 50ull) / 100ull);
    const std::uint32_t absorbed = (std::min)(remainingCapacity, effectivePoolInput);
    out.absorbedDamage = absorbed;
    out.newRemainingCapacity = remainingCapacity - absorbed;
    out.mantleBrokenOnHit = (out.newRemainingCapacity == 0);
    const double factor = std::clamp(static_cast<double>(rule->beamDamageFactor), 0.0, 10.0);
    const std::uint64_t scaledAbsorbed64 = static_cast<std::uint64_t>(
        (std::max<long long>)(0ll, std::llround(static_cast<double>(absorbed) * factor)));
    const std::uint64_t total64 = scaledAbsorbed64 + static_cast<std::uint64_t>(postShieldHullDamage - absorbed);
    out.finalHullDamage = static_cast<std::uint32_t>(
        (std::min<std::uint64_t>)(total64, (std::numeric_limits<std::uint32_t>::max)()));
    return out;
}

bool EvaluateServerHpFormLockTransition(
    const sdgo::combat_mechanics::HpFormLockRule* rule,
    bool& lockedThisLife,
    bool initialized,
    std::uint32_t lastPostHitHp,
    std::uint32_t hp,
    std::uint32_t maxHp,
    std::uint32_t currentUnitId,
    std::uint32_t targetUnitId) {

    if (!rule || hp == 0 || maxHp == 0) {
        lockedThisLife = false;
        return false;
    }
    const bool respawned =
        !initialized ||
        lastPostHitHp == 0 ||
        (hp == maxHp && lastPostHitHp < maxHp);
    if (respawned) {
        lockedThisLife = false;
    }
    const bool lowHp =
        static_cast<std::uint64_t>(hp) * 100ull <=
        static_cast<std::uint64_t>(maxHp) * static_cast<std::uint64_t>(rule->thresholdPercent);
    if (rule->lockPerLife != 0) {
        if (lowHp) lockedThisLife = true;
    } else {
        lockedThisLife = lowHp;
    }
    return lockedThisLife &&
           targetUnitId == rule->lowHpFormUnitId &&
           (currentUnitId == rule->rootUnitId || currentUnitId == rule->returnFormUnitId);
}

bool IsServerHpFormTransitionBlocked(
    const void* room,
    std::uint32_t humanIndex,
    const void* expectedSlot,
    std::uint32_t ownerId,
    std::uint32_t targetUnitId) {

    if (g_bundle.hpFormLockRules.empty()) return false;
    std::uint32_t rootUnitId = 0;
    std::uint32_t currentUnitId = 0;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    if (!TryReadServerSlotLockContext(room, humanIndex, expectedSlot, ownerId,
                                      rootUnitId, currentUnitId, hp, maxHp)) {
        return false;
    }
    const auto* rule = g_bundle.FindHpFormLock(rootUnitId);
    if (!rule) return false;

    const ServerUnitKey key{room, expectedSlot, rootUnitId};
    AcquireSRWLockExclusive(&g_gateLock);
    ServerHpLockState& state = g_serverHpLocks[key];
    const bool blocked = EvaluateServerHpFormLockTransition(
        rule, state.lockedThisLife, state.initialized, state.lastObservedHp,
        hp, maxHp, currentUnitId, targetUnitId);
    state.initialized = true;
    state.lastObservedHp = hp;
    ReleaseSRWLockExclusive(&g_gateLock);
    return blocked;
}

void SetServerScriptIncomingDamageHook(ServerScriptIncomingDamageFn fn) noexcept {
    g_scriptDamageHook = fn;
}

bool InstallCombatMechanicsGate(const SdgoApi* api, SdgoMod* mod,
                                const std::wstring& authorityPath,
                                std::string& error) {
    g_bundle.Clear();
    const DWORD attrs = GetFileAttributesW(authorityPath.c_str());
    const bool hasFile = (attrs != INVALID_FILE_ATTRIBUTES);
    if (hasFile && !g_bundle.Load(authorityPath, error, 0)) {
        return false;
    }
    const bool hasScripts = g_scriptDamageHook != nullptr;
    if (g_bundle.Empty() && !hasScripts) return true;
    if (!api || !api->host_base) return true;
    if (!api->HookSite || api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite)) {
        error = "unit-combat-mechanics authority requires SdgoApi::HookSite";
        return false;
    }

    if (g_bundle.Empty()) {
        if (!api->HookSite(mod, "unit_catalog_server.hull_damage_site",
                           reinterpret_cast<void*>(&HullDamageSite), &g_hullDamageOrig)) {
            error = "failed to install BattleServer hull damage site hook for unit scripts";
            return false;
        }
        return true;
    }

    g_weaponRegistry = api->Symbol(mod, "unit_form.weapon_registry");
    g_findFn = reinterpret_cast<WeaponFindFn>(api->Symbol(mod, "unit_form.find"));
    g_mapHash = api->Symbol(mod, "unit_form.hash");
    g_mapCompare = api->Symbol(mod, "unit_form.compare");
    g_rangedWeaponCont = api->Symbol(mod, "unit_catalog_server.ranged_weapon_continue");
    g_stealWeaponCont = api->Symbol(mod, "unit_catalog_server.steal_weapon_continue");
    g_fangLaunchCont = api->Symbol(mod, "unit_catalog_server.fang_launch_ammo_continue");
    g_fangHitCont = api->Symbol(mod, "unit_catalog_server.fang_hit_ammo_continue");
    g_fangUpdateCont = api->Symbol(mod, "unit_catalog_server.fang_update_ammo_continue");

    if (!g_weaponRegistry || !g_findFn || !g_mapHash || !g_mapCompare ||
        !g_rangedWeaponCont || !g_stealWeaponCont ||
        !g_fangLaunchCont || !g_fangHitCont || !g_fangUpdateCont) {
        error = "required BattleServer symbols for combat mechanics gate are unavailable";
        return false;
    }

    if (!api->HookSite(mod, "unit_catalog_server.ranged_weapon_check",
                       reinterpret_cast<void*>(&RangedWeaponCheckSite), &g_rangedWeaponOrig) ||
        !api->HookSite(mod, "unit_catalog_server.steal_weapon_check",
                       reinterpret_cast<void*>(&StealWeaponCheckSite), &g_stealWeaponOrig) ||
        !api->HookSite(mod, "unit_catalog_server.fang_launch_ammo_check",
                       reinterpret_cast<void*>(&FangLaunchAmmoCheckSite), &g_fangLaunchOrig) ||
        !api->HookSite(mod, "unit_catalog_server.fang_hit_ammo_check",
                       reinterpret_cast<void*>(&FangHitAmmoCheckSite), &g_fangHitOrig) ||
        !api->HookSite(mod, "unit_catalog_server.fang_update_ammo_check",
                       reinterpret_cast<void*>(&FangUpdateAmmoCheckSite), &g_fangUpdateOrig) ||
        !api->HookSite(mod, "unit_catalog_server.hull_damage_site",
                       reinterpret_cast<void*>(&HullDamageSite), &g_hullDamageOrig) ||
        !api->HookCode(mod, "unit_catalog_server.calc_shield_damage",
                       reinterpret_cast<void*>(&CalcShieldDamageDetour),
                       reinterpret_cast<void**>(&g_calcShieldOrig))) {
        error = "failed to install BattleServer combat mechanics hooks";
        return false;
    }
    return true;
}

} // namespace unit_catalog_server
