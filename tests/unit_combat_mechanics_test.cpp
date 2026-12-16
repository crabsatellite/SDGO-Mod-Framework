#ifdef NDEBUG
#undef NDEBUG
#endif
#include <windows.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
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
    hold.chargedBeamPiercePercent = 100;
    hold.chargedPierceShield = 1;
    hold.chargeEffectScale = 1.25f;
    std::snprintf(hold.mountNodeName, sizeof(hold.mountNodeName), "beamrifle");
    std::snprintf(hold.chargingEffectPath, sizeof(hold.chargingEffectPath), "fxrs\\ag01.zfx");
    std::snprintf(hold.readyEffectPath, sizeof(hold.readyEffectPath), "fxrs\\ag02.zfx");
    std::snprintf(hold.chargeSoundPath, sizeof(hold.chargeSoundPath), "sdrs\\charge.zsd");
    std::snprintf(hold.readySoundPath, sizeof(hold.readySoundPath), "sdrs\\ready.zsd");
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

    AbcMantleRule abc2 = abc;
    std::snprintf(abc2.cloakNodeName, sizeof(abc2.cloakNodeName), "MANTLE_NODE_2");
    bundle.abcMantleRules.push_back(abc2);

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
    assert(parsed.abcMantleRules.size() == 2);
    assert(parsed.FindAbcMantleRules(15003).size() == 2);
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
    invalid.holdChargeRules[0].chargedBeamPiercePercent = 101;
    assert(!parsed.Parse(invalid.Encode(), error, 0x12345678u));

    invalid = source;
    invalid.holdChargeRules[0].mountNodeName[0] = '\0';
    assert(!parsed.Parse(invalid.Encode(), error, 0x12345678u));

    invalid = source;
    std::snprintf(invalid.holdChargeRules[0].chargingEffectPath, sizeof(invalid.holdChargeRules[0].chargingEffectPath), "..\\bad.zfx");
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
    // Tap (< 70 updates) enters Charging then clears on release, firing baseWeaponPtr.
    for (int i = 0; i < 10; ++i) {
        const HoldTickDecision d = StepHoldCharge(
            state, rule, &fakeUnit, 15001, 2, &fakeSlot,
            &baseWeapon, &chargedWeapon, true, 1, i == 0, true);
        assert(d.maskInput);
        assert(!d.forcePressEdge);
        assert(d.visualStage == ChargeVisualStage::Charging);
        assert(d.visualStageChanged == (i == 0));
        assert(d.playChargeSound == (i == 0));
        assert(!d.playReadySound);
    }
    HoldTickDecision tapRelease = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &baseWeapon, &chargedWeapon, true, 1, false, false);
    assert(tapRelease.forcePressEdge);
    assert(!tapRelease.swapWeapon);
    assert(tapRelease.visualStageChanged && tapRelease.visualStage == ChargeVisualStage::None);
    assert(tapRelease.stopChargeSounds);
    assert(state.phase == 2);

    // Next idle restores cleanly when pending expires or after busy->idle.
    state.phase = 3;
    HoldTickDecision afterCast = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &baseWeapon, &chargedWeapon, true, 1, false, false);
    assert(!afterCast.maskInput);
    assert(state.phase == 0);

    // Full 70-update hold transitions Charging -> Ready, swaps to chargedWeaponPtr on release, then restores.
    for (int i = 0; i < 72; ++i) {
        const HoldTickDecision d = StepHoldCharge(
            state, rule, &fakeUnit, 15001, 2, &fakeSlot,
            &baseWeapon, &chargedWeapon, true, 1, i == 0, true);
        assert(d.maskInput);
        if (i == 0) {
            assert(d.visualStageChanged && d.visualStage == ChargeVisualStage::Charging && d.playChargeSound);
        } else if (i == 69) {
            assert(d.visualStageChanged && d.visualStage == ChargeVisualStage::Ready && d.playReadySound);
        } else if (i > 69) {
            assert(!d.visualStageChanged && d.visualStage == ChargeVisualStage::Ready && !d.playReadySound);
        }
    }
    assert(state.holdUpdates == 70);
    HoldTickDecision chargedRelease = StepHoldCharge(
        state, rule, &fakeUnit, 15001, 2, &fakeSlot,
        &baseWeapon, &chargedWeapon, true, 1, false, false);
    assert(chargedRelease.forcePressEdge);
    assert(chargedRelease.swapWeapon);
    assert(chargedRelease.swapTargetPtr == &chargedWeapon);
    assert(chargedRelease.visualStageChanged && chargedRelease.visualStage == ChargeVisualStage::None);
    assert(chargedRelease.stopChargeSounds);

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

void TestWave3ClientMechanics() {
    const CombatMechanicsBundle bundle = MakeSampleBundle(0u);

    // SkillWeaponScale: ammo boost & clamped restoration while preserving reload sentinel.
    const SkillWeaponScaleRule* scale = bundle.FindSkillWeaponScale(15006, 2, 40020);
    assert(scale != nullptr);
    const std::uint8_t baseWeaponBuf[16]{};
    const std::uint8_t scaledWeaponBuf[16]{};
    SkillScaleTransition activate = ComputeSkillScaleAmmoTransition(
        *scale, true, 9000, 10000, 3, 4, baseWeaponBuf, baseWeaponBuf, scaledWeaponBuf);
    assert(activate.active && activate.swapWeapon && activate.targetWeaponPtr == scaledWeaponBuf);
    assert(activate.updateAmmo && activate.newAmmo == 4);

    // Preserve reload sentinel (< 0).
    SkillScaleTransition reloading = ComputeSkillScaleAmmoTransition(
        *scale, true, 9000, 10000, -1, 4, baseWeaponBuf, baseWeaponBuf, scaledWeaponBuf);
    assert(reloading.active && reloading.swapWeapon && !reloading.updateAmmo);

    // Low HP fails minHpPercent gate (40% < 50%), deactivates and clamps ammo down to base max.
    SkillScaleTransition deactivate = ComputeSkillScaleAmmoTransition(
        *scale, true, 4000, 10000, 5, 4, scaledWeaponBuf, baseWeaponBuf, scaledWeaponBuf);
    assert(!deactivate.active && deactivate.swapWeapon && deactivate.targetWeaponPtr == baseWeaponBuf);
    assert(deactivate.updateAmmo && deactivate.newAmmo == 4);

    // HpFormLock: per-life latch blocks return into lowHpFormUnitId & forces return from it.
    const HpFormLockRule* hpLock = bundle.FindHpFormLock(15004);
    assert(hpLock != nullptr);
    HpFormLockState lockState{};
    assert(!StepHpFormLock(lockState, hpLock, true, 5000, 10000));
    assert(!IsHpFormTransitionBlocked(hpLock, lockState, 15004, 15005));
    assert(StepHpFormLock(lockState, hpLock, true, 3000, 10000));
    assert(IsHpFormTransitionBlocked(hpLock, lockState, 15004, 15005));
    assert(DesiredHpFormReturnTarget(hpLock, lockState, 15005) == 15004);
    // Heal stays latched when lockPerLife == 1, until respawn reset.
    assert(StepHpFormLock(lockState, hpLock, true, 8000, 10000));
    assert(!StepHpFormLock(lockState, hpLock, false, 0, 10000));
    assert(!IsHpFormTransitionBlocked(hpLock, lockState, 15004, 15005));

    // AbcMantle client: absorbs beam, hides cloth nodes on break, refills on respawn.
    const AbcMantleRule* abc = bundle.FindAbcMantle(15003);
    assert(abc != nullptr);
    MantleClientState mantle{};
    assert(ApplyMantleHitClient(mantle, abc, 10000, 10000, true, false, 900) == 900);
    assert(mantle.remainingCapacity == 5000 && !mantle.nodesHidden);
    assert(ApplyMantleHitClient(mantle, abc, 10000, 10000, true, true, 3000) == 0);
    assert(mantle.remainingCapacity == 2000 && !mantle.nodesHidden);
    assert(ApplyMantleHitClient(mantle, abc, 10000, 10000, true, true, 2500) == 500);
    assert(mantle.remainingCapacity == 0 && mantle.nodesHidden);
    // Respawn (hp == maxHp after lower hp) refills.
    assert(ApplyMantleHitClient(mantle, abc, 9500, 10000, true, true, 400) == 400);
    assert(ApplyMantleHitClient(mantle, abc, 10000, 10000, true, true, 400) == 0);
    assert(mantle.remainingCapacity == 4600 && !mantle.nodesHidden);

    // 100% charged beam pierce bypasses ABC Mantle completely without draining capacity.
    assert(ComputeEffectiveBeamPierce(25, 100) == 100);
    assert(ApplyMantleHitClient(mantle, abc, 10000, 10000, true, true, 1200, 100) == 1200);
    assert(mantle.remainingCapacity == 4600 && !mantle.nodesHidden);
    // 50% charged beam pierce lets half bypass and only half hit mantle.
    assert(ApplyMantleHitClient(mantle, abc, 10000, 10000, true, true, 1000, 50) == 500);
    assert(mantle.remainingCapacity == 4100 && !mantle.nodesHidden);
}

void TestWave3ServerGates() {
    const CombatMechanicsBundle bundle = MakeSampleBundle(0u);
    const AbcMantleRule* abc = bundle.FindAbcMantle(15003);
    assert(abc != nullptr);

    auto hit1 = unit_catalog_server::ComputeServerAbcMantleHullDamage(abc, 5000, true, 3200);
    assert(hit1.mantleActiveBeforeHit && !hit1.mantleBrokenOnHit);
    assert(hit1.absorbedDamage == 3200 && hit1.newRemainingCapacity == 1800 && hit1.finalHullDamage == 0);

    auto hit2 = unit_catalog_server::ComputeServerAbcMantleHullDamage(abc, hit1.newRemainingCapacity, true, 2500);
    assert(hit2.mantleActiveBeforeHit && hit2.mantleBrokenOnHit);
    assert(hit2.absorbedDamage == 1800 && hit2.newRemainingCapacity == 0 && hit2.finalHullDamage == 700);

    auto nonBeam = unit_catalog_server::ComputeServerAbcMantleHullDamage(abc, 1000, false, 800);
    assert(nonBeam.finalHullDamage == 800 && nonBeam.newRemainingCapacity == 1000);

    // Charged beam & shield pierce server gates.
    assert(unit_catalog_server::ShouldBypassServerShield(bundle, 15001, 40002));
    assert(!unit_catalog_server::ShouldBypassServerShield(bundle, 15001, 40001));
    assert(unit_catalog_server::ResolveServerBeamPiercePercent(bundle, 15001, 40002) == 100);
    auto fullPierce = unit_catalog_server::ComputeServerAbcMantleHullDamage(abc, 1000, true, 800, 100);
    assert(fullPierce.finalHullDamage == 800 && fullPierce.absorbedDamage == 0 && fullPierce.newRemainingCapacity == 1000);
    auto halfPierce = unit_catalog_server::ComputeServerAbcMantleHullDamage(abc, 1000, true, 800, 50);
    assert(halfPierce.finalHullDamage == 400 && halfPierce.absorbedDamage == 400 && halfPierce.newRemainingCapacity == 600);

    const HpFormLockRule* hpLock = bundle.FindHpFormLock(15004);
    assert(hpLock != nullptr);
    bool lockedThisLife = false;
    assert(!unit_catalog_server::EvaluateServerHpFormLockTransition(
        hpLock, lockedThisLife, false, 10000, 5000, 10000, 15004, 15005));
    assert(unit_catalog_server::EvaluateServerHpFormLockTransition(
        hpLock, lockedThisLife, true, 5000, 2900, 10000, 15004, 15005));
    assert(!unit_catalog_server::EvaluateServerHpFormLockTransition(
        hpLock, lockedThisLife, true, 2900, 2900, 10000, 15005, 15004));
    // Respawn resets lock when hp rises back to maxHp from 0 or higher than previous.
    assert(!unit_catalog_server::EvaluateServerHpFormLockTransition(
        hpLock, lockedThisLife, true, 0, 10000, 10000, 15004, 15005));
    assert(!lockedThisLife);

    // High beam_damage_factor saturates cleanly at UINT32_MAX rather than overflowing.
    AbcMantleRule hugeFactor{};
    hugeFactor.unitId = 15099;
    hugeFactor.maxCapacity = 1000000000u;
    hugeFactor.beamDamageFactor = 10.0f;
    MantleClientState hugeState{};
    hugeState.remainingCapacity = 1000000000u;
    assert(ApplyMantleHitClient(hugeState, &hugeFactor, 10000, 10000, true, true, 900000000u, 0) == 0xFFFFFFFFu);
    auto srvSat = unit_catalog_server::ComputeServerAbcMantleHullDamage(&hugeFactor, 1000000000u, true, 900000000u, 0);
    assert(srvSat.finalHullDamage == 0xFFFFFFFFu);
}

struct MockAbiCapture {
    int dummyHost = 1;
    int dummySymbol = 1;
    int unitListMgr = 1;

    void* serverCalcShieldDetour = nullptr;
    void* clientApplyBeamDetour = nullptr;
    void* clientQueryHitDetour = nullptr;
    void* clientNtfStealDetour = nullptr;

    bool calcShieldOrigCalled = false;
    void* calcSelf = nullptr;
    void* calcFormBank = nullptr;
    const void* calcWeaponDef = nullptr;
    std::uint32_t calcUnk = 0;
    std::uint32_t calcDamage = 0;
    void* calcTargetPilot = nullptr;
    void* calcAttackerPilot = nullptr;

    bool applyBeamOrigCalled = false;
    void* beamFsm = nullptr;
    void* beamTarget = nullptr;
    void* beamA2 = nullptr;
    void* beamA3 = nullptr;
    std::uint32_t beamA4 = 0;
    std::uint32_t beamA5 = 0;
    std::uint32_t beamA6 = 0;
    std::uint32_t beamA7 = 0;
    void* beamA8 = nullptr;

    bool queryHitOrigCalled = false;
    void* queryFsm = nullptr;
    const void* queryWeaponDef = nullptr;
    void* queryTarget = nullptr;
    std::uint32_t queryA3 = 0;
    std::uint32_t queryA4 = 0;
    std::uint32_t queryA5 = 0;
    std::uint32_t queryA6 = 0;

    bool ntfStealOrigCalled = false;
    void* stealSelf = nullptr;
    void* stealPacket = nullptr;

    bool unitByPilotCalled = false;
    void* unitListPassed = nullptr;
    std::uint32_t pilotIdPassed = 0;
};

MockAbiCapture g_abiCapture;

std::uint32_t __fastcall MockCalcShieldOrig(
    void* self, void* /*edx*/, void* formBank, const void* weaponDef, std::uint32_t unk,
    std::uint32_t damage, void* targetPilot, void* attackerPilot) {
    g_abiCapture.calcShieldOrigCalled = true;
    g_abiCapture.calcSelf = self;
    g_abiCapture.calcFormBank = formBank;
    g_abiCapture.calcWeaponDef = weaponDef;
    g_abiCapture.calcUnk = unk;
    g_abiCapture.calcDamage = damage;
    g_abiCapture.calcTargetPilot = targetPilot;
    g_abiCapture.calcAttackerPilot = attackerPilot;
    return 1234u;
}

void __fastcall MockApplyBeamOrig(
    void* fsm, void* /*edx*/, void* targetUnit, void* a2, void* a3,
    std::uint32_t a4, std::uint32_t a5, std::uint32_t a6,
    std::uint32_t a7, void* a8) {
    g_abiCapture.applyBeamOrigCalled = true;
    g_abiCapture.beamFsm = fsm;
    g_abiCapture.beamTarget = targetUnit;
    g_abiCapture.beamA2 = a2;
    g_abiCapture.beamA3 = a3;
    g_abiCapture.beamA4 = a4;
    g_abiCapture.beamA5 = a5;
    g_abiCapture.beamA6 = a6;
    g_abiCapture.beamA7 = a7;
    g_abiCapture.beamA8 = a8;
}

int __fastcall MockQueryHitOrig(
    void* fsm, void* /*edx*/, const void* weaponDef, void* targetUnit,
    std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6) {
    g_abiCapture.queryHitOrigCalled = true;
    g_abiCapture.queryFsm = fsm;
    g_abiCapture.queryWeaponDef = weaponDef;
    g_abiCapture.queryTarget = targetUnit;
    g_abiCapture.queryA3 = a3;
    g_abiCapture.queryA4 = a4;
    g_abiCapture.queryA5 = a5;
    g_abiCapture.queryA6 = a6;
    return 4567;
}

std::uint32_t __fastcall MockNtfStealOrig(void* self, void* /*edx*/, void* packet) {
    g_abiCapture.ntfStealOrigCalled = true;
    g_abiCapture.stealSelf = self;
    g_abiCapture.stealPacket = packet;
    return 89u;
}

void* __cdecl MockUnitListEnsure() {
    return &g_abiCapture.unitListMgr;
}

void* __fastcall MockUnitByPilotId(void* mgr, void* /*edx*/, std::uint32_t pilotId) {
    g_abiCapture.unitByPilotCalled = true;
    g_abiCapture.unitListPassed = mgr;
    g_abiCapture.pilotIdPassed = pilotId;
    return nullptr;
}

void MockLog(SdgoMod*, int, const char*, ...) {}

void* MockSymbol(SdgoMod*, const char* name) {
    if (!name) return nullptr;
    if (std::strcmp(name, "unit_catalog.unit_list_ensure") == 0) {
        return reinterpret_cast<void*>(&MockUnitListEnsure);
    }
    if (std::strcmp(name, "unit_catalog.unit_by_pilot_id") == 0) {
        return reinterpret_cast<void*>(&MockUnitByPilotId);
    }
    return &g_abiCapture.dummySymbol;
}

int MockHookSite(SdgoMod*, const char*, void*, void** original) {
    if (original) *original = &g_abiCapture.dummySymbol;
    return 1;
}

int MockHookCode(SdgoMod*, const char* name, void* detour, void** original) {
    if (!name) return 0;
    if (std::strcmp(name, "unit_catalog_server.calc_shield_damage") == 0) {
        g_abiCapture.serverCalcShieldDetour = detour;
        if (original) *original = reinterpret_cast<void*>(&MockCalcShieldOrig);
        return 1;
    }
    if (std::strcmp(name, "unit_catalog.apply_beam_target_hit") == 0) {
        g_abiCapture.clientApplyBeamDetour = detour;
        if (original) *original = reinterpret_cast<void*>(&MockApplyBeamOrig);
        return 1;
    }
    if (std::strcmp(name, "unit_catalog.query_hit_damage") == 0) {
        g_abiCapture.clientQueryHitDetour = detour;
        if (original) *original = reinterpret_cast<void*>(&MockQueryHitOrig);
        return 1;
    }
    if (std::strcmp(name, "unit_catalog.ntf_steal_funnel") == 0) {
        g_abiCapture.clientNtfStealDetour = detour;
        if (original) *original = reinterpret_cast<void*>(&MockNtfStealOrig);
        return 1;
    }
    if (original) *original = &g_abiCapture.dummySymbol;
    return 1;
}

void TestDetourAbiAndForwarding() {
    g_abiCapture = {};

    wchar_t tempDir[MAX_PATH]{};
    const DWORD dirLen = GetTempPathW(MAX_PATH, tempDir);
    assert(dirLen > 0 && dirLen < MAX_PATH);
    std::wstring bundleDir = std::wstring(tempDir) + L"sdgo_combat_abi_test";
    CreateDirectoryW(bundleDir.c_str(), nullptr);
    const std::wstring bundlePath = bundleDir + L"\\combat-mechanics.bin";

    const CombatMechanicsBundle bundle = MakeSampleBundle(0u);
    const std::vector<std::uint8_t> encoded = bundle.Encode();
    FILE* f = nullptr;
    assert(_wfopen_s(&f, bundlePath.c_str(), L"wb") == 0 && f != nullptr);
    assert(std::fwrite(encoded.data(), 1, encoded.size(), f) == encoded.size());
    std::fclose(f);

    SdgoApi api{};
    api.size = sizeof(api);
    api.version = SDGO_API_VERSION;
    api.host_base = &g_abiCapture.dummyHost;
    api.Log = &MockLog;
    api.Symbol = &MockSymbol;
    api.HookCode = &MockHookCode;
    api.HookSite = &MockHookSite;

    std::string error;
    assert(unit_catalog_server::InstallCombatMechanicsGate(&api, nullptr, bundlePath, error));
    assert(g_abiCapture.serverCalcShieldDetour != nullptr);
    assert(Attach(&api, nullptr, bundleDir, 0u, L"", 0u, nullptr, nullptr, false));
    assert(g_abiCapture.clientApplyBeamDetour != nullptr);
    assert(g_abiCapture.clientQueryHitDetour != nullptr);
    assert(g_abiCapture.clientNtfStealDetour != nullptr);

    // 1. Server calc_shield_damage: __thiscall with self + 6 stack args (ret 0x18).
    {
        using CalcShieldThisCallFn = std::uint32_t(__thiscall*)(
            void*, void*, const void*, std::uint32_t, std::uint32_t, void*, void*);
        auto fn = reinterpret_cast<CalcShieldThisCallFn>(g_abiCapture.serverCalcShieldDetour);

        int sentinelRoom = 0;
        int sentinelFormBank = 0;
        std::uint32_t weaponDef[4]{99999u, 0, 0, 0};
        std::vector<std::uint8_t> nonMatchingPilot(0x2000, 0);
        // Set active unit ID = 99999 (does not match charged shield-pierce rule).
        const std::uint32_t unitId99999 = 99999u;
        std::memcpy(nonMatchingPilot.data() + 0x340u + 0x64u, &unitId99999, sizeof(unitId99999));

        int sentinelTargetPilot = 0;
        const std::uint32_t res = fn(
            &sentinelRoom, &sentinelFormBank, weaponDef, 1u, 750u,
            &sentinelTargetPilot, nonMatchingPilot.data());
        assert(res == 1234u);
        assert(g_abiCapture.calcShieldOrigCalled);
        assert(g_abiCapture.calcSelf == &sentinelRoom);
        assert(g_abiCapture.calcFormBank == &sentinelFormBank);
        assert(g_abiCapture.calcWeaponDef == weaponDef);
        assert(g_abiCapture.calcUnk == 1u);
        assert(g_abiCapture.calcDamage == 750u);
        assert(g_abiCapture.calcTargetPilot == &sentinelTargetPilot);
        assert(g_abiCapture.calcAttackerPilot == nonMatchingPilot.data());

        // Matching charged shield-pierce rule (15001 / 40002) bypasses shield without calling original.
        g_abiCapture.calcShieldOrigCalled = false;
        std::uint32_t pierceWeapon[4]{40002u, 0, 0, 0};
        const std::uint32_t unitId15001 = 15001u;
        std::memcpy(nonMatchingPilot.data() + 0x340u + 0x64u, &unitId15001, sizeof(unitId15001));
        const std::uint32_t bypassRes = fn(
            &sentinelRoom, &sentinelFormBank, pierceWeapon, 0u, 888u,
            &sentinelTargetPilot, nonMatchingPilot.data());
        assert(bypassRes == 888u);
        assert(!g_abiCapture.calcShieldOrigCalled);
    }

    // 2. Client apply_beam_target_hit: __thiscall with fsm + 8 stack args (ret 0x20).
    {
        using ApplyBeamThisCallFn = void(__thiscall*)(
            void*, void*, void*, void*,
            std::uint32_t, std::uint32_t, std::uint32_t,
            std::uint32_t, void*);
        auto fn = reinterpret_cast<ApplyBeamThisCallFn>(g_abiCapture.clientApplyBeamDetour);

        int fsm = 0, target = 0, a2 = 0, a3 = 0, a8 = 0;
        fn(&fsm, &target, &a2, &a3, 0x11223344u, 0x55667788u, 0x99AABBCCu, 1u, &a8);
        assert(g_abiCapture.applyBeamOrigCalled);
        assert(g_abiCapture.beamFsm == &fsm);
        assert(g_abiCapture.beamTarget == &target);
        assert(g_abiCapture.beamA2 == &a2);
        assert(g_abiCapture.beamA3 == &a3);
        assert(g_abiCapture.beamA4 == 0x11223344u);
        assert(g_abiCapture.beamA5 == 0x55667788u);
        assert(g_abiCapture.beamA6 == 0x99AABBCCu);
        assert(g_abiCapture.beamA7 == 1u);
        assert(g_abiCapture.beamA8 == &a8);
    }

    // 3. Client query_hit_damage: __thiscall with fsm + 6 stack args (ret 0x18), lossless bits.
    {
        using QueryHitThisCallFn = int(__thiscall*)(
            void*, const void*, void*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t);
        auto fn = reinterpret_cast<QueryHitThisCallFn>(g_abiCapture.clientQueryHitDetour);

        int fsm = 0, weapon = 0, target = 0;
        const int res = fn(&fsm, &weapon, &target, 1u, 0x7FA12345u, 3u, 0x7FB65432u);
        assert(res == 4567);
        assert(g_abiCapture.queryHitOrigCalled);
        assert(g_abiCapture.queryFsm == &fsm);
        assert(g_abiCapture.queryWeaponDef == &weapon);
        assert(g_abiCapture.queryTarget == &target);
        assert(g_abiCapture.queryA3 == 1u);
        assert(g_abiCapture.queryA4 == 0x7FA12345u);
        assert(g_abiCapture.queryA5 == 3u);
        assert(g_abiCapture.queryA6 == 0x7FB65432u);
    }

    // 4. Client ntf_steal_funnel (__thiscall ret 4) + unit_by_pilot_id (__thiscall on unit_list_ensure).
    {
        using NtfStealThisCallFn = std::uint32_t(__thiscall*)(void*, void*);
        auto fn = reinterpret_cast<NtfStealThisCallFn>(g_abiCapture.clientNtfStealDetour);

        int selfObj = 0;
        std::uint8_t pkt[32]{};
        const std::uint32_t ownerPilotId = 777u;
        std::memcpy(pkt + 10, &ownerPilotId, sizeof(ownerPilotId));
        pkt[0x0E] = 2;
        pkt[0x10] = 1;

        const std::uint32_t res = fn(&selfObj, pkt);
        assert(res == 89u);
        assert(g_abiCapture.ntfStealOrigCalled);
        assert(g_abiCapture.stealSelf == &selfObj);
        assert(g_abiCapture.stealPacket == pkt);
        assert(g_abiCapture.unitByPilotCalled);
        assert(g_abiCapture.unitListPassed == &g_abiCapture.unitListMgr);
        assert(g_abiCapture.pilotIdPassed == 777u);
    }

    DeleteFileW(bundlePath.c_str());
    RemoveDirectoryW(bundleDir.c_str());
}

} // namespace

int main() {
    TestBundleRoundTripAndValidation();
    TestHoldChargeAndVolleyStateMachine();
    TestServerGates();
    TestWave3ClientMechanics();
    TestWave3ServerGates();
    TestDetourAbiAndForwarding();
    return 0;
}
