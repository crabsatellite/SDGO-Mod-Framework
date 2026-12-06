#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "combat_mechanics_gate.h"
#include "combat_mechanics_runtime.h"
#include "sdgo/unit_combat_mechanics.h"

namespace {

using namespace sdgo::combat_mechanics;
using namespace sdgo::combat_mechanics_client;

CombatMechanicsBundle MakeSampleBundle(std::uint32_t catalogHash) {
    CombatMechanicsBundle bundle;
    bundle.catalogHash = catalogHash;

    HoldChargeRule hold{};
    hold.unitId = 15001;
    hold.slotIndex = 2;
    hold.baseWeaponId = 40001;
    hold.chargedWeaponId = 40002;
    hold.requiredHoldUpdates = 70;
    hold.singleCartridgeBurst = 1;
    bundle.holdChargeRules.push_back(hold);

    HoldChargeRule burstOnly{};
    burstOnly.unitId = 15002;
    burstOnly.slotIndex = 1;
    burstOnly.baseWeaponId = 40010;
    burstOnly.chargedWeaponId = 40010;
    burstOnly.requiredHoldUpdates = 0;
    burstOnly.singleCartridgeBurst = 1;
    bundle.holdChargeRules.push_back(burstOnly);

    FangVolleyRule fang{};
    fang.unitId = 15001;
    fang.weaponId = 55001;
    fang.volleyCount = 2;
    fang.blockRelaunchWhileActive = 1;
    fang.feature39Hijackable = 1;
    bundle.fangVolleyRules.push_back(fang);

    AbcMantleRule abc{};
    abc.unitId = 15003;
    abc.maxCapacity = 5000;
    abc.beamDamageFactor = 0.0f;
    std::snprintf(abc.cloakNodeName, sizeof(abc.cloakNodeName), "MANTLE_NODE");
    bundle.abcMantleRules.push_back(abc);

    HpFormLockRule hpLock{};
    hpLock.rootUnitId = 15004;
    hpLock.lowHpFormUnitId = 15005;
    hpLock.returnFormUnitId = 15004;
    hpLock.thresholdPercent = 30;
    hpLock.lockPerLife = 1;
    bundle.hpFormLockRules.push_back(hpLock);

    SkillWeaponScaleRule scale{};
    scale.unitId = 15006;
    scale.skillId = 74001;
    scale.slotIndex = 2;
    scale.weaponId = 40020;
    scale.minHpPercent = 50;
    scale.bonusDamage = 180;
    scale.bonusAmmo = 1;
    bundle.skillWeaponScaleRules.push_back(scale);

    return bundle;
}

void TestBundleRoundTripAndValidation() {
    const CombatMechanicsBundle source = MakeSampleBundle(0x12345678u);
    const std::vector<std::uint8_t> encoded = source.Encode();

    CombatMechanicsBundle parsed;
    std::string error;
    assert(parsed.Parse(encoded, error, 0x12345678u));
    assert(parsed.holdChargeRules.size() == 2);
    assert(parsed.fangVolleyRules.size() == 1);
    assert(parsed.abcMantleRules.size() == 1);
    assert(parsed.hpFormLockRules.size() == 1);
    assert(parsed.skillWeaponScaleRules.size() == 1);

    assert(!parsed.Parse(encoded, error, 0x99999999u));

    std::vector<std::uint8_t> tampered = encoded;
    tampered.back() ^= 0xFFu;
    assert(!parsed.Parse(tampered, error, 0x12345678u));

    CombatMechanicsBundle invalid = source;
    invalid.holdChargeRules[0].requiredHoldUpdates = 5000;
    assert(!parsed.Parse(invalid.Encode(), error, 0x12345678u));

    invalid = source;
    invalid.fangVolleyRules[0].volleyCount = 9;
    assert(!parsed.Parse(invalid.Encode(), error, 0x12345678u));

    invalid = source;
    invalid.hpFormLockRules[0].thresholdPercent = 100;
    assert(!parsed.Parse(invalid.Encode(), error, 0x12345678u));
}

void TestHoldChargeAndVolleyStateMachine() {
    const CombatMechanicsBundle bundle = MakeSampleBundle(0x12345678u);
    const HoldChargeRule* rule = bundle.FindHoldCharge(15001, 2);
    assert(rule != nullptr);

    const int fakeUnit = 1;
    const int fakeSlot = 2;
    const int baseWeapon = 3;
    const int chargedWeapon = 4;

    HoldChargeState state{};
    // Tap (< 70 updates) fires baseWeaponPtr on release.
    for (int i = 0; i < 10; ++i) {
        const HoldTickDecision d = StepHoldCharge(
            state, rule, &fakeUnit, 15001, 2, &fakeSlot,
            &baseWeapon, &chargedWeapon, true, 1, i == 0, true);
        assert(d.maskInput);
        assert(!d.forcePressEdge);
    }
    HoldTickDecision tapRelease = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &baseWeapon, &chargedWeapon, true, 1, false, false);
    assert(tapRelease.forcePressEdge);
    assert(!tapRelease.swapWeapon);
    assert(state.phase == 2);

    // Next idle restores cleanly when pending expires or after busy->idle.
    state.phase = 3;
    HoldTickDecision afterCast = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &baseWeapon, &chargedWeapon, true, 1, false, false);
    assert(!afterCast.maskInput);
    assert(state.phase == 0);

    // Full 70-update hold swaps to chargedWeaponPtr on release, holds through cast, then restores.
    for (int i = 0; i < 72; ++i) {
        const HoldTickDecision d = StepHoldCharge(
            state, rule, &fakeUnit, 15001, 2, &fakeSlot,
            &baseWeapon, &chargedWeapon, true, 1, i == 0, true);
        assert(d.maskInput);
    }
    assert(state.holdUpdates == 70);
    HoldTickDecision chargedRelease = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &baseWeapon, &chargedWeapon, true, 1, false, false);
    assert(chargedRelease.forcePressEdge);
    assert(chargedRelease.swapWeapon);
    assert(chargedRelease.swapTargetPtr == &chargedWeapon);

    // Busy frames retain charged payload and mask input.
    state.phase = 3;
    HoldTickDecision busy = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &chargedWeapon, &chargedWeapon, false, 1, false, false);
    assert(busy.maskInput);
    assert(!busy.swapWeapon);

    // First idle frame restores baseWeaponPtr.
    HoldTickDecision restore = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &chargedWeapon, &chargedWeapon, true, 0, false, false);
    assert(restore.swapWeapon);
    assert(restore.swapTargetPtr == &baseWeapon);
    assert(state.phase == 0);

    // Burst-only rule never delays input.
    const HoldChargeRule* burstOnly = bundle.FindHoldCharge(15002, 1);
    assert(burstOnly != nullptr);
    HoldTickDecision burstTick = StepHoldCharge(
        state, burstOnly, &fakeUnit, 15002, 1, &fakeSlot,
        &baseWeapon, nullptr, true, 2, true, true);
    assert(!burstTick.maskInput);
    assert(!burstTick.forcePressEdge);
    assert(!burstTick.swapWeapon);

    // Sequential Fang volley indexing.
    HoldChargeState fangState{};
    assert(NextFangVolleyIndex(fangState, 2) == 0);
    assert(NextFangVolleyIndex(fangState, 2) == 1);
    assert(NextFangVolleyIndex(fangState, 2) == 0);
    assert(NextFangVolleyIndex(fangState, 2) == 1);
}

void TestServerGates() {
    const CombatMechanicsBundle bundle = MakeSampleBundle(0u);
    assert(unit_catalog_server::CanAuthorizeChargedRangedWeapon(bundle, 15001, 2, 40001, 40002));
    assert(!unit_catalog_server::CanAuthorizeChargedRangedWeapon(bundle, 15001, 2, 40001, 40099));
    assert(!unit_catalog_server::CanAuthorizeChargedRangedWeapon(bundle, 15001, 1, 40001, 40002));
    assert(!unit_catalog_server::CanAuthorizeChargedRangedWeapon(bundle, 15002, 1, 40010, 40010));

    assert(unit_catalog_server::CanAuthorizeFangSteal(bundle, 15001, 55001, 5, 0, 5, 0));
    assert(unit_catalog_server::CanAuthorizeFangSteal(bundle, 15001, 55001, 5, 1, 5, 0));
    assert(unit_catalog_server::CanAuthorizeFangVolleyIndex(bundle, 15001, 55001, 5, 1, 1));
    assert(!unit_catalog_server::CanAuthorizeFangVolleyIndex(bundle, 15001, 55001, 5, 1, 2));
    assert(!unit_catalog_server::CanAuthorizeFangSteal(bundle, 15001, 55001, 4, 0, 5, 0));
    assert(!unit_catalog_server::CanAuthorizeFangSteal(bundle, 15001, 55001, 5, 0, 4, 0));
    assert(!unit_catalog_server::CanAuthorizeFangSteal(bundle, 15001, 55001, 5, 0, 5, 99));
    assert(!unit_catalog_server::CanAuthorizeFangSteal(bundle, 15001, 55999, 5, 0, 5, 0));
}

} // namespace

int main() {
    TestBundleRoundTripAndValidation();
    TestHoldChargeAndVolleyStateMachine();
    TestServerGates();
    return 0;
}
