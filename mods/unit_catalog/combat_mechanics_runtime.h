#pragma once

#include <cstdint>
#include <string>

#include "sdgo/sdgo_api.h"
#include "sdgo/unit_combat_mechanics.h"

namespace sdgo::combat_mechanics_client {

using GridData = void*(__cdecl*)();
using GridFind = bool(__thiscall*)(void*, const std::uint8_t**, std::uint32_t, int, char);

/// Pure hold-release and volley state tracked per attack FSM for unit testing and runtime execution.
struct HoldChargeState {
    const void* unit = nullptr;
    std::uint32_t unitId = 0;
    std::uint32_t slotIndex = 0;
    const void* liveSlotPtr = nullptr;
    const void* baseWeaponPtr = nullptr;
    const void* chargedWeaponPtr = nullptr;
    const void* lastSwapWeaponPtr = nullptr;
    std::uint32_t holdUpdates = 0;
    std::uint32_t pendingUpdates = 0;
    std::uint32_t phase = 0; // 0=idle, 1=holding, 2=release_queued, 3=cast_busy
    std::uint32_t volleySeq = 0;
    std::uint32_t ammoDecrementsInCast = 0;
    bool activeSingleCartridgeBurst = false;
};

struct HoldTickDecision {
    bool maskInput = false;
    bool forcePressEdge = false;
    bool swapWeapon = false;
    const void* swapTargetPtr = nullptr;
};

HoldTickDecision StepHoldCharge(
    HoldChargeState& state,
    const combat_mechanics::HoldChargeRule* rule,
    const void* unit,
    std::uint32_t unitId,
    std::uint32_t slotIndex,
    const void* liveSlotPtr,
    const void* currentSlotWeaponPtr,
    const void* resolvedChargedWeaponPtr,
    bool fsmIdle,
    std::int16_t ammo,
    bool pressEdge,
    bool held);

std::uint32_t NextFangVolleyIndex(HoldChargeState& state, std::uint32_t volleyCount);

bool Attach(const SdgoApi* api, SdgoMod* mod,
            const std::wstring& primaryDir, std::uint32_t primaryCatalogHash,
            const std::wstring& presetDir, std::uint32_t presetCatalogHash,
            GridData gridData, GridFind gridFind);
bool Enabled();
void Tick();
void Forget(const void* unit);

} // namespace sdgo::combat_mechanics_client
