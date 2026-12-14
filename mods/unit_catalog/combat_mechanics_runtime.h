#pragma once

#include <cstdint>
#include <string>

#include "sdgo/sdgo_api.h"
#include "sdgo/unit_combat_mechanics.h"

namespace sdgo::combat_mechanics_client {

using GridData = void*(__cdecl*)();
using GridFind = bool(__thiscall*)(void*, const std::uint8_t**, std::uint32_t, int, char);

enum class ChargeVisualStage : std::uint8_t {
    None = 0,
    Charging = 1,
    Ready = 2,
};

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
    ChargeVisualStage visualStage = ChargeVisualStage::None;
};

struct HoldTickDecision {
    bool maskInput = false;
    bool forcePressEdge = false;
    bool swapWeapon = false;
    const void* swapTargetPtr = nullptr;
    bool visualStageChanged = false;
    ChargeVisualStage visualStage = ChargeVisualStage::None;
    bool playChargeSound = false;
    bool playReadySound = false;
    bool stopChargeSounds = false;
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

struct SkillScaleTransition {
    bool active = false;
    bool swapWeapon = false;
    const void* targetWeaponPtr = nullptr;
    bool updateAmmo = false;
    std::int16_t newAmmo = 0;
};

struct HpFormLockState {
    bool lockedThisLife = false;
    bool wasAlive = false;
};

struct MantleClientState {
    std::uint32_t remainingCapacity = 0;
    std::int32_t lastHp = 0;
    bool initialized = false;
    bool wasAlive = false;
    bool nodesHidden = false;
    const void* lastModelPtr = nullptr;
};

SkillScaleTransition ComputeSkillScaleAmmoTransition(
    const combat_mechanics::SkillWeaponScaleRule& rule,
    bool skillActive,
    std::int32_t hp,
    std::int32_t maxHp,
    std::int16_t currentAmmo,
    std::uint16_t baseMaxAmmo,
    const void* currentWeaponPtr,
    const void* baseWeaponPtr,
    const void* scaledWeaponPtr);

bool StepHpFormLock(
    HpFormLockState& state,
    const combat_mechanics::HpFormLockRule* rule,
    bool alive,
    std::int32_t hp,
    std::int32_t maxHp);

bool IsHpFormTransitionBlocked(
    const combat_mechanics::HpFormLockRule* rule,
    const HpFormLockState& state,
    std::uint32_t currentUnitId,
    std::uint32_t targetUnitId);

std::uint32_t DesiredHpFormReturnTarget(
    const combat_mechanics::HpFormLockRule* rule,
    const HpFormLockState& state,
    std::uint32_t currentUnitId);

std::uint8_t ComputeEffectiveBeamPierce(std::uint8_t existingPiercePercent,
                                       std::uint8_t rulePiercePercent) noexcept;

std::uint32_t ApplyMantleHitClient(
    MantleClientState& state,
    const combat_mechanics::AbcMantleRule* rule,
    std::int32_t hp,
    std::int32_t maxHp,
    bool alive,
    bool isBeamWeapon,
    std::uint32_t damage,
    std::uint8_t beamPiercePercent = 0);

struct ClientScriptHooks {
    void (*observeUnit)(std::uint8_t* unit) = nullptr;
    bool (*isSlotBlocked)(std::uint8_t* unit, std::uint32_t slotIndexZeroBased) = nullptr;
    bool (*canTransform)(std::uint8_t* unit, std::uint32_t fromUnitId,
                         std::uint32_t toUnitId, bool isManual) = nullptr;
};

void SetClientScriptHooks(const ClientScriptHooks& hooks) noexcept;

bool Attach(const SdgoApi* api, SdgoMod* mod,
            const std::wstring& primaryDir, std::uint32_t primaryCatalogHash,
            const std::wstring& presetDir, std::uint32_t presetCatalogHash,
            GridData gridData, GridFind gridFind,
            bool hookFormSend = false);
bool Enabled();
void Tick();
void Forget(const void* unit);
bool IsFormTransitionBlocked(const void* unit, std::uint32_t currentUnitId, std::uint32_t targetUnitId);
std::uint32_t DesiredReturnForm(const void* unit, std::uint32_t currentUnitId);

} // namespace sdgo::combat_mechanics_client
