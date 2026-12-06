#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "combat_mechanics_gate.h"
#include "sdgo/native_unit_form_bank.h"

namespace unit_catalog_server {

namespace {

using namespace sdgo::combat_mechanics;
using WeaponFindFn = const void*(__thiscall*)(void* registry, std::uint32_t id);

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

bool InstallCombatMechanicsGate(const SdgoApi* api, SdgoMod* mod,
                                const std::wstring& authorityPath,
                                std::string& error) {
    g_bundle.Clear();
    const DWORD attrs = GetFileAttributesW(authorityPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if (!g_bundle.Load(authorityPath, error, 0)) {
        return false;
    }
    if (g_bundle.Empty()) return true;
    if (!api || !api->host_base) return true;
    if (!api->HookSite || api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite)) {
        error = "unit-combat-mechanics authority requires SdgoApi::HookSite";
        return false;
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
                       reinterpret_cast<void*>(&FangUpdateAmmoCheckSite), &g_fangUpdateOrig)) {
        error = "failed to install BattleServer combat mechanics site hooks";
        return false;
    }
    return true;
}

} // namespace unit_catalog_server
