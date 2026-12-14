#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../mods/battle_ai/boost_policy.h"
#include "../mods/battle_ai/form_tactics.h"
#include "../mods/battle_ai/melee_tactics.h"
#include "../mods/battle_ai/native_capabilities.h"
#include "../mods/battle_ai/pilot_reads.h"
#include "../mods/battle_ai/policy_engine.h"
#include "../mods/battle_ai/unit_tactics.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* label) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    if (!ok) ++g_failures;
}

template <typename T>
void Put(std::uint8_t* base, std::size_t offset, T value) {
    std::memcpy(base + offset, &value, sizeof(value));
}

void PutPtr(std::uint8_t* base, std::size_t offset, std::uint8_t* ptr) {
    Put(base, offset, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(ptr)));
}

void EncodeProtectedFloat(std::uint8_t* unit, std::size_t permOff,
                          std::size_t bytesOff, std::size_t keyOff, float val) {
    constexpr std::uint8_t idx[4] = {3, 7, 11, 14};
    constexpr std::uint8_t key = 0x5C;
    std::uint8_t raw[4]{};
    std::memcpy(raw, &val, 4);
    for (unsigned i = 0; i < 4; ++i) {
        unit[permOff + i] = idx[i];
        unit[bytesOff + idx[i]] = raw[i] ^ key;
    }
    unit[keyOff] = key;
}

battle_ai::native::Weapon MakeWeapon(int slot, battle_ai::native::WeaponKind kind,
                                     float range, float damage, float cycleMs,
                                     bool ready = true, bool movingShot = true,
                                     std::uint16_t downVal = 0, bool isSniper = false,
                                     bool isFunnel = false, bool isHoming = false,
                                     std::uint8_t comboMax = 1) {
    battle_ai::native::Weapon w{};
    w.slot = slot;
    w.valid = true;
    w.ammoReady = true;
    w.ready = ready;
    w.movingShot = movingShot;
    w.kind = kind;
    w.range = range;
    w.strikeRange = kind == battle_ai::native::WeaponKind::Melee ? (std::min)(range, 260.0f) : range;
    w.hasTrackingDash = kind == battle_ai::native::WeaponKind::Melee;
    w.damage = damage;
    w.cycleMs = cycleMs;
    w.id = static_cast<std::uint32_t>(41000 + slot);
    w.attackStyle = 1;
    w.rangeType = kind == battle_ai::native::WeaponKind::Melee ? 1 : (isFunnel ? 4 : (isSniper ? 3 : 2));
    w.ordinary = true;
    w.downValue = downVal;
    w.finalDownValue = downVal >= 1000 ? downVal : (kind == battle_ai::native::WeaponKind::Melee ? 1000 : 0);
    w.comboMax = comboMax;
    w.isFunnel = isFunnel;
    w.isHoming = isHoming || isFunnel;
    w.isSniper = isSniper;
    w.isKnockdown = downVal >= 1000;
    return w;
}

void TestNativeCapabilitySemanticDecoding() {
#if !defined(_WIN64)
    std::uint8_t unit[0x3300]{};
    std::uint8_t def[0x300]{};
    std::uint8_t fsm[0xC50]{};
    std::uint8_t wRec[3][0x700]{};

    PutPtr(unit, 0x9C4, def);
    PutPtr(unit, 0x9CC, fsm);
    Put(def, 0x000, std::uint32_t{15001});
    def[0x136] = 2;  // Paper / Marksman
    def[0x21C] = 12; // MoveLevel
    def[0x21E] = 74; // DashLevel
    def[0x21F] = 50; // QuickStepLevel
    def[0x221] = 50; // MotivePower
    def[0x247] = 3;

    // Slot 0: melee 4-hit, Slot 1: sniper knockdown 4900u, Slot 2: funnel rt=4
    const std::uint32_t ids[3] = {42001, 42045, 42072};
    for (int i = 0; i < 3; ++i) {
        Put(def, 0x249 + i * 4, ids[i]);
        Put(wRec[i], 0x00, ids[i]);
        wRec[i][0x69] = 1;
        wRec[i][0x6A] = i == 0 ? 1 : (i == 1 ? 3 : 4);
        wRec[i][0x6B] = i == 0 ? 1 : 3;
        Put(wRec[i], 0x6C, std::int32_t{i == 0 ? 1000 : (i == 1 ? 1900 : 120)});
        Put(wRec[i], 0x70, std::int16_t{i == 2 ? 60 : 0});
        Put(wRec[i], 0x72, static_cast<std::uint32_t>(i == 0 ? 500 : (i == 1 ? 4900 : 2900)));
        Put(wRec[i], 0x7C, static_cast<std::int16_t>(i == 0 ? 0 : (i == 1 ? 1 : 6)));
        Put(wRec[i], 0x7E, static_cast<std::uint16_t>(i == 1 ? 480 : 180));
        Put(wRec[i], 0x82, static_cast<std::int16_t>(i == 1 ? 45 : 20));
        Put(wRec[i], 0x89, static_cast<std::uint16_t>(i == 1 ? 1000 : (i == 0 ? 250 : 0)));
        Put(wRec[i], 0x8B, static_cast<std::uint16_t>(i <= 1 ? 1000 : 0));
        wRec[i][0x8F] = i == 1 ? 0 : 1;
        wRec[i][0x264] = i == 0 ? 4 : 1;
        if (i == 2) Put(wRec[i], 0x61D, std::uint32_t{198001});

        const std::size_t slotOff = 0x24C + i * 0xC8;
        Put(fsm, slotOff, std::int16_t{5});
        Put(fsm, slotOff + 8, std::int16_t{0});
        PutPtr(fsm, slotOff + 0x0C, wRec[i]);
    }
    Put(fsm, 0x240, std::int32_t{1});
    PutPtr(fsm, 0x248, wRec[1]);
    PutPtr(fsm, 0x004, fsm + 0x20);
    EncodeProtectedFloat(unit, 0xBCC, 0xBD0, 0xBE0, 100.0f);
    EncodeProtectedFloat(unit, 0xBE1, 0xBE5, 0xBF5, 80.0f);

    battle_ai::native::Capabilities caps{};
    Check(battle_ai::native::ReadCapabilities(unit, caps),
          "ReadCapabilities decodes full 0237/0238 semantic fields");
    Check(caps.unitAttribute == 2 && caps.dashLevel == 74 && caps.agilityLevel == 50,
          "UnitDef attribute, dashLevel, and agilityLevel decoded from 0237 offsets");
    Check(caps.weapons[0].comboMax == 4 && !caps.weapons[0].isKnockdown,
          "Melee 4-hit combo decoded with StunBase=250 (not 1-hit knockdown)");
    Check(caps.weapons[1].isKnockdown && caps.weapons[1].isSniper && caps.weapons[1].downValue == 1000,
          "Sniper rifle decoded as knockdown + sniper from 0238 StunBase=1000 and Range=4900");
    Check(caps.weapons[2].isFunnel && caps.weapons[2].isHoming,
          "Funnel weapon decoded as funnel + homing from 0238 FunnelID/RangeType=4");
#endif
}

void TestUnitTactics() {
    using namespace battle_ai::tactics;
    using battle_ai::native::Capabilities;
    using battle_ai::native::WeaponKind;

    Capabilities sniperCaps{};
    sniperCaps.unitId = 15001;
    sniperCaps.unitAttribute = 2;
    sniperCaps.dashLevel = 74;
    sniperCaps.agilityLevel = 50;
    sniperCaps.weapons[0] = MakeWeapon(0, WeaponKind::Melee, 500, 900, 300, true, true, 250, false, false, false, 4);
    sniperCaps.weapons[1] = MakeWeapon(1, WeaponKind::Hitscan, 2600, 1000, 350, true, true, 0);
    sniperCaps.weapons[2] = MakeWeapon(2, WeaponKind::Hitscan, 4900, 1800, 750, true, false, 1000, true);

    const auto style = ClassifyUnitStyle(sniperCaps);
    Check(style.archetype == Archetype::Marksman && style.hasSniper && style.preferred >= 1500.0f,
          "Paper sniper unit classified as Marksman with long preferred range");

    // Long sniper reloading -> ReadyRangeStyle dynamically shrinks preferred range to secondary rifle.
    sniperCaps.weapons[2].ready = false;
    sniperCaps.weapons[2].ammoReady = false;
    const auto shrunk = ReadyRangeStyle(style, sniperCaps);
    Check(shrunk.preferred < style.preferred,
          "ReadyRangeStyle shrinks preferred range while long sniper reloads");

    // Brawler classification.
    Capabilities brawlerCaps{};
    brawlerCaps.unitId = 10001;
    brawlerCaps.unitAttribute = 0;
    brawlerCaps.dashLevel = 64;
    brawlerCaps.agilityLevel = 52;
    brawlerCaps.weapons[0] = MakeWeapon(0, WeaponKind::Melee, 800, 1100, 260, true, true, 200, false, false, false, 5);
    brawlerCaps.weapons[1] = MakeWeapon(1, WeaponKind::Hitscan, 2200, 950, 420, true, true, 0);
    const auto bStyle = ClassifyUnitStyle(brawlerCaps);
    Check(bStyle.archetype == Archetype::Brawler && bStyle.meleeEnter > style.meleeEnter,
          "Rock melee unit classified as Brawler with aggressive meleeEnter");

    // CombatResponse transitions.
    Check(ComputeCombatResponse(style, false, 900.0f, 0.0f, false, 0.0f) == CombatResponse::ReloadSpacing,
          "Empty ranged backliner enters ReloadSpacing");
    Check(ComputeCombatResponse(style, true, 650.0f, 220.0f, false, 0.0f) == CombatResponse::DenyRush,
          "Rushed backliner enters DenyRush");
    Check(ComputeCombatResponse(bStyle, true, 900.0f, -210.0f, false, 0.0f) == CombatResponse::ChaseRetreat,
          "Fleeing enemy triggers ChaseRetreat");

    // Semantic WeaponUtility: allied-combo knockdown suppression vs finisher.
    const auto rifle = MakeWeapon(1, WeaponKind::Hitscan, 2800, 900, 400, true, true, 0);
    const auto downBeam = MakeWeapon(2, WeaponKind::Hitscan, 4550, 1700, 600, true, false, 1000, false);
    const auto funnel = MakeWeapon(2, WeaponKind::Other, 2900, 500, 400, true, true, 0, false, true, true);

    WeaponEvalContext alliedCtx{};
    alliedCtx.distance = 1200.0f;
    alliedCtx.targetHp = 4000;
    alliedCtx.targetAlliedCombo = true;
    alliedCtx.archetype = Archetype::Marksman;
    const auto downAllied = EvaluateWeaponUtility(downBeam, alliedCtx);
    const auto rifleAllied = EvaluateWeaponUtility(rifle, alliedCtx);
    Check(downAllied.suppressedByAlliedCombo && rifleAllied.score > downAllied.score * 5.0f,
          "Allied-combo knockdown filter suppresses non-lethal down beam");

    alliedCtx.targetHp = 1200; // down beam is a guaranteed lethal finisher
    const auto downFinisher = EvaluateWeaponUtility(downBeam, alliedCtx);
    Check(!downFinisher.suppressedByAlliedCombo && downFinisher.score > rifleAllied.score,
          "Lethal knockdown finisher bypasses allied-combo hold");

    // Anti-rush knockdown priority.
    WeaponEvalContext rushCtx{};
    rushCtx.distance = 520.0f;
    rushCtx.closingSpeed = 240.0f;
    rushCtx.targetHp = 3000;
    rushCtx.archetype = Archetype::Marksman;
    const auto downRush = EvaluateWeaponUtility(downBeam, rushCtx);
    const auto rifleRush = EvaluateWeaponUtility(rifle, rushCtx);
    Check(downRush.antiRushPriority && downRush.score > rifleRush.score,
          "Anti-rush knockdown priority promotes down beam against rushing enemy");

    // Homing/funnel anti-air bonus.
    WeaponEvalContext airCtx{};
    airCtx.distance = 1200.0f;
    airCtx.targetAirborne = true;
    airCtx.targetSpeed = 320.0f;
    airCtx.targetHp = 3000;
    const auto funnelAir = EvaluateWeaponUtility(funnel, airCtx);
    airCtx.targetAirborne = false;
    airCtx.targetSpeed = 80.0f;
    const auto funnelGround = EvaluateWeaponUtility(funnel, airCtx);
    Check(funnelAir.score > funnelGround.score * 1.4f,
          "Funnel/homing weapon receives anti-air and anti-speed utility bonus");
}

void TestBoostPolicy() {
    using namespace battle_ai::tactics;
    BoostState st{};

    // Healthy fuel permits Chase dash pulse.
    auto d1 = EvaluateBoost(st, 0.80f, true, BoostIntent::Chase, 1000, 2);
    Check(d1.useDash && !d1.recovering && d1.allowJump,
          "Healthy fuel grants Chase dash pulse and jump permission");

    // Dropping below 0.28 enters recovery latch.
    auto d2 = EvaluateBoost(st, 0.25f, true, BoostIntent::Chase, 1600, 2);
    Check(!d2.useDash && d2.recovering,
          "Fuel below 0.28 enters recovery latch and blocks non-urgent Chase");

    // Mid-recovery (0.65 grounded) stays latched.
    auto d3 = EvaluateBoost(st, 0.65f, true, BoostIntent::Side, 2200, 2);
    Check(!d3.useDash && d3.recovering,
          "Recovery latch stays active at 0.65 grounded (hysteresis)");

    // Airborne at 0.90 stays latched until grounded.
    auto d4 = EvaluateBoost(st, 0.90f, false, BoostIntent::Side, 2600, 2);
    Check(!d4.useDash && d4.recovering,
          "Recovery latch requires grounded state before clearing");

    // UrgentRetreat breaks recovery above 0.14.
    auto d5 = EvaluateBoost(st, 0.22f, true, BoostIntent::UrgentRetreat, 3000, 2);
    Check(d5.useDash && d5.recovering,
          "UrgentRetreat may burn emergency boost down to 0.14 floor");

    // Grounded >= 0.85 clears recovery latch.
    auto d6 = EvaluateBoost(st, 0.88f, true, BoostIntent::Side, 4500, 2);
    Check(d6.useDash && !d6.recovering,
          "Recovery latch clears cleanly at >=0.85 grounded");

    // JumpReserve holds boost when jump fuel needed below 0.40.
    auto d7 = EvaluateBoost(st, 0.35f, true, BoostIntent::Side, 7000, 2, 0.20f, true);
    Check(!d7.useDash && st.jumpReserved,
          "JumpReserve preserves fuel for planned aerial jump below 0.40");
}

void TestPilotReads() {
    using namespace battle_ai::tactics;
    PilotReads reads;

    // 1. Turn-reset velocity: moving +X then sharply reversing to -X resets smoothing immediately.
    reads.Observe({10, 1, {0, 0, 0}, true, 0.0f, false}, 1000);
    reads.Observe({10, 1, {100, 0, 0}, true, 0.0f, false}, 1100); // +1000 u/s
    const auto& reversed = reads.Observe({10, 1, {50, 0, 0}, true, 0.0f, false}, 1200); // -500 u/s
    Check(reversed.velocity.x < -400.0f,
          "Turn-reset velocity clears prior +X momentum immediately on -X reversal");

    // 2. Airborne -> grounded landing punish opening (0.65s).
    reads.Observe({20, 1, {0, 150, 0}, false, -120.0f, false}, 2000);
    reads.Observe({20, 1, {0, 0, 0}, true, 0.0f, false}, 2100);
    Check(reads.HasLandingOpening(20, 2500) && !reads.HasLandingOpening(20, 2800),
          "Airborne->grounded transition opens 0.65s landing punish window");

    // 3. Periodic 180-degree strafe-reversal prediction (3 consistent ~400ms half-periods).
    std::uint64_t t = 5000;
    float x = 0.0f;
    float dir = 1.0f;
    reads.Observe({30, 1, {x, 0, 1000}, true, 0.0f, false}, t);
    for (int half = 0; half < 5; ++half) {
        for (int step = 0; step < 4; ++step) {
            t += 100;
            x += dir * 40.0f; // 400 u/s
            reads.Observe({30, 1, {x, 0, 1000}, true, 0.0f, false}, t);
        }
        dir = -dir;
    }
    // Now 300ms into the new half-period (100ms until next turn), moving along dir * 400 u/s.
    for (int step = 0; step < 3; ++step) {
        t += 100;
        x += dir * 40.0f;
        reads.Observe({30, 1, {x, 0, 1000}, true, 0.0f, false}, t);
    }
    const auto* tr = reads.Find(30);
    Check(tr != nullptr && tr->periodicStrafe && std::fabs(tr->avgHalfPeriod - 0.40f) < 0.08f,
          "Periodic 180-degree strafe reversal detected across 3 consistent half-periods");

    // PredictAim with slow projectile (flight ~0.5s > 0.1s until turn) leads back vs naive linear lead.
    const auto linearAim = reads.PredictAim(30, {0, 0, 0}, {x, 0, 1000}, tr->velocity, 2000.0, 2.0, t, false);
    const auto periodicAim = reads.PredictAim(30, {0, 0, 0}, {x, 0, 1000}, tr->velocity, 2000.0, 2.0, t, true);
    const double linearLeadX = (linearAim.point.x - x) * dir;
    const double periodicLeadX = (periodicAim.point.x - x) * dir;
    Check(periodicLeadX < linearLeadX - 40.0,
          "Periodic strafe predictor pulls lead back into predicted reversal");

    // 4. Committed shot aim-cone detector.
    Check(DetectCommittedShot({0, 0, 0}, {0, 0, 500}, {0, 0, -1}, true, 0x34),
          "DetectCommittedShot triggers on direct aimed shot within 760u");
    Check(!DetectCommittedShot({0, 0, 0}, {0, 0, 500}, {1, 0, 0}, true, 0x34),
          "DetectCommittedShot ignores enemy aiming perpendicular");
    Check(!DetectCommittedShot({0, 0, 0}, {0, 0, 1200}, {0, 0, -1}, true, 0x34),
          "DetectCommittedShot ignores enemy beyond threat range");
}

void TestMeleeTactics() {
    using namespace battle_ai::tactics;
    MeleeState st{};
    MeleeContext ctx{};
    ctx.selfPos = {0, 0, 0};
    ctx.selfHp = 250;
    ctx.selfMaxHp = 1000; // <30% HP!
    ctx.difficulty = 2;
    ctx.archetype = Archetype::Brawler;
    ctx.targetId = 99;
    ctx.targetPos = {0, 0, 320};
    ctx.targetGround = {0, 0, 320};
    ctx.targetForward = {0, 0, -1};
    ctx.meleeDistance = 320.0f;
    ctx.ownMeleeRange = 650.0f;
    ctx.ownStrikeRange = 220.0f;
    ctx.enemyMeleeRange = 300.0f;

    // 1. Enemy swinging at us -> Bait mode.
    ctx.targetMeleeSwinging = true;
    auto bait = EvaluateMeleeNeutral(st, ctx, 1000);
    Check(bait.mode == MeleeMode::Bait && !bait.allowSwing && bait.wantBackstep,
          "Active enemy swing facing brawler enters Bait mode");

    // 2. Enemy swing ends without hurting us -> WhiffPunish overrides low-HP Guard!
    ctx.targetMeleeSwinging = false;
    auto punish = EvaluateMeleeNeutral(st, ctx, 1300);
    Check(punish.mode == MeleeMode::WhiffPunish && punish.overrideRetreat &&
          punish.allowSwing && punish.windupSeconds < 0.10f,
          "Clean enemy melee whiff opens WhiffPunish overriding low-HP Guard");

    // 3. After WhiffPunish expires, low-HP brawler falls back to Guard.
    auto guard = EvaluateMeleeNeutral(st, ctx, 2100);
    Check(guard.mode == MeleeMode::Guard,
          "Low-HP brawler enters Guard once WhiffPunish expires");

    // 4. HeightChase when |dy| > 130.
    ctx.selfHp = 1000;
    ctx.targetGround = {0, 220, 320};
    auto height = EvaluateMeleeNeutral(st, ctx, 2200);
    Check(height.mode == MeleeMode::HeightChase,
          "Vertical delta >130u triggers HeightChase instead of flat sword chase");

    // 5. Passing-target swing hold.
    ctx.targetGround = {0, 0, 240};
    ctx.targetPos = {0, 0, 240};
    ctx.meleeDistance = 240.0f;
    ctx.targetVel = {0, 0, 260}; // retreating fast at 260 u/s
    Check(ShouldHoldPassingSwing(st, ctx, 0.22f, 2300),
          "ShouldHoldPassingSwing holds swing when target retreats out of strike reach");
    Check(!ShouldHoldPassingSwing(st, ctx, 0.22f, 2700),
          "ShouldHoldPassingSwing releases hold after 360ms cap");

    // 6. Combo safety: third-party threat rescue-abort & unconfirmed whiff-abort.
    auto rescue = EvaluateComboSafety(st, true, true, 1, 99, 99, 2750, true, 2, 2800);
    Check(rescue.abortCombo && rescue.rescueThreat,
          "EvaluateComboSafety aborts melee combo when third-party threat detected");
    auto whiff = EvaluateComboSafety(st, true, true, 2, 99, 0, 0, false, 2, 3400);
    Check(whiff.abortCombo && whiff.whiffedCombo,
          "EvaluateComboSafety aborts unconfirmed whiffed combo chain");
}

void TestFormTactics() {
    using namespace battle_ai::tactics;
    using battle_ai::native::Capabilities;
    using battle_ai::native::WeaponKind;

    Capabilities ms{}, ma{};
    ms.unitId = 12001; ms.dashLevel = 60;
    ms.weapons[0] = MakeWeapon(0, WeaponKind::Melee, 600, 1000, 280);
    ms.weapons[1] = MakeWeapon(1, WeaponKind::Hitscan, 2200, 900, 420);

    ma.unitId = 12002; ma.dashLevel = 82;
    ma.weapons[0] = MakeWeapon(0, WeaponKind::Hitscan, 2800, 950, 380);

    WeaponEvalContext ctx{};
    ctx.targetHp = 4000;
    ctx.difficulty = 2;

    // Far out of MS range (>750u) -> enters MA travel form.
    auto enterMa = DecideFormSwitch(ms, ma, 2400.0f, 2400.0f, false, false, true, false, ctx, true);
    Check(enterMa.shouldTransform, "MA/MS hysteresis enters high-mobility MA form at >750u when MS cannot engage");

    // Close combat (<650u) in MA form -> returns to MS form.
    auto exitMa = DecideFormSwitch(ma, ms, 420.0f, 420.0f, true, true, true, false, ctx, true);
    Check(exitMa.shouldTransform, "MA/MS hysteresis returns to MS form at <650u");

    // Mid-band (700u) without engagement deficit stays stable (no thrashing).
    auto midHold = DecideFormSwitch(ma, ms, 700.0f, 700.0f, false, true, true, false, ctx, true);
    Check(!midHold.shouldTransform, "MA/MS hysteresis holds form inside 650-750u deadband");
}

struct MockHostLog {
    bool fire = false;
    std::uint32_t target = 0;
    std::uint32_t aim = 0;
    int requestedSlot = -1;
    int lastMoveDir = 0;
    int lastMoveType = 0;
    bool meleeSuppressed = false;
    bool transformed = false;
    int directMoves = 0;
};

battle_ai::policy::PolicyHost MakeMockHost(MockHostLog& log) {
    battle_ai::policy::PolicyHost h{};
    h.ctx = &log;
    h.setAttackOnOff = [](void* c, bool on) { static_cast<MockHostLog*>(c)->fire = on; };
    h.setAttackTarget = [](void* c, std::uint32_t id) { static_cast<MockHostLog*>(c)->target = id; };
    h.moveStop = [](void*) {};
    h.setMoveType = [](void* c, int m) { static_cast<MockHostLog*>(c)->lastMoveType = m; };
    h.setJumpTime = [](void*, float) {};
    h.setMoveDir = [](void* c, int dir, float, int) {
        auto* l = static_cast<MockHostLog*>(c);
        l->lastMoveDir = dir;
        ++l->directMoves;
    };
    h.requestWeapon = [](void* c, int s) { static_cast<MockHostLog*>(c)->requestedSlot = s; return true; };
    h.requestTransform = [](void* c) { static_cast<MockHostLog*>(c)->transformed = true; return true; };
    h.releaseHeldIntent = [](void* c) { static_cast<MockHostLog*>(c)->fire = false; return true; };
    h.aimTarget = [](void* c, std::uint32_t id) { static_cast<MockHostLog*>(c)->aim = id; };
    h.cadence = [](void*, int) {};
    h.recoveryMode = [](void*, bool) {};
    h.meleeGate = [](void* c, bool sup, bool) { static_cast<MockHostLog*>(c)->meleeSuppressed = sup; };
    h.profileLease = [](void*, int) {};
    h.cancelRoute = [](void*, bool) {};
    h.routeMotion = [](void* c, int m) { static_cast<MockHostLog*>(c)->lastMoveType = m; };
    h.route = [](void*, std::uint32_t, bool, const battle_ai::Vec3*, bool) { return 1; };
    h.advancePoint = [](void*, battle_ai::Vec3, float, bool) { return true; };
    h.exploreMap = [](void*) { return true; };
    h.enableNavigationJump = [](void*) {};
    h.fallEscape = [](void*, double) { return 0; };
    h.nativeFallback = [](void*, bool) { return 123; };
    h.directIntent = [](void*, int, int, int action) { return action == 2 || action == 1; };
    h.safeStep = [](void*, int req, float dist, int, int, int, int, int& outDir, float& outDist) {
        outDir = req; outDist = dist; return true;
    };
    h.chance = [](void*, int) { return false; };
    return h;
}

void TestPolicyEngineEndToEnd() {
    using namespace battle_ai::policy;
    using battle_ai::native::WeaponKind;

    PolicyEngine engine;
    PolicyConfig cfg{};
    cfg.difficulty = 2;

    // Scenario A: Allied-combo knockdown suppression in full PolicyEngine::Tick.
    {
        MockHostLog log{};
        auto host = MakeMockHost(log);
        PolicyTarget tgt{};
        tgt.id = 50; tgt.hp = 4000; tgt.maxHp = 5000; tgt.alive = true;
        tgt.distance = 1200.0f; tgt.rangedDistance = 1200.0f; tgt.meleeDistance = 1200.0f;
        tgt.visible = tgt.perceptionVisible = tgt.rangedVisible = true;
        tgt.enemy = tgt.attackable = true;
        tgt.hurt = true;
        tgt.alliedComboActive = true;
        tgt.point = {0, 0, 1200}; tgt.ground = {0, 0, 1200};

        PolicyObservation o{};
        o.valid = true; o.id = 10; o.generation = 1; o.hp = 1000; o.maxHp = 1000;
        o.grounded = true; o.attackNeutral = true;
        o.caps.unitId = 15001; o.caps.unitAttribute = 2; o.caps.selectedSlot = 2; o.caps.boostFraction = 0.85f;
        o.caps.weapons[0] = MakeWeapon(0, WeaponKind::Melee, 500, 900, 300);
        o.caps.weapons[1] = MakeWeapon(1, WeaponKind::Hitscan, 2800, 950, 420, true, true, 0);
        o.caps.weapons[2] = MakeWeapon(2, WeaponKind::Hitscan, 4550, 1800, 550, true, false, 1000);
        o.targets = &tgt; o.targetCount = 1;

        engine.Tick(o, cfg, host, 1000);
        Check(log.requestedSlot == 1,
              "PolicyEngine switches off knockdown beam to non-knockdown rifle during ally melee combo");
    }

    // Scenario B: Rushed Marksman selects knockdown gun and dashes backward.
    {
        MockHostLog log{};
        auto host = MakeMockHost(log);
        PolicyTarget tgt{};
        tgt.id = 51; tgt.hp = 3000; tgt.maxHp = 3000; tgt.alive = true;
        tgt.distance = 520.0f; tgt.rangedDistance = 520.0f; tgt.meleeDistance = 520.0f;
        tgt.visible = tgt.perceptionVisible = tgt.rangedVisible = true;
        tgt.enemy = tgt.attackable = true;
        tgt.point = {0, 0, 520}; tgt.ground = {0, 0, 520};
        tgt.velocity = {0, 0, -280}; // rushing straight toward origin

        PolicyObservation o{};
        o.valid = true; o.id = 11; o.generation = 1; o.hp = 1000; o.maxHp = 1000;
        o.grounded = true; o.attackNeutral = true;
        o.caps.unitId = 15001; o.caps.unitAttribute = 2; o.caps.selectedSlot = 1; o.caps.boostFraction = 0.90f;
        o.caps.weapons[0] = MakeWeapon(0, WeaponKind::Melee, 500, 900, 300);
        o.caps.weapons[1] = MakeWeapon(1, WeaponKind::Hitscan, 2800, 950, 420, true, true, 0);
        o.caps.weapons[2] = MakeWeapon(2, WeaponKind::Hitscan, 4550, 1800, 550, true, true, 1000);
        o.targets = &tgt; o.targetCount = 1;

        engine.Tick(o, cfg, host, 2000);
        Check(log.requestedSlot == 2 && log.lastMoveDir == kMoveDirBackward && log.lastMoveType == kMoveEventDash,
              "PolicyEngine rushed Marksman requests knockdown gun and dashes backward");
    }

    // Scenario C: Brawler detects enemy whiff -> WhiffPunish rushes and attacks.
    {
        MockHostLog log{};
        auto host = MakeMockHost(log);
        PolicyTarget tgt{};
        tgt.id = 52; tgt.hp = 2000; tgt.maxHp = 2000; tgt.alive = true;
        tgt.distance = 220.0f; tgt.rangedDistance = 220.0f; tgt.meleeDistance = 220.0f;
        tgt.visible = tgt.perceptionVisible = tgt.meleeVisible = tgt.rangedVisible = true;
        tgt.enemy = tgt.attackable = true;
        tgt.meleeSwinging = true;
        tgt.point = {0, 0, 220}; tgt.ground = {0, 0, 220};
        tgt.forward = {0, 0, -1};

        PolicyObservation o{};
        o.valid = true; o.id = 12; o.generation = 1; o.hp = 250; o.maxHp = 1000;
        o.grounded = true; o.attackNeutral = true; o.meleeRole = true;
        o.caps.unitId = 10001; o.caps.unitAttribute = 0; o.caps.selectedSlot = 0; o.caps.boostFraction = 0.85f;
        o.caps.weapons[0] = MakeWeapon(0, WeaponKind::Melee, 750, 1100, 260, true, true, 200, false, false, false, 5);
        o.caps.weapons[1] = MakeWeapon(1, WeaponKind::Hitscan, 2000, 700, 400);
        o.targets = &tgt; o.targetCount = 1;

        engine.Tick(o, cfg, host, 3000);
        Check(engine.FindState(12)->lastMeleeMode == battle_ai::tactics::MeleeMode::Bait && !log.fire,
              "PolicyEngine brawler baits enemy melee swing and holds sword fire");

        tgt.meleeSwinging = false;
        engine.Tick(o, cfg, host, 3300);
        Check(engine.FindState(12)->lastMeleeMode == battle_ai::tactics::MeleeMode::WhiffPunish && log.fire,
              "PolicyEngine brawler punishes clean enemy whiff with immediate melee commit");
    }
}

}  // namespace

int main() {
    TestNativeCapabilitySemanticDecoding();
    TestUnitTactics();
    TestBoostPolicy();
    TestPilotReads();
    TestMeleeTactics();
    TestFormTactics();
    TestPolicyEngineEndToEnd();
    std::printf("battle_ai_tactics_test: %d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
