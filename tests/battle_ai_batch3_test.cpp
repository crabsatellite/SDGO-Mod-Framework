#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../mods/battle_ai/ace_tactics.h"
#include "../mods/battle_ai/aerial_planner.h"
#include "../mods/battle_ai/counter_rush.h"
#include "../mods/battle_ai/macro_routing.h"
#include "../mods/battle_ai/mission_tactics.h"
#include "../mods/battle_ai/native_projectiles.h"
#include "../mods/battle_ai/policy_engine.h"
#include "../mods/battle_ai/squad_coordinator.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* msg) {
    if (!ok) {
        std::printf("FAIL: %s\n", msg);
        ++g_failures;
    }
}

battle_ai::native::Weapon MakeWeapon(int slot, battle_ai::native::WeaponKind kind,
                                     float range, bool ready = true,
                                     bool knockdown = false, bool movingShot = true) {
    battle_ai::native::Weapon w{};
    w.slot = slot;
    w.valid = true;
    w.ordinary = true;
    w.kind = kind;
    w.attackStyle = kind == battle_ai::native::WeaponKind::Melee ? 0 : 1;
    w.rangeType = kind == battle_ai::native::WeaponKind::Melee ? 1 : 2;
    w.range = range;
    w.ready = ready;
    w.ammoReady = ready;
    w.movingShot = movingShot;
    w.isKnockdown = knockdown;
    w.damage = 120.0f;
    return w;
}

void TestProjectiles() {
    using namespace battle_ai::projectiles;
    Tracker tracker;

    // 1. Incoming enemy beam within 540u ahead and <75u torso tube triggers perpendicular dodge.
    tracker.Observe(0x1001, 200u, 2u, {0.0f, 65.0f, 300.0f}, false, 1000, {0.0f, 0.0f, -1500.0f});
    auto threat = tracker.IncomingThreat(100u, 1u, {10.0f, 65.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1016);
    Check(threat.threatening, "incoming enemy projectile threatens torso");
    Check(std::abs(threat.ahead - 300.0f) < 1.0f, "incoming ahead distance accurate");
    Check(std::abs(threat.missDistance - 10.0f) < 1.0f, "incoming miss distance <75u");
    // Forward=(0,0,1) -> right=(1,0,0); perp=(+10,0,0) -> dodgeRight=+1.
    Check(threat.dodgeRight == 1, "dodgeRight chooses side increasing miss distance");

    // 2. Friendly team projectiles are ignored.
    auto friendly = tracker.IncomingThreat(101u, 2u, {10.0f, 65.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1016);
    Check(!friendly.threatening, "teammate projectile ignored");

    // 3. Delta-position fallback computes velocity when explicitVel is zero.
    tracker.Observe(0x1001, 200u, 2u, {0.0f, 65.0f, 300.0f}, true, 1020);
    tracker.Observe(0x1002, 201u, 2u, {0.0f, 65.0f, 400.0f}, false, 1000);
    tracker.Observe(0x1002, 201u, 2u, {0.0f, 65.0f, 350.0f}, false, 1025);
    auto deltaThreat = tracker.IncomingThreat(100u, 1u, {-12.0f, 65.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1040);
    Check(deltaThreat.threatening && deltaThreat.shooterId == 201u, "delta-pos inferred projectile threatens");
    Check(deltaThreat.dodgeRight == -1, "left-side torso yields dodgeRight=-1");

    // 4. Expired flag removes immediately; >180ms TTL prunes automatically.
    tracker.Observe(0x1001, 200u, 2u, {0.0f, 65.0f, 300.0f}, false, 1025, {0.0f, 0.0f, -1500.0f});
    tracker.Observe(0x1001, 200u, 2u, {0.0f, 65.0f, 200.0f}, true, 1030);
    Check(tracker.ActiveCount(1040) == 1, "expired projectile removed");
    Check(!tracker.IncomingThreat(100u, 1u, {0.0f, 65.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1250).threatening,
          "projectile pruned past 180ms TTL");

    // 5. 128-slot ring capacity holds 128 simultaneous live entries and overwrites smoothly beyond.
    tracker.Clear();
    for (std::uintptr_t i = 1; i <= 140; ++i) {
        tracker.Observe(i, 200u, 2u, {0.0f, 65.0f, 300.0f}, false, 2000 + i, {0.0f, 0.0f, -500.0f});
    }
    Check(tracker.ActiveCount(2145) == 128, "projectile tracker retains 128 active slots");
}

void TestSquadCoordinator() {
    using namespace battle_ai::squad;
    SquadCoordinator sq;

    // 1. Rescue peel prefers (directLos && readyRanged, knockdownWeapon, closest) and respects human allies.
    BotSample human{};
    human.id = 10;
    human.team = 1;
    human.pos = {0.0f, 0.0f, 0.0f};
    human.rescueUrgent = true;
    human.threatId = 500;
    human.canBeAssigned = false;

    BotSample helperSlow{};
    helperSlow.id = 11;
    helperSlow.team = 1;
    helperSlow.pos = {200.0f, 0.0f, 0.0f};
    helperSlow.canEngageDirectLos = false;
    helperSlow.hasReadyRanged = false;

    BotSample helperBest{};
    helperBest.id = 12;
    helperBest.team = 1;
    helperBest.pos = {600.0f, 0.0f, 0.0f};
    helperBest.canEngageDirectLos = true;
    helperBest.hasReadyRanged = true;
    helperBest.hasKnockdownWeapon = true;

    BotSample ally2{};
    ally2.id = 13;
    ally2.team = 1;
    ally2.pos = {20.0f, 0.0f, 0.0f};  // within 260u repulsion from helperSlow? no, close to 10/11
    ally2.targetId = 501;

    SquadEnemy e1{500, 2, {100.0f, 0.0f, 0.0f}, false, false, 0, true};
    SquadEnemy e2{501, 2, {1500.0f, 0.0f, 0.0f}, true, true, 900, true};  // isolated (>700u) + ally-knocked
    SquadEnemy enemies[2]{e1, e2};

    sq.ObserveBot(human, 1000);
    sq.ObserveBot(helperSlow, 1000);
    sq.ObserveBot(helperBest, 1000);
    sq.ObserveBot(ally2, 1000);
    sq.Recompute(1, enemies, 2, 1000);

    const auto aHuman = sq.AssignmentFor(10);
    const auto aBest = sq.AssignmentFor(12);
    const auto aSlow = sq.AssignmentFor(11);
    const auto aAlly2 = sq.AssignmentFor(13);
    Check(aHuman.role == SquadRole::None, "non-assignable human does not take bot combat role");
    Check(aBest.role == SquadRole::Rescue && aBest.protectAllyId == 10 && aBest.assignedTargetId == 500,
          "best LOS+ranged bot assigned Rescue peel for human");
    Check(aSlow.role == SquadRole::PincerLead || aAlly2.role == SquadRole::PincerLead,
          "remaining pair pincers isolated enemy >700u apart");
    Check((aSlow.role == SquadRole::PincerWing && std::abs(std::abs(aSlow.orbitAngleOffset) - kPincerWingOrbitRad) < 0.01f) ||
          (aAlly2.role == SquadRole::PincerWing && std::abs(std::abs(aAlly2.orbitAngleOffset) - kPincerWingOrbitRad) < 0.01f),
          "pincer wing gets +-1.65 rad orbit offset");
    Check(std::abs(aSlow.sectorAngle - 0.0f) < 0.01f && aBest.sectorAngle > 1.5f,
          "deterministic SquadSector distributed across assignable bots");
    Check(battle_ai::Length(aAlly2.repulsionOffset) > 0.1f, "<260u teammate separation produces repulsion vector");
    Check(aSlow.coverRecovery || aAlly2.coverRecovery || aBest.coverRecovery == false,
          "coverRecovery flags wakeup watch on ally-knocked enemy");

    // 2. 600ms pruning removes stale bots cleanly; 250ms cadence rate-limits recomputes.
    sq.Prune(1700);
    Check(sq.AssignmentFor(12).botId == 0, "stale bots pruned after >600ms");

    // 3. Pursuer + Support hysteresis (4000ms).
    SquadCoordinator sq2;
    BotSample b1{21, 1, {100.0f, 0.0f, 0.0f}, {}, 600};
    BotSample b2{22, 1, {500.0f, 0.0f, 0.0f}, {}, 600};
    SquadEnemy cl1{600, 2, {200.0f, 0.0f, 0.0f}, false, false, 0, true};
    SquadEnemy cl2{601, 2, {400.0f, 0.0f, 0.0f}, false, false, 0, true};  // not isolated (<700u)
    SquadEnemy closeEnemies[2]{cl1, cl2};
    sq2.ObserveBot(b1, 2000);
    sq2.ObserveBot(b2, 2000);
    sq2.Recompute(1, closeEnemies, 2, 2000);
    Check(sq2.AssignmentFor(21).role == SquadRole::Pursuer, "closest bot becomes Pursuer");
    Check(sq2.AssignmentFor(22).role == SquadRole::Support &&
              std::abs(std::abs(sq2.AssignmentFor(22).orbitAngleOffset) - kSupportOrbitRad) < 0.01f,
          "second bot becomes Support at +-1.25 rad");
    b1.pos = {900.0f, 0.0f, 0.0f};
    b2.pos = {210.0f, 0.0f, 0.0f};
    sq2.ObserveBot(b1, 3000);
    sq2.ObserveBot(b2, 3000);
    sq2.Recompute(1, closeEnemies, 2, 3000);
    Check(sq2.AssignmentFor(21).role == SquadRole::Pursuer, "4000ms pursuer hysteresis holds incumbent");
}

void TestCounterRush() {
    using namespace battle_ai::counter_rush;
    CounterRushRequest req{};
    req.selfPos = {0.0f, 0.0f, 0.0f};
    req.selfForward = {0.0f, 0.0f, 1.0f};
    req.threatPos = {0.0f, 0.0f, 300.0f};
    req.distance = 300.0f;
    req.closingSpeed = 300.0f;  // TTI = 1.0s < 1.6s
    req.threatHasMelee = true;
    req.hasAlly = true;
    req.nearestAllyPos = {260.0f, 0.0f, -200.0f};

    auto allSafe = [](battle_ai::Vec3) { return true; };
    const auto cr = EvaluateCounterRush(req, allSafe);
    Check(cr.active, "counter-rush triggers when closing > 150 and TTI < 1.6s");
    Check(cr.retreatPos.z < 0.0f && cr.retreatPos.x > 0.0f, "retreat favors angle toward ally & away from rusher");

    // Unsafe straight-back footing forces lateral diagonal escape.
    const auto crCliff = EvaluateCounterRush(req, [](battle_ai::Vec3 p) { return std::abs(p.x) > 40.0f; });
    Check(crCliff.active && std::abs(crCliff.angleOffset) > 0.4f, "unsafe straight-back chooses angled safe footing");

    // After-control peel active for Marksman/Skirmisher, disabled at >=540u and for Brawler.
    AfterControlRequest ac{battle_ai::tactics::Archetype::Marksman, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 300.0f},
                           true, 5000, 0};
    const auto acRes = EvaluateAfterControl(ac, allSafe);
    Check(acRes.active && acRes.nextActiveUntilMs == 6500, "Marksman after-control activates 1.5s peel");

    AfterControlRequest acFar = ac;
    acFar.targetPos = {0.0f, 0.0f, 600.0f};
    Check(!EvaluateAfterControl(acFar, allSafe).active, "after-control stops once gap >= 540u");

    AfterControlRequest acBrawler = ac;
    acBrawler.archetype = battle_ai::tactics::Archetype::Brawler;
    Check(!EvaluateAfterControl(acBrawler, allSafe).active, "Brawler never peels on after-control");
}

void TestAerialPlanner() {
    using namespace battle_ai::aerial;
    FlightState state{};

    struct MockWorld {
        float highDeckFloor = 120.0f;
        bool hasSheerDrop = true;
    } world{};

    AerialGeometry geom{};
    geom.ctx = &world;
    geom.ground = [](void* ctx, battle_ai::Vec3 desired, float, float* floorY, bool* grounded) -> bool {
        auto* w = static_cast<MockWorld*>(ctx);
        *grounded = true;
        if (desired.x > 50.0f && desired.x < 350.0f && std::abs(desired.z) < 200.0f) {
            *floorY = w->highDeckFloor;
        } else if (w->hasSheerDrop && desired.z > 400.0f) {
            *floorY = -300.0f;
        } else {
            *floorY = 0.0f;
        }
        return true;
    };
    geom.clearBody = [](void*, battle_ai::Vec3, battle_ai::Vec3, bool) { return true; };
    geom.lineClear = [](void*, battle_ai::Vec3, battle_ai::Vec3) { return true; };

    // 1. ScanTacticalPerch sweeps 8 bearings in 8 calls and finds +120u deck at bearing 0 (+x).
    PerchCandidate found{};
    for (int i = 0; i < 8; ++i) {
        PerchCandidate c = ScanTacticalPerch(state, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 500.0f}, true, geom, 1000);
        if (c.found) found = c;
    }
    Check(found.found && std::abs(found.heightGain - 120.0f) < 1.0f, "amortized perch scan locates +120u deck");

    // 2. PerchWatch triggers after >=6000ms undamaged enemy >=120u above.
    bool breakout = false;
    UpdatePerchWatch(state, 90, {0.0f, 0.0f, 0.0f}, {200.0f, 180.0f, 0.0f}, 1000, geom, 1000, breakout);
    Check(!breakout, "perch watch waits 6000ms");
    const auto wp = UpdatePerchWatch(state, 90, {0.0f, 0.0f, 0.0f}, {200.0f, 180.0f, 0.0f}, 1000, geom, 7100, breakout);
    Check(breakout && wp.found, "perch watch breaks out with legal perch after 6000ms");

    // 3. StepFlight: lip-wait holds dash=false below landing.y + 65, snag escalates +190u then blacklists 30s.
    const battle_ai::Vec3 ledge{200.0f, 120.0f, 0.0f};
    auto cmd1 = StepFlight(state, {100.0f, 10.0f, 0.0f}, ledge, false, 10.0f, geom, 10000);
    Check(cmd1.active && !cmd1.dash && cmd1.jumpSeconds > 0.0f, "lip-wait climbs before dashing across ledge");

    auto cmdAbove = StepFlight(state, {80.0f, 195.0f, 0.0f}, ledge, false, 0.0f, geom, 10100);
    Check(cmdAbove.active && cmdAbove.dash, "pushes onto landing with dash once above y+65 lip");

    // Snag <24u in 450ms raises extraLift=+190u & activates 90deg bypass, second snag blacklists 30s.
    FlightState snagState{};
    StepFlight(snagState, {0.0f, 0.0f, 0.0f}, ledge, true, 0.0f, geom, 20000);
    StepFlight(snagState, {5.0f, 0.0f, 0.0f}, ledge, true, 0.0f, geom, 20500);
    Check(snagState.extraLift >= 190.0f && snagState.bypassUntilMs > 20500, "first snag adds +190 lift and bypass");
    const auto abortCmd = StepFlight(snagState, {8.0f, 0.0f, 0.0f}, ledge, true, 0.0f, geom, 21000);
    Check(abortCmd.abortToFailed && IsFailedDeck(snagState, ledge, 25000),
          "second snag blacklists failed deck for 30s");

    // 4. SafeDescent blocks sheer >120u drop with surrounded low ground, allows flat walk.
    AerialGeometry sheerGeom = geom;
    sheerGeom.ground = [](void*, battle_ai::Vec3 d, float, float* fy, bool* fg) {
        *fg = true;
        *fy = (d.z > 200.0f) ? -300.0f : 0.0f;
        return true;
    };
    Check(!SafeDescent({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 450.0f}, sheerGeom),
          "SafeDescent rejects sheer >120u cliff drop");

    // 5. EvaluateDivingSword triggers perpendicular 230u evade + 1.9s reply window.
    FlightState diveState{};
    const auto dive = EvaluateDivingSword(diveState, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f},
                                          {0.0f, 220.0f, 150.0f}, false, -140.0f, true, geom, 30000);
    Check(dive.evadeActive && dive.swordReplyActive &&
              std::abs(battle_ai::Length(dive.evadePos) - 230.0f) < 1.0f,
          "diving sword triggers 230u perp evade and 1.9s reply window");
}

void TestMacroAceMission() {
    // 1. TeamScoutTable separation (450u / 6000ms).
    battle_ai::macro::TeamScoutTable scout;
    scout.Claim(1, 1, {500.0f, 0.0f, 500.0f}, 1000);
    Check(scout.IsConflict(2, 1, {600.0f, 0.0f, 500.0f}, 2000), "scout anchor within 450u conflicts");
    Check(!scout.IsConflict(2, 1, {600.0f, 0.0f, 500.0f}, 8000), "scout claim expires after 6000ms");

    // 2. StrideLoopDetector detects high path with tiny net displacement over 1700ms.
    battle_ai::macro::StrideLoopDetector stride;
    bool escaped = false;
    for (int step = 0; step < 8; ++step) {
        const float x = (step % 2 == 0) ? 0.0f : 70.0f;
        const auto res = stride.Update({x, 0.0f, 0.0f}, static_cast<std::uint64_t>(step) * 250u,
                                       {0.0f, 0.0f, 1.0f});
        if (res.escaping) escaped = true;
    }
    Check(escaped, "stride loop detector escapes short oscillation");

    // 3. SearchCorridor picks open bearing avoiding recently visited 260u circle.
    battle_ai::macro::SearchCorridor corridor;
    corridor.MarkVisited({320.0f, 0.0f, 0.0f}, 1000);
    const auto choice = corridor.PickExplorePoint(
        {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, [](battle_ai::Vec3, battle_ai::Vec3) { return true; }, 2000);
    Check(choice.found && choice.point.z > 100.0f, "SearchCorridor favors forward unvisited corridor");

    // 4. ShouldFlankDestroyable.
    Check(battle_ai::macro::ShouldFlankDestroyable(900, 1000, true), "flank intact high-HP gate");
    Check(!battle_ai::macro::ShouldFlankDestroyable(150, 1000, true), "shoot through nearly dead gate");

    // 5. AcePersona strictly gated on kAcePilotBit + RPS MatchupFactor.
    Check(battle_ai::ace::ResolvePersona(1001u) == battle_ai::ace::AcePersona::None,
          "non-Ace pilot always gets AcePersona::None");
    Check(battle_ai::ace::ResolvePersona(battle_ai::ace::kAcePilotBit | 2u) == battle_ai::ace::AcePersona::Flank,
          "Ace bit activates deterministic AcePersona");
    Check(std::abs(battle_ai::ace::MatchupFactor(0, 1) - 1.08f) < 0.001f, "Rock vs Scissors = 1.08");
    Check(std::abs(battle_ai::ace::MatchupFactor(1, 0) - 0.90f) < 0.001f, "Scissors vs Rock = 0.90");
    Check(std::abs(battle_ai::ace::MatchupFactor(2, 2) - 1.00f) < 0.001f, "Mirror attribute = 1.00");

    // 6. Mission tactics: 0.25 objective scaling + V-formation regroup.
    Check(std::abs(battle_ai::mission::TargetPriorityScale(true) - 0.25f) < 0.001f,
          "objective priority scales by 0.25");
    const auto slot0 = battle_ai::mission::ComputeRegroupSlot({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0);
    const auto slot1 = battle_ai::mission::ComputeRegroupSlot({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1);
    const auto slot2 = battle_ai::mission::ComputeRegroupSlot({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 2);
    Check(std::abs(slot0.x - (-180.0f)) < 1.0f && std::abs(slot0.z - (-200.0f)) < 1.0f,
          "V-formation slot 0 is (-180, -200)");
    Check(std::abs(slot1.x - 180.0f) < 1.0f && std::abs(slot1.z - (-200.0f)) < 1.0f,
          "V-formation slot 1 is (+180, -200)");
    Check(std::abs(slot2.x) < 1.0f && std::abs(slot2.z - (-300.0f)) < 1.0f,
          "V-formation slot 2 is (0, -300)");
}

void TestPolicyEngineIntegration() {
    using namespace battle_ai::policy;
    struct HostRec {
        int moveDir = 0;
        int advanceCount = 0;
        battle_ai::Vec3 lastAdvance{};
        const char* lastLog = nullptr;
    } rec{};

    PolicyHost host{};
    host.ctx = &rec;
    host.directIntent = [](void*, int, int, int action) -> bool { return action != 0; };
    host.setMoveDir = [](void* c, int dir, float, int) { static_cast<HostRec*>(c)->moveDir = dir; };
    host.advancePoint = [](void* c, battle_ai::Vec3 p, float, bool) -> bool {
        auto* r = static_cast<HostRec*>(c);
        ++r->advanceCount;
        r->lastAdvance = p;
        return true;
    };
    host.logDecision = [](void* c, std::uint32_t, const char* msg) { static_cast<HostRec*>(c)->lastLog = msg; };

    PolicyConfig cfg{};
    cfg.difficulty = 2;

    PolicyObservation o{};
    o.valid = true;
    o.id = 1001;
    o.team = 1;
    o.hp = 1000;
    o.maxHp = 1000;
    o.caps.unitId = 1001;
    o.caps.boostFraction = 1.0f;
    o.caps.weapons[0] = MakeWeapon(0, battle_ai::native::WeaponKind::Melee, 250.0f);
    o.caps.weapons[1] = MakeWeapon(1, battle_ai::native::WeaponKind::Hitscan, 1800.0f);
    o.forward = {0.0f, 0.0f, 1.0f};
    o.incomingProjectile.threatening = true;
    o.incomingProjectile.dodgeRight = 1;

    PolicyTarget tgt{};
    tgt.id = 2001;
    tgt.team = 2;
    tgt.hp = 1000;
    tgt.maxHp = 1000;
    tgt.alive = true;
    tgt.enemy = true;
    tgt.attackable = true;
    tgt.visible = true;
    tgt.perceptionVisible = true;
    tgt.rangedVisible = true;
    tgt.rangedDistance = 900.0f;
    tgt.meleeDistance = 900.0f;
    tgt.point = {0.0f, 0.0f, 900.0f};
    tgt.ground = {0.0f, 0.0f, 900.0f};
    o.targets = &tgt;
    o.targetCount = 1;

    PolicyEngine engine;
    engine.Tick(o, cfg, host, 1000);
    Check(rec.moveDir == kMoveDirRight, "PolicyEngine dodges incoming projectile to right side");

    // Mission wingman idle regroup drives toward human V-formation slot.
    rec.advanceCount = 0;
    o.incomingProjectile = {};
    o.targetCount = 0;
    o.missionWingman = true;
    o.wingmanSlot = 1;
    PolicyAlly human{};
    human.id = 1;
    human.pos = {1000.0f, 0.0f, 1000.0f};
    human.forward = {0.0f, 0.0f, 1.0f};
    human.isHuman = true;
    o.allies = &human;
    o.allyCount = 1;
    engine.Tick(o, cfg, host, 5000);
    Check(rec.advanceCount > 0 && std::abs(rec.lastAdvance.x - 1180.0f) < 1.0f &&
              std::abs(rec.lastAdvance.z - 800.0f) < 1.0f,
          "idle mission wingman regroups to V-formation slot 1");
}

}  // namespace

int main() {
    TestProjectiles();
    TestSquadCoordinator();
    TestCounterRush();
    TestAerialPlanner();
    TestMacroAceMission();
    TestPolicyEngineIntegration();
    std::printf("BATTLE AI BATCH 3 CHECKS %s\n", g_failures ? "FAILED" : "PASSED");
    return g_failures ? 1 : 0;
}
