#pragma once

#include <cstdint>
#include <string>

#include "sdgo/sdgo_api.h"
#include "sdgo/unit_combat_mechanics.h"

namespace unit_catalog_server {

/// Pure authorization helpers exercised by both live server hooks and offline unit tests.
bool CanAuthorizeChargedRangedWeapon(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                                     std::uint32_t unitId,
                                     std::uint32_t slotIndex,
                                     std::uint32_t baseWeaponId,
                                     std::uint32_t packetWeaponId);

bool CanAuthorizeFangSteal(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                           std::uint32_t ownerUnitId,
                           std::uint32_t weaponId,
                           std::uint8_t weaponKind,
                           std::uint8_t fangIndex,
                           std::uint8_t funnelState,
                           std::uint32_t currentHijackerPilotId);

bool CanAuthorizeFangVolleyIndex(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                                 std::uint32_t ownerUnitId,
                                 std::uint32_t weaponId,
                                 std::uint8_t weaponKind,
                                 std::uint16_t weaponMaxAmmo,
                                 std::uint8_t fangIndex);

struct AbcMantleDamageDecision {
    std::uint32_t newRemainingCapacity = 0;
    std::uint32_t absorbedDamage = 0;
    std::uint32_t finalHullDamage = 0;
    bool mantleActiveBeforeHit = false;
    bool mantleBrokenOnHit = false;
};

bool ShouldBypassServerShield(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                              std::uint32_t attackerUnitId,
                              std::uint32_t weaponId);

std::uint8_t ResolveServerBeamPiercePercent(const sdgo::combat_mechanics::CombatMechanicsBundle& bundle,
                                            std::uint32_t attackerUnitId,
                                            std::uint32_t weaponId);

AbcMantleDamageDecision ComputeServerAbcMantleHullDamage(
    const sdgo::combat_mechanics::AbcMantleRule* rule,
    std::uint32_t remainingCapacity,
    bool isBeamWeapon,
    std::uint32_t postShieldHullDamage,
    std::uint8_t beamPiercePercent = 0);

bool EvaluateServerHpFormLockTransition(
    const sdgo::combat_mechanics::HpFormLockRule* rule,
    bool& lockedThisLife,
    bool initialized,
    std::uint32_t lastPostHitHp,
    std::uint32_t hp,
    std::uint32_t maxHp,
    std::uint32_t currentUnitId,
    std::uint32_t targetUnitId);

bool IsServerHpFormTransitionBlocked(
    const void* room,
    std::uint32_t humanIndex,
    const void* expectedSlot,
    std::uint32_t ownerId,
    std::uint32_t targetUnitId);

using ServerScriptIncomingDamageFn = bool(*)(
    void* room,
    void* targetPilot,
    void* targetUnit,
    void* formBank,
    std::uint32_t attackerPilotId,
    std::uint32_t weaponId,
    std::uint8_t rangeType,
    std::uint8_t hitType,
    std::uint32_t hp,
    std::uint32_t maxHp,
    bool instantKill,
    std::uint32_t& inOutDamage,
    bool& outClearInstantKill);

void SetServerScriptIncomingDamageHook(ServerScriptIncomingDamageFn fn) noexcept;

bool InstallCombatMechanicsGate(const SdgoApi* api, SdgoMod* mod,
                                const std::wstring& authorityPath,
                                std::string& error);

} // namespace unit_catalog_server
