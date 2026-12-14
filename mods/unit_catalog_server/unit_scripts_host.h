#pragma once

#include <cstdint>
#include <string>

#include "sdgo/sdgo_api.h"
#include "sdgo/skill_identity.h"
#include "sdgo/unit_script_vm.h"

namespace unit_catalog_server {

bool InstallUnitScriptsHost(const SdgoApi* api, SdgoMod* mod,
                            const std::wstring& authorityPath,
                            const sdgo::skill_identity::Lookup* skillLookup,
                            std::string& error);

bool UnitScriptsEnabled() noexcept;

bool EvaluateServerScriptIncomingDamage(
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

bool IsServerScriptTransformBlocked(
    const void* room,
    std::uint32_t humanIndex,
    const void* slot,
    std::uint32_t ownerId,
    std::uint32_t currentUnitId,
    std::uint32_t targetUnitId,
    bool isManual);

void NotifyServerScriptFormCommitted(
    void* room,
    std::uint32_t humanIndex,
    std::uint32_t rootUnitId,
    std::uint32_t fromUnitId,
    std::uint32_t toUnitId);

void NotifyServerScriptRoomReleased(const void* room);

SdgoUnitScriptsStateV1 ReadServerUnitScriptsState() noexcept;

} // namespace unit_catalog_server
