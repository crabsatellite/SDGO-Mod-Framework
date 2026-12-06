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

bool InstallCombatMechanicsGate(const SdgoApi* api, SdgoMod* mod,
                                const std::wstring& authorityPath,
                                std::string& error);

} // namespace unit_catalog_server
