#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>

#include "ace_tactics.h"
#include "aerial_planner.h"
#include "boost_policy.h"
#include "combat_math.h"
#include "counter_rush.h"
#include "form_tactics.h"
#include "macro_routing.h"
#include "melee_tactics.h"
#include "mission_tactics.h"
#include "native_capabilities.h"
#include "native_projectiles.h"
#include "pilot_reads.h"
#include "squad_coordinator.h"
#include "unit_tactics.h"

namespace battle_ai::policy {

// Verified GOnline-54BE1568 CNPC movement enums (chunk_005.c:3742-3776).
constexpr int kMoveEventMove = 2;
constexpr int kMoveEventDash = 3;
constexpr int kMoveDirForward = 1;
constexpr int kMoveDirBackward = 2;
constexpr int kMoveDirRight = 3;
constexpr int kMoveDirLeft = 4;

struct PolicyConfig {
    int difficulty = 1;
    bool autoTransform = true;
    bool airStrafe = true;
    bool logDecisions = false;
    int farTargetSlack = 900;
    int farTargetRatioPercent = 200;
    int targetHoldMs = 0;
    int weaponHoldMs = 0;
    int attackIntervalMs = 0;
    int strafeSwitchMs = 450;
    float strafeDistance = 400.0f;
    int jumpMs = 600;
    int jumpCooldownMs = 1500;
    int boostReservePercent = 20;
    int threatMemoryMs = 1600;
    int stuckMs = 1400;
    float progressDistance = 30.0f;
    float arrivalDistance = 100.0f;
    int recoveryMs = 650;
    int recoveryCooldownMs = 1000;
    float recoveryDistance = 350.0f;
    int repathMs = 700;
    int targetMemoryMs = 2500;
    int coverChance = 90;
    int coverSearchMs = 1600;
    int coverTimeoutMs = 2200;
    float orbwalkStep = 120.0f;
    int orbwalkMs = 180;
    int flankMs = 750;
};

struct PolicyTarget {
    std::uint32_t id = 0;
    int hp = 0;
    int maxHp = 0;
    bool alive = false;
    float distance = 0.0f;
    float rangedDistance = 0.0f;
    float meleeDistance = 0.0f;
    bool visible = false;
    bool perceptionVisible = false;
    bool rangedVisible = false;
    bool meleeVisible = false;
    bool enemy = false;
    bool attackable = false;
    bool rangedFiring = false;
    bool meleeTracking = false;
    bool meleeSwinging = false;
    bool hurt = false;
    bool damageProtected = false;
    bool teamVisible = false;
    bool mapObstacle = false;
    bool meleeApproaching = false;
    bool remembered = false;
    bool grounded = true;
    float verticalVelocity = 0.0f;
    bool landingStagger = false;
    bool knockedDown = false;
    bool alliedComboActive = false;
    std::uint32_t selectedTarget = 0;
    std::uint32_t attackState = 0;
    float meleeRange = 300.0f;
    Vec3 point{};
    Vec3 ground{};
    Vec3 velocity{};
    Vec3 forward{};
    std::uint8_t unitAttribute = 255;
    bool missionObjective = false;
    bool cloaked = false;
    std::uint32_t team = 0;
};

struct PolicyAlly {
    std::uint32_t id = 0;
    std::uint32_t selectedTarget = 0;
    Vec3 pos{};
    bool meleeTracking = false;
    bool meleeSwinging = false;
    std::uint32_t rangedTarget = 0;
    std::uint64_t rangedAt = 0;
    std::uint32_t contactTarget = 0;
    std::uint64_t contactAt = 0;
    Vec3 forward{};
    bool hurt = false;
    bool isHuman = false;
    std::uint32_t meleeAttacker = 0;
};

struct PolicyObservation {
    bool valid = false;
    bool transforming = false;
    native::Capabilities caps{};
    bool hasOtherForm = false;
    bool otherFormAllowed = false;
    native::Capabilities otherForm{};

    std::uint32_t id = 0;
    std::uint64_t generation = 0;
    int hp = 0;
    int maxHp = 0;
    Vec3 pos{};
    Vec3 goal{};
    bool moving = false;
    bool goalKnown = false;
    bool hurt = false;
    bool hurtRecently = false;
    bool forcedMoving = false;
    bool grounded = true;
    float verticalVelocity = 0.0f;
    bool landingStagger = false;
    bool canJump = false;
    bool meleeRole = false;
    std::uint32_t formRevision = 0;

    std::uint32_t movementState = 0;
    std::uint32_t movementPending = 0;
    bool rangedBusy = false;
    bool meleeTracking = false;
    bool meleeSwinging = false;
    bool comboKnown = false;
    int comboIndex = 0;
    int comboMax = 0;
    bool chainWindow = false;
    bool meleePressure = false;
    bool attackNeutral = false;
    bool moveCancelOpen = false;
    std::uint32_t nativeTarget = 0;
    std::uint32_t meleeAttacker = 0;
    std::uint32_t actionHandle = 0;

    bool specialSelected = false;
    bool specialAvailable = false;
    bool spReady = false;
    bool specialControlAllowed = false;
    float specialRange = 0.0f;
    bool specialAcknowledged = false;
    std::uint64_t specialFinished = 0;
    std::uint64_t specialAckSequence = 0;

    std::uint64_t shots = 0;
    std::uint32_t contactTarget = 0;
    std::uint64_t contactAt = 0;
    int contactCombo = -1;
    std::uint32_t contactAction = 0;

    bool defenceMoving = false;
    bool routeActive = false;
    bool routePlanning = false;
    bool movementRecovery = false;
    bool transportCommitted = false;
    bool transportLanding = false;
    bool transportMotorReserved = false;
    bool transportWaiting = false;
    std::uint64_t transportCompleted = 0;

    const PolicyTarget* targets = nullptr;
    std::size_t targetCount = 0;
    bool hasObstacle = false;
    PolicyTarget obstacle{};
    const PolicyAlly* allies = nullptr;
    std::size_t allyCount = 0;

    std::uint32_t team = 0;
    std::uint32_t pilotId = 0;
    Vec3 forward{};
    bool missionWingman = false;
    int wingmanSlot = 0;
    projectiles::IncomingProjectileThreat incomingProjectile{};
};

struct CoverQueryResult {
    bool valid = false;
    bool pending = false;
    Vec3 hide{};
    Vec3 peek{};
};

struct PolicyHost {
    void* ctx = nullptr;
    void (*setAttackOnOff)(void*, bool) = nullptr;
    void (*setAttackTarget)(void*, std::uint32_t) = nullptr;
    void (*moveStop)(void*) = nullptr;
    void (*setMoveType)(void*, int) = nullptr;
    void (*setJumpTime)(void*, float) = nullptr;
    void (*setMoveDir)(void*, int, float, int) = nullptr;
    bool (*requestWeapon)(void*, int) = nullptr;
    bool (*requestTransform)(void*) = nullptr;
    bool (*releaseHeldIntent)(void*) = nullptr;
    void (*aimTarget)(void*, std::uint32_t) = nullptr;
    void (*cadence)(void*, int) = nullptr;
    void (*recoveryMode)(void*, bool) = nullptr;
    void (*meleeGate)(void*, bool, bool) = nullptr;
    void (*profileLease)(void*, int) = nullptr;
    void (*cancelRoute)(void*, bool) = nullptr;
    void (*routeMotion)(void*, int) = nullptr;
    int (*route)(void*, std::uint32_t, bool, const Vec3*, bool) = nullptr;
    bool (*advancePoint)(void*, Vec3, float, bool) = nullptr;
    bool (*exploreMap)(void*) = nullptr;
    void (*enableNavigationJump)(void*) = nullptr;
    int (*fallEscape)(void*, double) = nullptr;
    int (*nativeFallback)(void*, bool) = nullptr;
    bool (*directIntent)(void*, int, int, int) = nullptr;
    bool (*safeStep)(void*, int, float, int, int, int, int, int&, float&) = nullptr;
    bool (*chance)(void*, int) = nullptr;
    CoverQueryResult (*cover)(void*, std::uint32_t, Vec3, int) = nullptr;
    void (*logDecision)(void*, std::uint32_t, const char*) = nullptr;
    bool (*footOk)(void*, Vec3) = nullptr;
    aerial::AerialGeometry aerialGeom{};
};

struct TargetMemoryEntry {
    PolicyTarget target{};
    std::uint64_t seen = 0;
};

struct WeaveState {
    enum class Stage : std::uint8_t { None, Release, Shoot, Return, Finish };
    Stage stage = Stage::None;
    std::uint32_t target = 0;
    std::uint64_t started = 0;
    std::uint64_t shotsBaseline = 0;
    std::uint64_t goal = 1;
};

struct CoverState {
    enum class Stage : std::uint8_t { None, Peek, Tuck };
    Stage stage = Stage::None;
    std::uint32_t target = 0;
    Vec3 hide{};
    Vec3 peek{};
    std::uint64_t started = 0;
    std::uint64_t shotsBaseline = 0;
    std::uint64_t retryAt = 0;
    std::uint64_t routeAt = 0;
    bool hasRouteAt = false;
};

struct SpecialLeaseState {
    bool active = false;
    bool startedBusy = false;
    bool returning = false;
    bool defensive = false;
    std::uint32_t target = 0;
    int returnSlot = -1;
    std::uint64_t started = 0;
    std::uint64_t neutralAt = 0;
    std::uint64_t returnAt = 0;
    std::uint64_t finishedBaseline = 0;
    std::uint64_t ackBaseline = 0;
};

struct UnitPolicyState {
    std::uint32_t id = 0;
    std::uint64_t generation = 0;
    std::uint64_t seen = 0;
    bool initialized = false;

    std::uint32_t unitId = 0;
    bool alternate = false;
    std::uint32_t formRevision = 0;
    bool hasUnitStamp = false;
    std::uint64_t formHoldUntil = 0;
    std::uint64_t formAttemptAt = 0;
    std::uint64_t tacticalFormCooldownUntil = 0;

    std::uint32_t target = 0;
    std::uint64_t targetAt = 0;
    int slot = -1;
    int requestedSlot = -1;
    std::uint64_t weaponAt = 0;
    bool switchLeft = false;

    std::uint64_t turnAt = 0;
    bool left = false;
    bool evadeBoost = false;
    std::uint64_t hopAt = 0;
    std::uint64_t groundTurnAt = 0;
    bool groundLeft = false;
    int groundDir = kMoveDirLeft;

    std::uint64_t repathAt = 0;
    std::uint64_t threatUntil = 0;
    bool noTargetLast = false;
    bool noOpponentIdle = false;
    bool exploring = false;
    bool routeWasActive = false;
    std::uint64_t transportCompleted = 0;
    bool hasTransportCompleted = false;

    bool movementIntent = false;
    std::uint64_t movementIntentAt = 0;
    Vec3 anchor{};
    Vec3 motionPos{};
    std::uint64_t progressAt = 0;
    std::uint64_t motionAt = 0;
    Vec3 verticalAnchor{};
    float verticalLowY = 0.0f;
    float verticalHighY = 0.0f;
    bool hasVerticalTrack = false;
    int attempt = 0;
    std::uint64_t recoveryAt = 0;
    std::uint64_t recoveryStartedAt = 0;
    std::uint64_t recoverUntil = 0;
    std::uint64_t routeRecoveryUntil = 0;
    std::uint64_t recoveryRetryAt = 0;
    std::uint64_t routePlanningAt = 0;
    bool recovering = false;
    int recoveryDir = 0;

    bool hasStationaryBoostAnchor = false;
    Vec3 stationaryBoostAnchor{};

    std::uint32_t meleeAdvanceTarget = 0;
    std::uint64_t meleeAdvanceAt = 0;
    bool meleeAdvanceBlocked = false;
    bool protectedMeleeGate = false;

    bool flanking = false;
    std::uint64_t flankAt = 0;

    WeaveState weave{};
    CoverState cover{};
    std::uint32_t coverSearching = 0;
    std::uint64_t coverAt = 0;
    bool peekLeft = false;

    std::uint64_t orbShots = 0;
    bool hasOrbShots = false;
    bool orbPending = false;
    std::uint64_t orbUntil = 0;
    bool orbLeft = false;

    bool cooldownMoving = false;
    bool cooldownLeft = false;
    std::uint64_t protectedRepathAt = 0;
    std::uint64_t protectedStepAt = 0;
    bool protectedLeft = false;

    SpecialLeaseState special{};
    bool orphanSpecial = false;
    std::uint64_t specialRetryAt = 0;

    // AI-2 per-unit tactical state.
    tactics::BoostState boost{};
    tactics::MeleeState melee{};
    tactics::MeleeMode lastMeleeMode = tactics::MeleeMode::None;
    tactics::Archetype lastArchetype = tactics::Archetype::Skirmisher;
    tactics::CombatResponse lastResponse = tactics::CombatResponse::HoldRange;
    const char* lastReason = nullptr;

    // AI-3 / AI-4 / AI-5 per-unit state.
    aerial::FlightState flight{};
    macro::StrideLoopDetector strideLoop{};
    macro::SearchCorridor searchCorridor{};
    std::uint64_t afterControlUntilMs = 0;
    squad::SquadRole lastSquadRole = squad::SquadRole::None;
    ace::AcePersona lastAcePersona = ace::AcePersona::None;

    std::unordered_map<std::uint32_t, TargetMemoryEntry> memory;
};

class PolicyEngine {
public:
    void Clear() {
        states_.clear();
        pilotReads_.Clear();
        squad_.Clear();
        enemyStates_.clear();
        sweepAt_ = 0;
    }

    tactics::PilotReads& Reads() noexcept { return pilotReads_; }
    const tactics::PilotReads& Reads() const noexcept { return pilotReads_; }
    const squad::SquadCoordinator& Squad() const noexcept { return squad_; }

    const UnitPolicyState* FindState(std::uint32_t unitId) const noexcept {
        auto it = states_.find(unitId);
        return it == states_.end() ? nullptr : &it->second;
    }

    int Tick(const PolicyObservation& o,
             const PolicyConfig& cfg,
             const PolicyHost& host,
             std::uint64_t now) {
        if (!o.valid) return 123;
        if (o.transforming) return 123;

        UnitPolicyState& s = StateFor(o, cfg, host, now);

        // Refresh turn-aware target kinematics & landing openings for every live enemy.
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& tgt = o.targets[i];
            if (!tgt.alive || !tgt.enemy) continue;
            tactics::TargetObservationSample sample{};
            sample.id = tgt.id;
            sample.generation = o.generation;
            sample.pos = tgt.point;
            sample.grounded = tgt.grounded;
            sample.verticalVelocity = tgt.verticalVelocity;
            sample.landingStagger = tgt.landingStagger;
            pilotReads_.Observe(sample, now);
        }

        const auto baseStyle = tactics::ClassifyUnitStyle(o.caps, o.meleeRole);
        const auto style = tactics::ReadyRangeStyle(baseStyle, o.caps);
        s.lastArchetype = style.archetype;
        s.lastAcePersona = ace::ResolvePersona(o.pilotId);

        const auto sqAsg = ObserveSquadAndTargets(o, s, now);
        s.lastSquadRole = sqAsg.role;

        if (!s.hasTransportCompleted || s.transportCompleted != o.transportCompleted) {
            if (s.hasTransportCompleted) {
                s.repathAt = 0;
                s.movementIntent = false;
            }
            s.transportCompleted = o.transportCompleted;
            s.hasTransportCompleted = true;
        }
        if (s.routeWasActive && !o.routeActive) {
            s.repathAt = 0;
            s.meleeAdvanceAt = 0;
        }
        s.routeWasActive = o.routeActive;

        if (!s.initialized && !o.forcedMoving && !o.transportMotorReserved) {
            s.initialized = true;
            if (host.nativeFallback) host.nativeFallback(host.ctx, true);
            if (host.enableNavigationJump) host.enableNavigationJump(host.ctx);
        }

        if (host.fallEscape) {
            const int escape = host.fallEscape(host.ctx, cfg.boostReservePercent / 100.0);
            if (escape == 2) {
                const float secs = static_cast<float>((std::min)(cfg.jumpMs, 300)) / 1000.0f;
                if (host.setJumpTime) host.setJumpTime(host.ctx, secs);
                s.repathAt = 0;
                s.exploring = false;
                s.movementIntent = false;
            }
            if (escape > 0) return 123;
        }

        const PolicyTarget* protectedTgt = FindProtectedTarget(o, s);
        const bool protectedHeld = protectedTgt && o.caps.meleeBusy &&
            (protectedTgt->id == s.target || protectedTgt->id == o.nativeTarget);
        if (protectedHeld) {
            s.protectedMeleeGate = true;
            s.weave = {};
        }
        if (s.protectedMeleeGate && !o.caps.meleeBusy) {
            s.protectedMeleeGate = false;
        }

        PolicyTarget rememberedCopy{};
        const PolicyTarget* t = PickTarget(o, s, style, sqAsg, cfg, now, rememberedCopy);
        bool releasingObstacle = false;
        t = SelectRouteObstacle(o, s, t, host, cfg, now, releasingObstacle);
        if (releasingObstacle) return 123;

        if (t && s.exploring) {
            if (host.cancelRoute) host.cancelRoute(host.ctx, true);
            s.exploring = false;
        }
        const std::uint32_t policyTargetId = t ? t->id : 0;

        if (TryChangeForm(o, s, t ? t : protectedTgt, style, cfg, host, now)) {
            return 123;
        }

        const bool deferSpecial =
            (s.weave.stage != WeaveState::Stage::None && !o.hurt) ||
            o.forcedMoving || o.transportMotorReserved;
        if (ProfileTick(o, s, policyTargetId, cfg, host, now, deferSpecial)) {
            s.weave = {};
            s.cover = {};
            s.recoverUntil = 0;
            s.recovering = false;
            s.movementIntent = false;
            s.anchor = o.pos;
            s.progressAt = now;
            if (host.recoveryMode) host.recoveryMode(host.ctx, false);
            return 123;
        }

        if (o.hp <= 0 || o.hurt) {
            s.movementIntent = false;
            s.recoverUntil = 0;
            s.recovering = false;
            if (host.cancelRoute) host.cancelRoute(host.ctx, false);
            s.weave = {};
            s.cover = {};
            if (host.meleeGate) host.meleeGate(host.ctx, false, false);
            if (host.recoveryMode) host.recoveryMode(host.ctx, false);
            return 0;
        }

        if (o.forcedMoving || o.transportMotorReserved) {
            if (host.cancelRoute) host.cancelRoute(host.ctx, false);
            s.exploring = false;
            s.movementIntent = false;
            s.recoverUntil = 0;
            s.recovering = false;
            if (host.recoveryMode) host.recoveryMode(host.ctx, false);
            bool fire = false;
            if (t) {
                for (const auto& w : o.caps.weapons) {
                    if (w.slot == o.caps.selectedSlot && InRange(w, *t, o.rangedBusy && w.slot == o.caps.selectedSlot)) {
                        fire = (w.ready || o.rangedBusy) && (!o.transportLanding || w.movingShot);
                    }
                }
            }
            if (host.aimTarget) host.aimTarget(host.ctx, fire && t ? t->id : 0);
            SafeSetFire(o, host, fire);
            if (host.cadence) host.cadence(host.ctx, 0);
            EmitLog(s, cfg, host, "map action owns the motor; keep legal attack output");
            return 123;
        }

        if (!t && !s.noTargetLast) {
            if (host.cancelRoute) host.cancelRoute(host.ctx, false);
            s.movementIntent = false;
            s.anchor = o.pos;
            s.progressAt = now;
        }
        s.noTargetLast = (t == nullptr);

        if (Recover(o, s, t ? t : protectedTgt, style, cfg, host, now)) {
            s.cover = {};
            s.flanking = false;
            s.orbUntil = 0;
            if (t) BindTarget(o, s, *t, cfg, host, now);
            const native::Weapon* nextW = nullptr;
            if (t) {
                const auto evalCtx = BuildWeaponContext(o, *t, style, true, cfg.difficulty, now);
                nextW = PickWeapon(o, *t, evalCtx, ForceKind::Ranged);
                if (host.meleeGate) host.meleeGate(host.ctx, true, false);
            }
            bool fire = false;
            if (t) {
                for (const auto& w : o.caps.weapons) {
                    if (tactics::IsOrdinaryWeapon(w) && w.slot == o.caps.selectedSlot &&
                        InRange(w, *t, o.rangedBusy) && w.movingShot &&
                        w.kind != native::WeaponKind::Melee) {
                        fire = w.ready || o.rangedBusy;
                    }
                }
            }
            if (host.aimTarget) host.aimTarget(host.ctx, fire && t ? t->id : 0);
            SafeSetFire(o, host, fire);
            if (host.cadence) host.cadence(host.ctx, 0);
            if (nextW && nextW->slot != o.caps.selectedSlot && host.requestWeapon) {
                host.requestWeapon(host.ctx, nextW->slot);
            }
            return 123;
        }

        if (s.weave.stage != WeaveState::Stage::None || o.caps.meleeBusy) {
            for (std::size_t i = 0; i < o.targetCount; ++i) {
                const auto& held = o.targets[i];
                if (held.id == s.target && held.alive && !held.damageProtected &&
                    held.attackable && (AnyVisible(held) || o.caps.meleeBusy)) {
                    t = &held;
                    break;
                }
            }
        }

        if (!t) {
            s.target = 0;
            s.weave = {};
            s.cover = {};
            if (protectedTgt) {
                if (s.exploring) {
                    if (host.cancelRoute) host.cancelRoute(host.ctx, false);
                    s.exploring = false;
                }
                s.noOpponentIdle = false;
                if (host.meleeGate) host.meleeGate(host.ctx, s.protectedMeleeGate, false);
                PositionForProtected(o, s, *protectedTgt, style, cfg, host, now);
                return 123;
            }
            SafeSetFire(o, host, false);
            if (host.aimTarget) host.aimTarget(host.ctx, 0);
            if (host.meleeGate) host.meleeGate(host.ctx, s.protectedMeleeGate, false);
            bool liveEnemy = false;
            for (std::size_t i = 0; i < o.targetCount; ++i) {
                if (o.targets[i].alive && o.targets[i].enemy) {
                    liveEnemy = true;
                    break;
                }
            }
            if (!o.caps.meleeBusy && !o.caps.specialBusy) {
                if (!o.rangedBusy && host.setAttackTarget) host.setAttackTarget(host.ctx, 0);
                if (liveEnemy) {
                    s.noOpponentIdle = false;
                    s.searchCorridor.MarkVisited(o.pos, now);
                    ApplyRouteMotion(o, s, tactics::BoostIntent::Chase, cfg, host, now);
                    bool explored = host.exploreMap && host.exploreMap(host.ctx);
                    if (!explored && host.advancePoint) {
                        const auto corridor = s.searchCorridor.PickExplorePoint(
                            o.pos, o.forward,
                            [&](Vec3 from, Vec3 to) {
                                const bool foot = !host.footOk || host.footOk(host.ctx, to);
                                return foot && host.aerialGeom.ClearBody(from, to, false);
                            },
                            now);
                        if (corridor.found) {
                            explored = host.advancePoint(host.ctx, corridor.point, 260.0f, false);
                        }
                    }
                    s.exploring = explored;
                    s.movementIntent = explored;
                    s.movementIntentAt = now;
                } else if (o.missionWingman && TryMissionRegroup(o, s, host)) {
                    EmitLog(s, cfg, host, "mission wingman V-formation regroup");
                    return 123;
                } else {
                    if (s.exploring) {
                        if (host.cancelRoute) host.cancelRoute(host.ctx, false);
                        s.exploring = false;
                    }
                    if (!s.noOpponentIdle && (o.moving || o.routeActive)) {
                        if (host.moveStop) host.moveStop(host.ctx);
                    }
                    s.noOpponentIdle = true;
                    s.movementIntent = false;
                }
            }
            EmitLog(s, cfg, host, liveEnemy ? "search public map routes for an unseen opponent" : "no remaining opponent");
            return 123;
        }

        s.noOpponentIdle = false;
        BindTarget(o, s, *t, cfg, host, now);

        // Compute enemy closing speed, committed-shot threat, and third-party threat.
        const float closingSpeed = ClosingSpeed(o.pos, *t);
        const bool committedShot = !t->mapObstacle &&
            tactics::DetectCommittedShot(o.pos, t->ground, t->forward, t->rangedFiring, t->attackState);
        if (t->rangedFiring || o.hurtRecently || committedShot) {
            s.threatUntil = now + static_cast<std::uint64_t>(cfg.threatMemoryMs);
        }
        const bool threat = now < s.threatUntil;
        const bool thirdPartyThreat = HasThirdPartyThreat(o, t->id);

        // Evaluate melee combo hit-confirm & rescue-abort when swinging.
        const auto comboSafety = tactics::EvaluateComboSafety(
            s.melee, o.meleeSwinging, o.comboKnown, o.comboIndex,
            t->id, o.contactTarget, o.contactAt, thirdPartyThreat, cfg.difficulty, now);

        ForceKind forced = ForceKind::None;
        bool waitingWeave = false;
        if (s.protectedMeleeGate && o.caps.meleeBusy) {
            if (host.meleeGate) host.meleeGate(host.ctx, true, false);
        } else if (comboSafety.abortCombo) {
            if (host.meleeGate) host.meleeGate(host.ctx, true, false);
            EmitLog(s, cfg, host, comboSafety.rescueThreat
                ? "melee rescue-abort: third-party threat detected"
                : "melee combo whiff-abort: unconfirmed swing");
        } else if (!t->mapObstacle) {
            forced = Weave(o, s, *t, cfg, host, now, waitingWeave);
        }
        if (waitingWeave) {
            EmitLog(s, cfg, host, "melee weave: release before finisher");
            return 123;
        }

        // Evaluate fighting-game melee neutral & combat response.
        const bool anyRangedAmmo = HasAnyRangedAmmo(o);
        const float distForRole = RoleDistance(style, *t);
        const bool targetAirborne = !t->grounded || std::fabs(t->verticalVelocity) > 45.0f;
        const float heightDiff = t->ground.y - o.pos.y;
        const auto response = tactics::ComputeCombatResponse(
            style, anyRangedAmmo, distForRole, closingSpeed, targetAirborne, heightDiff);
        s.lastResponse = response;

        tactics::MeleeContext meleeCtx = BuildMeleeContext(o, *t, style, cfg.difficulty, now);
        const auto meleePlan = !t->mapObstacle
            ? tactics::EvaluateMeleeNeutral(s.melee, meleeCtx, now)
            : tactics::MeleePlan{};
        s.lastMeleeMode = meleePlan.mode;

        const bool holdPassingSwing = !t->mapObstacle && meleePlan.allowSwing &&
            tactics::ShouldHoldPassingSwing(s.melee, meleeCtx, meleePlan.windupSeconds, now);

        const auto evalCtx = BuildWeaponContext(o, *t, style, threat, cfg.difficulty, now);
        bool maneuverActed = false;
        const bool batch3Owned = TryBatch3CombatManeuvers(
            o, s, *t, style, sqAsg, evalCtx, closingSpeed, cfg, host, now, maneuverActed);

        // Preserve already-committed native ranged actions without churning slots.
        if (o.rangedBusy && (forced != ForceKind::Melee || !o.moveCancelOpen)) {
            for (const auto& active : o.caps.weapons) {
                if (tactics::IsOrdinaryWeapon(active) && active.slot == o.caps.selectedSlot) {
                    bool keep = InRange(active, *t, true);
                    if (host.aimTarget) host.aimTarget(host.ctx, keep ? t->id : 0);
                    bool covered = false, peek = false;
                    bool approaching = false;
                    if (!o.defenceMoving && !batch3Owned) {
                        approaching = MeleeApproach(o, s, active, *t, style, meleePlan, cfg, host, now);
                    }
                    const bool meleeOpp = MeleeOpportunity(o, *t, style, meleePlan, holdPassingSwing);
                    const bool roleOwns = approaching || meleeOpp || batch3Owned;
                    if (!roleOwns && !o.defenceMoving) {
                        covered = CoverStep(o, s, active, *t, cfg, host, now, peek);
                    }
                    if (!roleOwns) {
                        if (covered) {
                            keep = keep && peek;
                        } else if (!o.defenceMoving && !Flank(o, s, active, *t, sqAsg, cfg, host, now)) {
                            bool pause = false;
                            const bool walked = Orbwalk(o, s, active, *t, cfg, host, now, pause);
                            if (walked) {
                                keep = keep && !pause;
                            } else if (!GroundStrafe(o, s, active, cfg, host, now, keep)) {
                                if (host.cancelRoute) host.cancelRoute(host.ctx, false);
                                if (keep) {
                                    if (cfg.difficulty == 1 && !active.movingShot) {
                                        if (host.moveStop) host.moveStop(host.ctx);
                                        s.movementIntent = false;
                                    } else {
                                        Evade(o, s, active, *t, committedShot, cfg, host, now, true);
                                    }
                                }
                            }
                        }
                    }
                    if (meleeOpp) {
                        if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
                        if (host.cadence) host.cadence(host.ctx, 0);
                        EmitLog(s, cfg, host, "melee role: release held ranged intent for natural finish");
                        return 123;
                    }
                    SafeSetFire(o, host, keep);
                    if (host.cadence) host.cadence(host.ctx, cfg.attackIntervalMs);
                    EmitLog(s, cfg, host, "native ranged state owns held input");
                    return 123;
                }
            }
            return 123;
        }

        // Select best weapon using semantic WeaponUtility + MeleeNeutral gate.
        ForceKind selectionKind = forced;
        const bool rangedResp = RangedResponse(o);
        if (rangedResp && !meleePlan.overrideRetreat) {
            selectionKind = ForceKind::Ranged;
        }
        if (selectionKind == ForceKind::None &&
            MeleeOpportunity(o, *t, style, meleePlan, holdPassingSwing)) {
            selectionKind = ForceKind::Melee;
        }
        if (selectionKind == ForceKind::None &&
            (!meleePlan.allowSwing || holdPassingSwing) &&
            HasUsableRangedInRange(o, *t)) {
            selectionKind = ForceKind::Ranged;
        }

        const native::Weapon* w = PickWeapon(o, *t, evalCtx, selectionKind);
        if (selectionKind == ForceKind::Ranged) {
            if (host.meleeGate) {
                host.meleeGate(host.ctx, true, w != nullptr && w->kind != native::WeaponKind::Melee);
            }
        } else if (holdPassingSwing || (!meleePlan.allowSwing && !o.caps.meleeBusy)) {
            if (host.meleeGate) host.meleeGate(host.ctx, true, false);
        } else if (!comboSafety.abortCombo && !s.protectedMeleeGate &&
                   s.weave.stage == WeaveState::Stage::None) {
            if (host.meleeGate) host.meleeGate(host.ctx, false, false);
        }

        if (!w) {
            if (o.caps.meleeBusy || o.caps.specialBusy) {
                EmitLog(s, cfg, host, "weapons unavailable: current native action retains ownership");
                return 123;
            }
            SafeSetFire(o, host, false);
            if (host.aimTarget) host.aimTarget(host.ctx, 0);
            if (o.defenceMoving) {
                EmitLog(s, cfg, host, "weapons unavailable: retain defensive escape route");
                return 123;
            }
            if (o.meleePressure || response == tactics::CombatResponse::ReloadSpacing) {
                const auto boostDec = tactics::EvaluateBoost(
                    s.boost, o.caps.boostFraction, o.grounded,
                    o.meleePressure ? tactics::BoostIntent::UrgentRetreat : tactics::BoostIntent::Retreat,
                    now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
                DirectMove(o, s, kMoveDirBackward, cfg.strafeDistance,
                           boostDec.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
            } else {
                MoveToTarget(o, s, *t, tactics::BoostIntent::Chase, cfg, host, now, false);
            }
            EmitLog(s, cfg, host, "weapons unavailable: keep moving while native resources recover");
            return 123;
        }

        int pendingSlot = -1;
        if (o.caps.selectedSlot != w->slot) {
            if (o.caps.meleeBusy || o.caps.specialBusy) return 123;
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, false);
            if (s.requestedSlot != w->slot) s.switchLeft = !s.switchLeft;
            pendingSlot = w->slot;
            s.requestedSlot = w->slot;
            const native::Weapon* currentBound = nullptr;
            for (const auto& candidate : o.caps.weapons) {
                const bool permitted = tactics::IsOrdinaryWeapon(candidate) &&
                    !(selectionKind == ForceKind::Ranged && candidate.kind == native::WeaponKind::Melee);
                if (permitted && candidate.slot == o.caps.selectedSlot && InRange(candidate, *t, false)) {
                    currentBound = &candidate;
                    break;
                }
            }
            if (currentBound) {
                w = currentBound;
            } else {
                if (!o.defenceMoving && s.weave.stage == WeaveState::Stage::None) {
                    if (selectionKind == ForceKind::Ranged && o.meleePressure) {
                        const auto bd = tactics::EvaluateBoost(
                            s.boost, o.caps.boostFraction, o.grounded,
                            tactics::BoostIntent::UrgentRetreat, now, cfg.difficulty,
                            cfg.boostReservePercent / 100.0f);
                        DirectMove(o, s, kMoveDirBackward, cfg.strafeDistance,
                                   bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
                    } else {
                        MoveToTarget(o, s, *t, tactics::BoostIntent::Chase, cfg, host, now, false);
                    }
                }
                if (host.aimTarget) host.aimTarget(host.ctx, 0);
                if (host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
                EmitLog(s, cfg, host, "native switch pending: approach with current weapon");
                return 123;
            }
        }

        if (s.slot != w->slot) {
            s.slot = w->slot;
            s.weaponAt = now + static_cast<std::uint64_t>(cfg.weaponHoldMs);
            if (pendingSlot < 0) s.requestedSlot = -1;
        }

        const bool inRange = InRange(*w, *t, false);
        bool reaction = inRange && w->ready;
        if (w->kind == native::WeaponKind::Melee && (!meleePlan.allowSwing || holdPassingSwing)) {
            reaction = false;
        }
        if (o.caps.meleeBusy || o.caps.specialBusy) return 123;
        if (host.aimTarget) host.aimTarget(host.ctx, inRange ? t->id : 0);

        if (o.defenceMoving) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, reaction);
            if (host.cadence) host.cadence(host.ctx, 0);
            if (pendingSlot >= 0 && host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
            EmitLog(s, cfg, host, "front/rear crossfire: keep defensive movement and fire");
            return 123;
        }

        // Melee neutral movement (Bait, WhiffPunish, Probe, Feint, Guard, Chase).
        const bool roleApproaching =
            !batch3Owned && MeleeApproach(o, s, *w, *t, style, meleePlan, cfg, host, now);
        if (selectionKind == ForceKind::Melee && pendingSlot >= 0) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, reaction);
            if (host.cadence) host.cadence(host.ctx, cfg.attackIntervalMs);
            if (host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
            EmitLog(s, cfg, host, "melee opportunity: retain legal bound output while switching");
            return 123;
        }
        if (batch3Owned || roleApproaching) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, reaction);
            if (host.cadence) host.cadence(host.ctx, cfg.attackIntervalMs);
            if (pendingSlot >= 0 && host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
            return 123;
        }

        if (FinishBoostStart(o, s, *w, inRange)) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, reaction);
            if (host.cadence) host.cadence(host.ctx, cfg.attackIntervalMs);
            if (pendingSlot >= 0 && host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
            EmitLog(s, cfg, host, "finish native boost startup before the next firing or movement decision");
            return 123;
        }

        bool peek = false;
        const bool covered = CoverStep(o, s, *w, *t, cfg, host, now, peek);
        if (covered) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, reaction && peek && inRange);
            if (host.cadence) host.cadence(host.ctx, cfg.attackIntervalMs);
            if (pendingSlot >= 0 && host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
            return 123;
        }

        if (!inRange) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, false);
            const auto moveIntent =
                (response == tactics::CombatResponse::ChaseRetreat ||
                 meleePlan.mode == tactics::MeleeMode::WhiffPunish)
                    ? tactics::BoostIntent::Chase
                    : tactics::BoostIntent::Idle;
            MoveToTarget(o, s, *t, moveIntent, cfg, host, now, false);
            if (pendingSlot >= 0 && host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
            EmitLog(s, cfg, host, "approach through navigation");
            return 123;
        }

        const bool flanking = Flank(o, s, *w, *t, sqAsg, cfg, host, now);
        bool pause = false;
        const bool walked = (!covered && !flanking) && Orbwalk(o, s, *w, *t, cfg, host, now, pause);
        if (pause) reaction = false;

        // Archetype spacing & combat response positioning inside weapon range.
        const float distance = TargetDistance(*w, *t);
        const float desiredSpacing = tactics::EffectivePreferredDistance(style, response);
        const bool tooClose = w->kind != native::WeaponKind::Melee &&
            (distance < (std::max)(w->range * 0.18f, desiredSpacing * 0.58f) ||
             (response == tactics::CombatResponse::DenyRush && distance < desiredSpacing * 0.85f));
        const bool chaseRetreater = response == tactics::CombatResponse::ChaseRetreat &&
            distance > desiredSpacing * 1.15f && w->movingShot;

        bool evasive = false;
        bool ground = false;
        if (!covered && !flanking && !walked) {
            if (!tooClose && !chaseRetreater) {
                ground = GroundStrafe(o, s, *w, cfg, host, now, reaction);
            }
            if (!ground && !tooClose && !chaseRetreater) {
                if (host.cancelRoute) host.cancelRoute(host.ctx, false);
                evasive = Evade(o, s, *w, *t, committedShot, cfg, host, now, reaction);
            }
        }

        if (!covered && !flanking && !walked && !evasive && !ground) {
            if (tooClose) {
                const auto bIntent =
                    (response == tactics::CombatResponse::DenyRush || o.meleePressure || committedShot)
                        ? tactics::BoostIntent::UrgentRetreat
                        : tactics::BoostIntent::Retreat;
                const auto bd = tactics::EvaluateBoost(
                    s.boost, o.caps.boostFraction, o.grounded, bIntent,
                    now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
                const float backStep = (std::min)(cfg.strafeDistance,
                                                  (std::max)(160.0f, desiredSpacing - distance));
                DirectMove(o, s, kMoveDirBackward, backStep,
                           bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
            } else if (chaseRetreater) {
                const auto bd = tactics::EvaluateBoost(
                    s.boost, o.caps.boostFraction, o.grounded, tactics::BoostIntent::Chase,
                    now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
                DirectMove(o, s, kMoveDirForward, (std::min)(cfg.strafeDistance, 280.0f),
                           bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
            } else if (!reaction) {
                if (!s.cooldownMoving || !o.moving) {
                    s.cooldownLeft = !s.cooldownLeft;
                    const int dir = s.cooldownLeft ? kMoveDirLeft : kMoveDirRight;
                    DirectMove(o, s, dir, cfg.strafeDistance, kMoveEventMove, false, host, now);
                }
                s.cooldownMoving = true;
            } else {
                s.cooldownMoving = false;
                s.movementIntent = false;
                if (host.moveStop) host.moveStop(host.ctx);
            }
        }

        if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, reaction);
        if (host.cadence) host.cadence(host.ctx, cfg.attackIntervalMs);
        if (pendingSlot >= 0 && host.requestWeapon) host.requestWeapon(host.ctx, pendingSlot);
        EmitLog(s, cfg, host, reaction ? "attack intent" : "native weapon unavailable: position for next attack");
        return 123;
    }

private:
    enum class ForceKind : std::uint8_t { None, Melee, Ranged };

    static double DistanceSq(Vec3 a, Vec3 b) noexcept {
        const double dx = static_cast<double>(a.x) - b.x;
        const double dy = static_cast<double>(a.y) - b.y;
        const double dz = static_cast<double>(a.z) - b.z;
        return dx * dx + dy * dy + dz * dz;
    }

    static float TargetDistance(const native::Weapon& w, const PolicyTarget& t) noexcept {
        return w.kind == native::WeaponKind::Melee ? t.meleeDistance : t.rangedDistance;
    }

    static bool TargetVisible(const native::Weapon& w, const PolicyTarget& t) noexcept {
        return w.kind == native::WeaponKind::Melee ? t.meleeVisible : t.rangedVisible;
    }

    static bool AnyVisible(const PolicyTarget& t) noexcept {
        return t.perceptionVisible || t.rangedVisible || t.meleeVisible || t.visible;
    }

    static bool ContactVisible(const PolicyTarget& t) noexcept {
        return AnyVisible(t) || t.teamVisible;
    }

    static float RoleDistance(const tactics::UnitStyle& style, const PolicyTarget& t) noexcept {
        return style.archetype == tactics::Archetype::Brawler ? t.meleeDistance : t.rangedDistance;
    }

    static bool InRange(const native::Weapon& w, const PolicyTarget& t, bool activeRanged) noexcept {
        if (!tactics::IsUsableWeapon(w, activeRanged) || t.damageProtected) return false;
        const float dist = TargetDistance(w, t);
        return dist <= w.range && TargetVisible(w, t) && t.attackable;
    }

    static bool AnyInRange(const PolicyObservation& o, const PolicyTarget& t) noexcept {
        for (const auto& w : o.caps.weapons) {
            if (InRange(w, t, o.rangedBusy && w.slot == o.caps.selectedSlot)) return true;
        }
        return false;
    }

    static bool HasAnyRangedAmmo(const PolicyObservation& o) noexcept {
        for (const auto& w : o.caps.weapons) {
            if (tactics::IsUsableWeapon(w, o.rangedBusy && w.slot == o.caps.selectedSlot) &&
                w.kind != native::WeaponKind::Melee) {
                return true;
            }
        }
        return false;
    }

    static bool HasUsableRangedInRange(const PolicyObservation& o, const PolicyTarget& t) noexcept {
        for (const auto& w : o.caps.weapons) {
            if (w.kind != native::WeaponKind::Melee &&
                InRange(w, t, o.rangedBusy && w.slot == o.caps.selectedSlot)) {
                return true;
            }
        }
        return false;
    }

    static bool RangedResponse(const PolicyObservation& o) noexcept {
        if (o.meleeSwinging) return false;
        if (o.meleePressure || o.defenceMoving) return HasAnyRangedAmmo(o);
        return false;
    }

    static bool ResponseInRange(const PolicyObservation& o, const PolicyTarget& t) noexcept {
        if (!RangedResponse(o)) return AnyInRange(o, t);
        return HasUsableRangedInRange(o, t);
    }

    static float ClosingSpeed(Vec3 selfPos, const PolicyTarget& t) noexcept {
        const Vec3 toSelf = {selfPos.x - t.ground.x, 0.0f, selfPos.z - t.ground.z};
        const double dist = Length(toSelf);
        if (!std::isfinite(dist) || dist < 1.0) return 0.0f;
        const Vec3 unitToSelf = toSelf * static_cast<float>(1.0 / dist);
        return static_cast<float>(Dot(unitToSelf, tactics::HorizontalVec(t.velocity)));
    }

    static bool HasThirdPartyThreat(const PolicyObservation& o, std::uint32_t primaryId) noexcept {
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& other = o.targets[i];
            if (!other.alive || !other.enemy || other.id == primaryId || other.damageProtected) continue;
            if (!AnyVisible(other)) continue;
            if ((other.meleeTracking || other.meleeSwinging) && other.meleeDistance < 450.0f) {
                return true;
            }
            if (tactics::DetectCommittedShot(o.pos, other.ground, other.forward,
                                             other.rangedFiring, other.attackState, 900.0f)) {
                return true;
            }
        }
        return false;
    }

    static void EmitLog(UnitPolicyState& s, const PolicyConfig& cfg,
                        const PolicyHost& host, const char* reason) noexcept {
        if (cfg.logDecisions && host.logDecision && s.lastReason != reason) {
            host.logDecision(host.ctx, s.id, reason);
        }
        s.lastReason = reason;
    }

    static void SafeSetFire(const PolicyObservation& o, const PolicyHost& host, bool on) noexcept {
        if (!on) {
            if (o.caps.specialBusy || o.rangedBusy) {
                if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
                return;
            }
            if (o.caps.meleeBusy) return;
        }
        if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, on);
    }

    static bool DirectMove(const PolicyObservation& o, UnitPolicyState& s,
                           int dir, float distance, int mode, bool recovery,
                           const PolicyHost& host, std::uint64_t now) noexcept {
        if (o.defenceMoving && !recovery) return false;
        s.movementIntent = true;
        s.movementIntentAt = now;
        const int requested = dir;
        if (!host.directIntent || !host.directIntent(host.ctx, requested, mode, 2)) return false;
        if (host.directIntent(host.ctx, requested, mode, 0)) return true;
        if (host.safeStep) {
            int safeDir = -1;
            float safeDist = 0.0f;
            if (!host.safeStep(host.ctx, dir, distance,
                               kMoveDirForward, kMoveDirBackward, kMoveDirLeft, kMoveDirRight,
                               safeDir, safeDist) || safeDir < 0 || safeDist <= 0.0f) {
                host.directIntent(host.ctx, requested, mode, -1);
                return false;
            }
            dir = safeDir;
            distance = safeDist;
        }
        if (host.cancelRoute) host.cancelRoute(host.ctx, true);
        if (host.setMoveDir) host.setMoveDir(host.ctx, dir, distance, dir);
        if (host.setMoveType) host.setMoveType(host.ctx, mode);
        return host.directIntent(host.ctx, requested, mode, 1);
    }

    static void ApplyRouteMotion(const PolicyObservation& o, UnitPolicyState& s,
                                 tactics::BoostIntent intent, const PolicyConfig& cfg,
                                 const PolicyHost& host, std::uint64_t now) noexcept {
        const auto bd = tactics::EvaluateBoost(
            s.boost, o.caps.boostFraction, o.grounded, intent,
            now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
        if (host.routeMotion) {
            host.routeMotion(host.ctx, bd.useDash ? kMoveEventDash : kMoveEventMove);
        }
    }

    static bool MoveToTarget(const PolicyObservation& o, UnitPolicyState& s,
                             const PolicyTarget& target, tactics::BoostIntent intent,
                             const PolicyConfig& cfg, const PolicyHost& host,
                             std::uint64_t now, bool force) noexcept {
        ApplyRouteMotion(o, s, intent, cfg, host, now);
        if (o.routePlanning && !force) return true;
        if (now < s.repathAt && !force) return false;
        s.repathAt = now + static_cast<std::uint64_t>(cfg.repathMs);
        const Vec3* frozen = target.remembered ? &target.ground : nullptr;
        const int status = host.route ? host.route(host.ctx, target.id, force, frozen, false) : 0;
        if (status == 0) {
            if (target.remembered) s.memory.erase(target.id);
            s.movementIntent = true;
            s.movementIntentAt = now;
            EmitLog(s, cfg, host, "route unavailable: retry throttled");
            return false;
        }
        s.movementIntent = true;
        s.movementIntentAt = now;
        return true;
    }

    UnitPolicyState& StateFor(const PolicyObservation& o, const PolicyConfig& cfg,
                              const PolicyHost& host, std::uint64_t now) {
        auto& s = states_[o.id];
        if (s.id != o.id || s.generation != o.generation ||
            (s.seen != 0 && now >= s.seen && now - s.seen > 6000)) {
            s = UnitPolicyState{};
            s.id = o.id;
            s.generation = o.generation;
            s.anchor = o.pos;
            s.motionPos = o.pos;
            s.progressAt = now;
            s.motionAt = now;
        }
        s.seen = now;
        if (!s.hasUnitStamp || s.unitId != o.caps.unitId ||
            s.alternate != o.caps.alternate || s.formRevision != o.formRevision) {
            if (s.hasUnitStamp) {
                if (host.cancelRoute) host.cancelRoute(host.ctx, true);
                s.formHoldUntil = now + 1000;
            }
            s.hasUnitStamp = true;
            s.unitId = o.caps.unitId;
            s.alternate = o.caps.alternate;
            s.formRevision = o.formRevision;
            s.slot = -1;
            s.requestedSlot = -1;
            s.weaponAt = 0;
            s.hasStationaryBoostAnchor = false;
            s.weave = {};
            s.cover = {};
            s.orbUntil = 0;
            s.meleeAdvanceTarget = 0;
            s.meleeAdvanceAt = 0;
            s.meleeAdvanceBlocked = false;
            s.recoverUntil = 0;
            s.recovering = false;
            s.routeRecoveryUntil = 0;
            s.exploring = false;
            s.flanking = false;
            s.movementIntent = false;
            s.repathAt = 0;
        }

        if (now >= sweepAt_) {
            sweepAt_ = now + 2000;
            for (auto it = states_.begin(); it != states_.end();) {
                if (now >= it->second.seen && now - it->second.seen > 6000) {
                    it = states_.erase(it);
                } else {
                    auto& mem = it->second.memory;
                    for (auto mit = mem.begin(); mit != mem.end();) {
                        if (now >= mit->second.seen &&
                            now - mit->second.seen > static_cast<std::uint64_t>(cfg.targetMemoryMs) + 1000) {
                            mit = mem.erase(mit);
                        } else {
                            ++mit;
                        }
                    }
                    ++it;
                }
            }
        }
        return s;
    }

    tactics::WeaponEvalContext BuildWeaponContext(const PolicyObservation& o,
                                                  const PolicyTarget& t,
                                                  const tactics::UnitStyle& style,
                                                  bool threat,
                                                  int difficulty,
                                                  std::uint64_t now) const noexcept {
        tactics::WeaponEvalContext ctx{};
        ctx.distance = RoleDistance(style, t);
        ctx.closingSpeed = ClosingSpeed(o.pos, t);
        ctx.targetSpeed = static_cast<float>(Length(tactics::HorizontalVec(t.velocity)));
        ctx.targetHp = t.hp;
        ctx.targetAirborne = !t.grounded || std::fabs(t.verticalVelocity) > 45.0f;
        ctx.targetLandingOpening = t.landingStagger || pilotReads_.HasLandingOpening(t.id, now);
        ctx.targetHurt = t.hurt;
        ctx.targetAlliedCombo = t.alliedComboActive;
        ctx.threatActive = threat;
        ctx.defenceMoving = o.defenceMoving;
        ctx.rescueMode = false;
        ctx.difficulty = difficulty;
        ctx.archetype = style.archetype;
        return ctx;
    }

    tactics::MeleeContext BuildMeleeContext(const PolicyObservation& o,
                                            const PolicyTarget& t,
                                            const tactics::UnitStyle& style,
                                            int difficulty,
                                            std::uint64_t now) const noexcept {
        tactics::MeleeContext ctx{};
        ctx.selfPos = o.pos;
        ctx.selfHp = o.hp;
        ctx.selfMaxHp = o.maxHp > 0 ? o.maxHp : (std::max)(o.hp, 1);
        ctx.selfMeleeBusy = o.caps.meleeBusy;
        ctx.selfMeleeSwinging = o.meleeSwinging;
        ctx.selfMeleeTracking = o.meleeTracking;
        ctx.selfHurt = o.hurt;
        ctx.difficulty = difficulty;
        ctx.archetype = style.archetype;
        ctx.targetId = t.id;
        ctx.targetPos = t.point;
        ctx.targetGround = t.ground;
        ctx.targetVel = t.velocity;
        ctx.targetForward = t.forward;
        ctx.meleeDistance = t.meleeDistance;
        ctx.enemyMeleeRange = t.meleeRange > 0.0f ? t.meleeRange : 300.0f;
        ctx.targetMeleeTracking = t.meleeTracking;
        ctx.targetMeleeSwinging = t.meleeSwinging;
        ctx.targetHurt = t.hurt;
        ctx.targetLandingOpening = t.landingStagger || pilotReads_.HasLandingOpening(t.id, now);

        for (const auto& w : o.caps.weapons) {
            if (tactics::IsOrdinaryWeapon(w) && w.kind == native::WeaponKind::Melee) {
                ctx.ownMeleeRange = (std::max)(ctx.ownMeleeRange, w.range);
                ctx.ownStrikeRange = (std::max)(ctx.ownStrikeRange, w.strikeRange);
            }
        }
        int nearby = 0;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& e = o.targets[i];
            if (e.alive && e.enemy && !e.damageProtected && e.meleeDistance <= 420.0f) {
                ++nearby;
            }
        }
        ctx.nearbyEnemyCount = nearby;
        return ctx;
    }

    static bool IsCandidate(const PolicyObservation& o, const PolicyTarget& t) noexcept {
        return t.id != o.id && t.alive && !t.damageProtected && t.enemy &&
               (t.attackable || t.teamVisible);
    }

    const PolicyTarget* PickTarget(const PolicyObservation& o,
                                   UnitPolicyState& s,
                                   const tactics::UnitStyle& style,
                                   const squad::SquadAssignment& sqAsg,
                                   const PolicyConfig& cfg,
                                   std::uint64_t now,
                                   PolicyTarget& rememberedOut) {
        const PolicyTarget* current = nullptr;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& t = o.targets[i];
            if (t.id == s.target && IsCandidate(o, t)) current = &t;
            if (IsCandidate(o, t) && ContactVisible(t) && !t.cloaked) {
                s.memory[t.id] = TargetMemoryEntry{t, now};
            } else if (!t.alive || t.damageProtected || t.cloaked) {
                s.memory.erase(t.id);
            }
        }

        const bool currentRange = current && !current->cloaked && ResponseInRange(o, *current);
        const PolicyTarget* best = nullptr;
        const PolicyTarget* nearestTarget = nullptr;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& t = o.targets[i];
            if (!IsCandidate(o, t) || !ContactVisible(t) || t.cloaked) continue;
            const float d = RoleDistance(style, t);
            const float nd = nearestTarget ? RoleDistance(style, *nearestTarget) : 0.0f;
            if (!nearestTarget || d < nd || (d == nd && t.id < nearestTarget->id)) nearestTarget = &t;
        }

        auto EffectivePriorityHp = [&](const PolicyTarget& cand) -> int {
            const bool opening = cand.landingStagger || pilotReads_.HasLandingOpening(cand.id, now);
            int eff = opening ? (cand.hp * 85) / 100 : cand.hp;
            if (sqAsg.assignedTargetId != 0 && cand.id == sqAsg.assignedTargetId &&
                (sqAsg.role == squad::SquadRole::Rescue ||
                 sqAsg.role == squad::SquadRole::PincerLead ||
                 sqAsg.role == squad::SquadRole::PincerWing)) {
                eff = (eff * 70) / 100;
            }
            const auto aceMod = ace::EvaluateAceModifiers(
                o.pilotId, static_cast<int>(o.caps.unitAttribute), static_cast<int>(cand.unitAttribute));
            const float scale = mission::TargetPriorityScale(cand.missionObjective) * aceMod.targetWeightScale;
            if (scale > 0.01f && std::abs(scale - 1.0f) > 1e-4f) {
                eff = static_cast<int>(static_cast<float>((std::max)(1, eff)) / scale);
            }
            return eff;
        };

        const bool brawler = style.archetype == tactics::Archetype::Brawler;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& t = o.targets[i];
            if (!IsCandidate(o, t) || !ContactVisible(t) || t.cloaked) continue;
            const float dist = RoleDistance(style, t);
            const PolicyTarget* ref = brawler ? nearestTarget : (currentRange ? current : nullptr);
            const float refDist = ref ? RoleDistance(style, *ref) : 0.0f;
            const bool tooFar = ref &&
                dist > refDist + static_cast<float>(cfg.farTargetSlack) &&
                dist * 100.0f > refDist * static_cast<float>(cfg.farTargetRatioPercent);
            if (ResponseInRange(o, t) && !tooFar) {
                const int effHpT = EffectivePriorityHp(t);
                const int effHpBest = best ? EffectivePriorityHp(*best) : 0;
                if (!best || effHpT < effHpBest ||
                    (effHpT == effHpBest &&
                     (dist < RoleDistance(style, *best) ||
                      (dist == RoleDistance(style, *best) && t.id < best->id)))) {
                    best = &t;
                }
            }
        }

        if (brawler) {
            best = best ? best : (nearestTarget ? nearestTarget : (currentRange ? current : nullptr));
        } else {
            best = best ? best : (currentRange ? current : nearestTarget);
        }

        if (!best && s.target != 0) {
            auto it = s.memory.find(s.target);
            if (it != s.memory.end() && now >= it->second.seen &&
                now - it->second.seen < static_cast<std::uint64_t>(cfg.targetMemoryMs) &&
                IsCandidate(o, it->second.target)) {
                rememberedOut = it->second.target;
                rememberedOut.visible = false;
                rememberedOut.perceptionVisible = false;
                rememberedOut.rangedVisible = false;
                rememberedOut.meleeVisible = false;
                rememberedOut.teamVisible = false;
                rememberedOut.remembered = true;
                return &rememberedOut;
            }
        }
        return best;
    }

    static const native::Weapon* PickWeapon(const PolicyObservation& o,
                                            const PolicyTarget& t,
                                            const tactics::WeaponEvalContext& baseCtx,
                                            ForceKind forceKind) noexcept {
        const native::Weapon* best = nullptr;
        const native::Weapon* current = nullptr;
        float bestScore = -1.0f;
        int bestTier = -1;
        float currentScore = -1.0f;

        for (const auto& w : o.caps.weapons) {
            const bool isMelee = w.kind == native::WeaponKind::Melee;
            const bool allowed = tactics::IsOrdinaryWeapon(w) &&
                (forceKind == ForceKind::None ||
                 (forceKind == ForceKind::Melee && isMelee) ||
                 (forceKind == ForceKind::Ranged && !isMelee));
            if (!allowed) continue;

            tactics::WeaponEvalContext localCtx = baseCtx;
            localCtx.distance = TargetDistance(w, t);
            const bool activeRanged = o.rangedBusy && w.slot == o.caps.selectedSlot;
            const auto eval = tactics::EvaluateWeaponUtility(w, localCtx, activeRanged);
            if (w.slot == o.caps.selectedSlot && tactics::IsUsableWeapon(w, activeRanged)) {
                current = &w;
                currentScore = eval.score;
            }
            if (eval.score < 0.0f) continue;

            const bool inRange = InRange(w, t, activeRanged);
            int rank = inRange ? (w.ready ? 2 : 1) : 0;
            // Demote knockdown shots that would ruin a teammate's active melee combo.
            if (eval.suppressedByAlliedCombo && rank > 0) rank = 0;
            // Boost anti-rush knockdown shots to top tier when rushed.
            if (eval.antiRushPriority && inRange && w.ready) rank = 3;
            if (o.defenceMoving) {
                rank = rank * 2 + (inRange && w.ready && !isMelee && w.movingShot ? 1 : 0);
            }

            if (rank > bestTier || (rank == bestTier &&
                (eval.score > bestScore ||
                 (eval.score == bestScore && best && w.slot < best->slot)))) {
                best = &w;
                bestScore = eval.score;
                bestTier = rank;
            }
        }

        if (!best || bestScore < 0.0f) return nullptr;
        if (current && InRange(*current, t, false) && current->ready &&
            forceKind == ForceKind::None &&
            !t.alliedComboActive &&
            (current->damage >= static_cast<float>(t.hp) || currentScore >= bestScore)) {
            return current;
        }
        const int readyTier = o.defenceMoving ? 4 : 2;
        if (bestTier < readyTier && current && InRange(*current, t, false)) {
            return current;
        }
        return best;
    }

    bool TryChangeForm(const PolicyObservation& o,
                       UnitPolicyState& s,
                       const PolicyTarget* t,
                       const tactics::UnitStyle& style,
                       const PolicyConfig& cfg,
                       const PolicyHost& host,
                       std::uint64_t now) {
        if (!cfg.autoTransform || !t || t->remembered || !o.hasOtherForm || !o.otherFormAllowed ||
            o.hurt || o.caps.meleeBusy || o.rangedBusy || o.caps.specialBusy ||
            o.forcedMoving || o.transportMotorReserved ||
            now < s.formHoldUntil || now < s.formAttemptAt) {
            return false;
        }

        const auto evalCtx = BuildWeaponContext(o, *t, style, now < s.threatUntil, cfg.difficulty, now);
        const bool tacticalReady = now >= s.tacticalFormCooldownUntil;
        const auto dec = tactics::DecideFormSwitch(
            o.caps, o.otherForm, t->meleeDistance, t->rangedDistance,
            t->meleeVisible, t->rangedVisible, t->attackable, t->damageProtected,
            evalCtx, tacticalReady);
        if (!dec.shouldTransform) return false;

        s.formAttemptAt = now + 500;
        const bool queued = host.requestTransform && host.requestTransform(host.ctx);
        if (queued) {
            s.tacticalFormCooldownUntil = now + (cfg.difficulty >= 2 ? 2100ULL : 5000ULL);
            s.weave = {};
            s.cover = {};
            s.meleeAdvanceTarget = 0;
            s.recoverUntil = 0;
            s.recovering = false;
            s.movementIntent = false;
            s.repathAt = 0;
            EmitLog(s, cfg, host, dec.reason);
        }
        return queued;
    }

    static bool HasSupport(const PolicyObservation& o, const PolicyTarget& t, std::uint64_t now) noexcept {
        for (std::size_t i = 0; i < o.allyCount; ++i) {
            const auto& a = o.allies[i];
            if (a.rangedTarget == t.id && a.rangedAt != 0 && now >= a.rangedAt &&
                now - a.rangedAt <= 1100 && DistanceSq(a.pos, t.ground) <= 2500.0 * 2500.0) {
                return true;
            }
        }
        return false;
    }

    static ForceKind Weave(const PolicyObservation& o, UnitPolicyState& s, const PolicyTarget& t,
                           const PolicyConfig& cfg, const PolicyHost& host,
                           std::uint64_t now, bool& waiting) noexcept {
        waiting = false;
        if (cfg.difficulty < 2) {
            s.weave = {};
            const bool rr = RangedResponse(o);
            if (host.meleeGate) host.meleeGate(host.ctx, rr, false);
            return rr ? ForceKind::Ranged : ForceKind::None;
        }
        auto& q = s.weave;
        if (q.stage != WeaveState::Stage::None &&
            (q.target != t.id || now - q.started > 6500 || !AnyVisible(t))) {
            q = {};
        }
        if (q.stage == WeaveState::Stage::None && o.meleeSwinging && o.comboKnown &&
            o.comboMax >= 2 && o.comboIndex == o.comboMax - 2 &&
            o.contactTarget == t.id && o.contactAt != 0 && now >= o.contactAt &&
            now - o.contactAt <= 650 && o.contactCombo == o.comboIndex &&
            o.contactAction == o.actionHandle && t.hurt && HasSupport(o, t, now) &&
            HasUsableRangedInRange(o, t)) {
            q.stage = WeaveState::Stage::Release;
            q.target = t.id;
            q.started = now;
            q.shotsBaseline = o.shots;
            q.goal = (host.chance && host.chance(host.ctx, 50)) ? 1 : 2;
        }
        const bool rr = RangedResponse(o);
        if (host.meleeGate) {
            host.meleeGate(host.ctx, rr || q.stage == WeaveState::Stage::Release, false);
        }
        if (q.stage == WeaveState::Stage::None) {
            return rr ? ForceKind::Ranged : ForceKind::None;
        }
        if (q.stage == WeaveState::Stage::Release) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, false);
            if (o.caps.meleeBusy) {
                waiting = true;
                return ForceKind::None;
            }
            q.shotsBaseline = o.shots;
            s.weaponAt = 0;
            if (HasUsableRangedInRange(o, t)) {
                q.stage = WeaveState::Stage::Shoot;
                DirectMove(o, s, kMoveDirBackward, 120.0f, kMoveEventMove, false, host, now);
            } else {
                q.stage = WeaveState::Stage::Return;
            }
            if (host.meleeGate) host.meleeGate(host.ctx, rr, false);
        }
        if (q.stage == WeaveState::Stage::Shoot) {
            const std::uint64_t fired = o.shots >= q.shotsBaseline ? (o.shots - q.shotsBaseline) : 0;
            if (fired < q.goal && HasUsableRangedInRange(o, t)) return ForceKind::Ranged;
            q.stage = WeaveState::Stage::Return;
            s.weaponAt = 0;
        }
        if (q.stage == WeaveState::Stage::Return) {
            if (rr) return ForceKind::Ranged;
            if (o.meleeTracking || o.meleeSwinging) q.stage = WeaveState::Stage::Finish;
            return ForceKind::Melee;
        }
        if (q.stage == WeaveState::Stage::Finish) {
            if (o.caps.meleeBusy) return ForceKind::Melee;
            q = {};
        }
        return ForceKind::None;
    }

    static bool Flank(const PolicyObservation& o, UnitPolicyState& s,
                      const native::Weapon& w, const PolicyTarget& t,
                      const squad::SquadAssignment& sqAsg,
                      const PolicyConfig& cfg, const PolicyHost& host,
                      std::uint64_t now) noexcept {
        if (cfg.difficulty < 2) return false;
        auto release = [&]() {
            if (s.flanking && o.routeActive && host.cancelRoute) host.cancelRoute(host.ctx, false);
            s.flanking = false;
        };
        const bool mayMove = !o.rangedBusy || w.movingShot || o.moveCancelOpen;
        const bool squadOrbit = std::abs(sqAsg.orbitAngleOffset) > 0.05f &&
                                sqAsg.assignedTargetId == t.id;
        if (w.kind == native::WeaponKind::Melee || !TargetVisible(w, t) || !mayMove ||
            (!t.alliedComboActive && !squadOrbit)) {
            release();
            return false;
        }
        const double fLenSq = static_cast<double>(t.forward.x) * t.forward.x +
                              static_cast<double>(t.forward.z) * t.forward.z;
        if (fLenSq < 0.25 || fLenSq > 4.0) {
            release();
            return false;
        }
        const float back = (std::min)(350.0f, w.range * 0.25f);
        Vec3 dir{-t.forward.x, 0.0f, -t.forward.z};
        if (squadOrbit) {
            const float c = std::cos(sqAsg.orbitAngleOffset);
            const float sn = std::sin(sqAsg.orbitAngleOffset);
            dir = {dir.x * c - dir.z * sn, 0.0f, dir.x * sn + dir.z * c};
        }
        const Vec3 p = {
            t.ground.x + dir.x * back + sqAsg.repulsionOffset.x * 140.0f,
            t.ground.y,
            t.ground.z + dir.z * back + sqAsg.repulsionOffset.z * 140.0f,
        };
        if (DistanceSq(o.pos, p) < 100.0 * 100.0) {
            release();
            return false;
        }
        const bool lost = s.flanking && !o.routeActive;
        if (lost || (!s.flanking && now >= s.flankAt)) {
            s.flankAt = now + static_cast<std::uint64_t>(cfg.flankMs);
            s.flanking = host.route && host.route(host.ctx, t.id, false, &p, true) == 1;
            if (s.flanking) {
                EmitLog(s, cfg, host, "rear flank with ranged intent");
                return true;
            }
        }
        if (s.flanking && o.routeActive) {
            EmitLog(s, cfg, host, "rear flank with ranged intent");
            return true;
        }
        s.flanking = false;
        return false;
    }

    static bool CoverStep(const PolicyObservation& o, UnitPolicyState& s,
                          const native::Weapon& w, const PolicyTarget& t,
                          const PolicyConfig& cfg, const PolicyHost& host,
                          std::uint64_t now, bool& peekOut) noexcept {
        peekOut = false;
        if (cfg.difficulty < 2 || w.kind == native::WeaponKind::Melee || !host.cover) {
            s.cover = {};
            s.coverSearching = 0;
            return false;
        }
        if (s.coverSearching != 0 && s.coverSearching != t.id) {
            s.coverSearching = 0;
            s.coverAt = 0;
        }
        auto& q = s.cover;
        if (q.stage != CoverState::Stage::None &&
            (q.target != t.id || now - q.started > static_cast<std::uint64_t>(cfg.coverTimeoutMs) ||
             o.meleePressure || (q.stage == CoverState::Stage::Peek && !TargetVisible(w, t)))) {
            q = {};
            s.coverSearching = 0;
            if (host.cancelRoute) host.cancelRoute(host.ctx, false);
        }
        if (q.stage == CoverState::Stage::None && !TargetVisible(w, t)) {
            s.coverSearching = 0;
            return false;
        }
        const bool mayMove = !o.rangedBusy || w.movingShot || o.moveCancelOpen;
        if (q.stage == CoverState::Stage::None && !mayMove) return false;

        if (q.stage == CoverState::Stage::None && now >= s.coverAt) {
            s.coverAt = now + static_cast<std::uint64_t>(cfg.coverSearchMs);
            if (s.coverSearching == t.id || (host.chance && host.chance(host.ctx, cfg.coverChance))) {
                const auto p = host.cover(host.ctx, t.id, t.point, s.peekLeft ? -1 : 1);
                if (p.pending) {
                    s.coverSearching = t.id;
                    s.coverAt = now;
                    return false;
                }
                s.coverSearching = 0;
                if (p.valid) {
                    q.stage = CoverState::Stage::Peek;
                    q.target = t.id;
                    q.hide = p.hide;
                    q.peek = p.peek;
                    q.started = now;
                    q.shotsBaseline = o.shots;
                    q.retryAt = now + 300;
                    q.hasRouteAt = false;
                    s.peekLeft = !s.peekLeft;
                    if (!host.route || host.route(host.ctx, t.id, false, &q.peek, true) != 1) {
                        q = {};
                    }
                }
            }
        }
        if (q.stage == CoverState::Stage::None) return false;

        if (q.stage == CoverState::Stage::Peek && mayMove &&
            (now >= q.retryAt || (!o.moving && !o.routeActive)) &&
            DistanceSq(o.pos, q.peek) > 25.0 * 25.0) {
            q.retryAt = now + 300;
            if (!host.route || host.route(host.ctx, t.id, false, &q.peek, true) != 1) {
                q = {};
                return false;
            }
        }
        if (o.shots > q.shotsBaseline && q.stage == CoverState::Stage::Peek) {
            q.stage = CoverState::Stage::Tuck;
            if (host.cancelRoute) host.cancelRoute(host.ctx, false);
            q.routeAt = now;
            q.hasRouteAt = true;
        }
        if (q.stage == CoverState::Stage::Tuck) {
            if (mayMove) {
                if (!q.hasRouteAt && !o.routeActive && !o.moving &&
                    DistanceSq(o.pos, q.hide) >= 25.0 * 25.0) {
                    q.routeAt = now;
                    q.hasRouteAt = true;
                }
                if (q.hasRouteAt && now >= q.routeAt) {
                    if (host.route && host.route(host.ctx, t.id, false, &q.hide, true) == 1) {
                        q.hasRouteAt = false;
                    } else {
                        q = {};
                        return false;
                    }
                }
                if (DistanceSq(o.pos, q.hide) < 25.0 * 25.0) {
                    q = {};
                    s.coverAt = 0;
                    return false;
                }
            }
            EmitLog(s, cfg, host, "cover: retract after primary fire");
            peekOut = !mayMove;
            return true;
        }
        EmitLog(s, cfg, host, "cover: smallest fireable edge");
        peekOut = TargetVisible(w, t) && TargetDistance(w, t) <= w.range;
        return true;
    }

    static bool Orbwalk(const PolicyObservation& o, UnitPolicyState& s,
                        const native::Weapon& w, const PolicyTarget& t,
                        const PolicyConfig& cfg, const PolicyHost& host,
                        std::uint64_t now, bool& pauseOut) noexcept {
        pauseOut = false;
        if (cfg.difficulty < 2 || w.kind == native::WeaponKind::Melee ||
            !TargetVisible(w, t) || TargetDistance(w, t) > w.range ||
            (!t.meleeApproaching && !t.meleeTracking && !t.meleeSwinging &&
             !t.hurt && !HasSupport(o, t, now))) {
            return false;
        }
        if (!s.hasOrbShots) {
            s.orbShots = o.shots;
            s.hasOrbShots = true;
        }
        if (o.shots > s.orbShots) {
            s.orbShots = o.shots;
            s.orbPending = true;
        }
        if (s.orbPending && (!o.rangedBusy || o.moveCancelOpen) && now >= s.orbUntil) {
            s.orbPending = false;
            s.orbUntil = now + static_cast<std::uint64_t>(cfg.orbwalkMs);
            s.orbLeft = !s.orbLeft;
            const int dir = s.orbLeft ? kMoveDirLeft : kMoveDirRight;
            const auto bd = tactics::EvaluateBoost(
                s.boost, o.caps.boostFraction, o.grounded, tactics::BoostIntent::Side,
                now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
            DirectMove(o, s, dir, cfg.orbwalkStep,
                       bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
        }
        if (now < s.orbUntil) {
            if ((!w.movingShot && !o.rangedBusy && w.ready) ||
                (!o.moving && o.goalKnown &&
                 DistanceSq(o.pos, o.goal) <= static_cast<double>(cfg.arrivalDistance) * cfg.arrivalDistance)) {
                s.orbUntil = 0;
                return false;
            }
            EmitLog(s, cfg, host, "orbwalk: legal step after primary fire");
            pauseOut = !w.movingShot;
            return true;
        }
        return false;
    }

    static bool MeleeOpportunity(const PolicyObservation& o,
                                 const PolicyTarget& t,
                                 const tactics::UnitStyle& style,
                                 const tactics::MeleePlan& plan,
                                 bool holdPassingSwing) noexcept {
        if (holdPassingSwing || !plan.allowSwing) return false;
        if (o.meleePressure && !plan.overrideRetreat) return false;
        const bool wantsMelee = style.archetype == tactics::Archetype::Brawler ||
                                plan.mode == tactics::MeleeMode::WhiffPunish ||
                                (style.meleeEnter > 0.0f && t.meleeDistance <= style.meleeEnter);
        if (!wantsMelee) return false;
        for (const auto& w : o.caps.weapons) {
            if (w.kind == native::WeaponKind::Melee && InRange(w, t, false)) return true;
        }
        return false;
    }

    static bool MeleeApproach(const PolicyObservation& o, UnitPolicyState& s,
                              const native::Weapon& w, const PolicyTarget& t,
                              const tactics::UnitStyle& style,
                              const tactics::MeleePlan& plan,
                              const PolicyConfig& cfg, const PolicyHost& host,
                              std::uint64_t now) noexcept {
        const bool meleeFocused = style.archetype == tactics::Archetype::Brawler ||
                                  plan.mode == tactics::MeleeMode::WhiffPunish ||
                                  plan.mode == tactics::MeleeMode::Bait;
        if (!meleeFocused || (o.meleePressure && !plan.overrideRetreat && plan.mode != tactics::MeleeMode::Bait) ||
            t.remembered || o.defenceMoving || o.caps.meleeBusy || o.caps.specialBusy || !AnyVisible(t)) {
            s.meleeAdvanceTarget = 0;
            return false;
        }

        // Bait / Guard / Probe / Feint spacing micro.
        if (plan.mode == tactics::MeleeMode::Bait || plan.mode == tactics::MeleeMode::Guard ||
            plan.mode == tactics::MeleeMode::Probe || plan.mode == tactics::MeleeMode::Feint) {
            if (o.rangedBusy && !w.movingShot && !o.moveCancelOpen) return true;
            if (plan.wantBackstep) {
                const auto bd = tactics::EvaluateBoost(
                    s.boost, o.caps.boostFraction, o.grounded,
                    plan.wantDash ? tactics::BoostIntent::UrgentRetreat : tactics::BoostIntent::Retreat,
                    now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
                DirectMove(o, s, kMoveDirBackward, (std::min)(cfg.strafeDistance, 260.0f),
                           bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
            } else if (plan.wantLateralStrafe) {
                if (now >= s.turnAt || !o.moving) {
                    s.left = !s.left;
                    const std::uint64_t cadenceMs =
                        plan.mode == tactics::MeleeMode::Bait
                            ? static_cast<std::uint64_t>(cfg.strafeSwitchMs * 0.65)
                            : static_cast<std::uint64_t>(cfg.strafeSwitchMs);
                    s.turnAt = now + cadenceMs;
                    const auto bd = tactics::EvaluateBoost(
                        s.boost, o.caps.boostFraction, o.grounded,
                        plan.wantDash ? tactics::BoostIntent::Side : tactics::BoostIntent::Idle,
                        now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
                    DirectMove(o, s, s.left ? kMoveDirLeft : kMoveDirRight,
                               (std::min)(cfg.strafeDistance, 280.0f),
                               bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
                }
            }
            EmitLog(s, cfg, host,
                    plan.mode == tactics::MeleeMode::Bait ? "melee neutral: bait enemy swing" :
                    plan.mode == tactics::MeleeMode::Guard ? "melee neutral: guarded spacing" :
                    plan.mode == tactics::MeleeMode::Probe ? "melee neutral: probe sword range" :
                                                             "melee neutral: feint stutter");
            return true;
        }

        if (plan.mode == tactics::MeleeMode::HeightChase) {
            return false;
        }

        const float reach = style.maxMeleeReach;
        const float distance = t.meleeDistance;
        const float stopAt = plan.mode == tactics::MeleeMode::WhiffPunish
            ? 110.0f
            : (std::max)(100.0f, reach * 0.90f);
        if (reach <= 0.0f || distance <= stopAt) {
            if (s.meleeAdvanceTarget == t.id && o.routeActive && host.cancelRoute) {
                host.cancelRoute(host.ctx, false);
            }
            s.meleeAdvanceTarget = 0;
            return false;
        }
        if (s.meleeAdvanceTarget != t.id) {
            if (o.routeActive && host.cancelRoute) host.cancelRoute(host.ctx, false);
            s.meleeAdvanceTarget = t.id;
            s.meleeAdvanceAt = 0;
            s.meleeAdvanceBlocked = false;
        }
        if (o.rangedBusy && !w.movingShot && !o.moveCancelOpen) {
            EmitLog(s, cfg, host, "melee role: wait for legal ranged movement window");
            return true;
        }
        if (o.routeActive) {
            s.movementIntent = true;
            s.movementIntentAt = now;
            EmitLog(s, cfg, host, "melee role: continue bounded advance");
            return true;
        }
        if (now < s.meleeAdvanceAt) return !s.meleeAdvanceBlocked;
        s.meleeAdvanceAt = now + static_cast<std::uint64_t>(cfg.repathMs);
        const bool allowRanged = w.kind != native::WeaponKind::Melee && w.movingShot;
        const float step = (std::min)(400.0f, (std::max)(100.0f, distance - reach * 0.75f));
        const auto intent = (plan.mode == tactics::MeleeMode::WhiffPunish)
            ? tactics::BoostIntent::Punish
            : tactics::BoostIntent::Chase;
        ApplyRouteMotion(o, s, intent, cfg, host, now);
        const bool advanced = host.advancePoint &&
            host.advancePoint(host.ctx, t.point, step, allowRanged);
        s.movementIntent = true;
        s.movementIntentAt = now;
        if (advanced) {
            s.meleeAdvanceBlocked = false;
            EmitLog(s, cfg, host,
                    plan.mode == tactics::MeleeMode::WhiffPunish
                        ? "melee neutral: whiff punish rush"
                        : "melee role: close while keeping legal output");
            return true;
        }
        s.meleeAdvanceBlocked = true;
        EmitLog(s, cfg, host, "melee role: direct advance blocked; plan a map route");
        return false;
    }

    static bool Recover(const PolicyObservation& o, UnitPolicyState& s,
                        const PolicyTarget* t, const tactics::UnitStyle&,
                        const PolicyConfig& cfg, const PolicyHost& host,
                        std::uint64_t now) noexcept {
        const float mx = o.pos.x - s.motionPos.x;
        const float mz = o.pos.z - s.motionPos.z;
        s.motionPos = o.pos;

        const float vx = o.pos.x - s.verticalAnchor.x;
        const float vz = o.pos.z - s.verticalAnchor.z;
        bool verticalProgress = false;
        if (!s.hasVerticalTrack ||
            vx * vx + vz * vz >= cfg.progressDistance * cfg.progressDistance) {
            s.verticalAnchor = o.pos;
            s.verticalLowY = o.pos.y;
            s.verticalHighY = o.pos.y;
            s.hasVerticalTrack = true;
        } else if (!o.hurt && !o.caps.meleeBusy && !o.caps.specialBusy) {
            if (o.pos.y < s.verticalLowY - 2.0f) {
                s.verticalLowY = o.pos.y;
                verticalProgress = true;
            } else if (o.pos.y > s.verticalHighY + 2.0f) {
                s.verticalHighY = o.pos.y;
                verticalProgress = true;
            }
        }
        if (mx * mx + mz * mz > 0.01f || verticalProgress) {
            s.motionAt = now;
            s.routeRecoveryUntil = 0;
        }
        if (verticalProgress) {
            s.anchor = o.pos;
            s.progressAt = now;
            s.attempt = 0;
        }
        if (o.hurt || o.caps.meleeBusy || o.caps.specialBusy) {
            s.recoverUntil = 0;
            s.recovering = false;
            s.routeRecoveryUntil = 0;
            s.anchor = o.pos;
            s.progressAt = now;
            s.motionPos = o.pos;
            s.motionAt = now;
            if (host.recoveryMode) host.recoveryMode(host.ctx, false);
            return false;
        }
        if (o.movementState == 72 || o.movementPending == 72) {
            s.recoverUntil = 0;
            s.recovering = false;
            s.routeRecoveryUntil = 0;
            s.anchor = o.pos;
            s.progressAt = now;
            s.motionPos = o.pos;
            s.motionAt = now;
            if (host.recoveryMode) host.recoveryMode(host.ctx, false);
            return false;
        }
        if (t && t->mapObstacle) {
            for (const auto& w : o.caps.weapons) {
                if (InRange(w, *t, false) && w.ready) {
                    s.recoverUntil = 0;
                    s.recovering = false;
                    s.routeRecoveryUntil = 0;
                    s.movementIntent = false;
                    s.motionPos = o.pos;
                    s.motionAt = now;
                    if (host.recoveryMode) host.recoveryMode(host.ctx, false);
                    return false;
                }
            }
        }

        bool mayMove = !o.rangedBusy || o.moveCancelOpen;
        if (!mayMove) {
            for (const auto& w : o.caps.weapons) {
                if (w.slot == o.caps.selectedSlot && w.movingShot) mayMove = true;
            }
        }
        if (!mayMove) {
            s.motionPos = o.pos;
            s.motionAt = now;
        }
        if (o.transportWaiting) return false;

        if (s.routeRecoveryUntil != 0) {
            if (mayMove && now < s.routeRecoveryUntil) {
                if (host.recoveryMode) host.recoveryMode(host.ctx, false);
                return true;
            }
            s.routeRecoveryUntil = 0;
        }

        std::uint64_t motionWindow = s.weave.stage != WeaveState::Stage::None ? 350 : 150;
        for (const auto& w : o.caps.weapons) {
            if (w.slot == o.caps.selectedSlot && !w.movingShot) motionWindow = 350;
        }
        bool stationary = (now >= s.motionAt) && (now - s.motionAt >= motionWindow);
        const double arrivalSq = static_cast<double>(cfg.arrivalDistance) * cfg.arrivalDistance;
        if (s.recoverUntil != 0 && s.recovering && now < s.recoverUntil &&
            (!stationary || now - s.recoveryStartedAt < static_cast<std::uint64_t>((std::min)(cfg.recoveryMs, 500))) &&
            (o.moving || !o.goalKnown || DistanceSq(o.pos, o.goal) > arrivalSq)) {
            if (mayMove) {
                if (host.recoveryMode) host.recoveryMode(host.ctx, true);
                if (host.setMoveType) host.setMoveType(host.ctx, kMoveEventMove);
                if (host.setJumpTime) host.setJumpTime(host.ctx, 0.0f);
                if (!o.moving && s.recoveryDir != 0) {
                    DirectMove(o, s, s.recoveryDir, cfg.recoveryDistance, kMoveEventMove, true, host, now);
                }
            }
            return mayMove;
        }
        if (s.recoverUntil != 0) {
            if (s.recovering && stationary &&
                (o.moving || !o.goalKnown || DistanceSq(o.pos, o.goal) > arrivalSq)) {
                s.attempt = 2;
            }
            s.recoverUntil = 0;
            s.recovering = false;
            s.anchor = o.pos;
            s.progressAt = now;
            s.repathAt = 0;
            if (!o.moving && o.goalKnown && DistanceSq(o.pos, o.goal) <= arrivalSq) {
                s.motionPos = o.pos;
                s.motionAt = now;
                stationary = false;
            }
        }
        if (host.recoveryMode) host.recoveryMode(host.ctx, false);

        const bool planning = o.routePlanning;
        if (planning) {
            if (s.routePlanningAt == 0) s.routePlanningAt = now;
        } else {
            s.routePlanningAt = 0;
        }
        const bool intended = planning ||
            (s.movementIntent && now >= s.movementIntentAt &&
             now - s.movementIntentAt <= static_cast<std::uint64_t>(cfg.stuckMs + cfg.repathMs));
        const bool wanted = o.moving || o.routeActive || o.defenceMoving || intended ||
                            s.cover.stage != CoverState::Stage::None || s.flanking;
        if (!wanted || (!intended && (!o.goalKnown || DistanceSq(o.pos, o.goal) <= arrivalSq))) {
            s.anchor = o.pos;
            s.progressAt = now;
            s.motionPos = o.pos;
            s.motionAt = now;
            return false;
        }

        const float dx = o.pos.x - s.anchor.x;
        const float dz = o.pos.z - s.anchor.z;
        if (dx * dx + dz * dz >= cfg.progressDistance * cfg.progressDistance) {
            s.anchor = o.pos;
            s.progressAt = now;
            s.attempt = 0;
            s.recoveryRetryAt = 0;
            s.routePlanningAt = 0;
            return false;
        }
        const bool planningExpired = planning && now >= s.routePlanningAt &&
            now - s.routePlanningAt >= static_cast<std::uint64_t>(cfg.repathMs);
        if ((planning && !planningExpired) || now < s.recoveryRetryAt) return false;
        if (!planningExpired && !stationary &&
            (now - s.progressAt < static_cast<std::uint64_t>(cfg.stuckMs) || now < s.recoveryAt)) {
            return false;
        }
        if (!mayMove) return false;

        s.attempt += 1;
        s.recoveryStartedAt = now;
        s.recoveryAt = now + static_cast<std::uint64_t>(cfg.recoveryMs + cfg.recoveryCooldownMs);
        if (host.recoveryMode) host.recoveryMode(host.ctx, true);
        if (host.cancelRoute) host.cancelRoute(host.ctx, true);
        s.routePlanningAt = 0;
        if (host.setJumpTime) host.setJumpTime(host.ctx, 0.0f);

        bool started = false;
        while (s.attempt <= 2) {
            const int dir = s.attempt == 1 ? kMoveDirLeft : kMoveDirRight;
            s.recoveryDir = dir;
            if (DirectMove(o, s, dir, cfg.recoveryDistance, kMoveEventMove, true, host, now)) {
                s.recoverUntil = now + static_cast<std::uint64_t>(cfg.recoveryMs);
                s.recovering = true;
                started = true;
                break;
            }
            s.attempt += 1;
        }
        if (!started) {
            s.recoveryDir = 0;
            if (host.recoveryMode) host.recoveryMode(host.ctx, false);
            bool planned = false;
            if (t) {
                planned = MoveToTarget(o, s, *t, tactics::BoostIntent::Chase, cfg, host, now, true);
            } else {
                s.exploring = host.exploreMap && host.exploreMap(host.ctx);
                planned = s.exploring;
                s.movementIntent = true;
                s.movementIntentAt = now;
            }
            s.routeRecoveryUntil = planned ? (now + 200) : 0;
            s.recoveryRetryAt = planned ? 0 : (now + static_cast<std::uint64_t>(cfg.repathMs));
            s.attempt = 0;
            s.anchor = o.pos;
            s.progressAt = now;
            s.recoverUntil = 0;
            s.recovering = false;
        }
        EmitLog(s, cfg, host, "stuck recovery");
        return true;
    }

    static bool GroundStrafe(const PolicyObservation& o, UnitPolicyState& s,
                             const native::Weapon& w, const PolicyConfig& cfg,
                             const PolicyHost& host, std::uint64_t now, bool canFire) noexcept {
        if (cfg.difficulty != 1 || !canFire || !w.movingShot ||
            w.kind == native::WeaponKind::Melee || w.kind == native::WeaponKind::Other) {
            return false;
        }
        const bool turn = now >= s.groundTurnAt;
        if (turn) {
            s.groundLeft = !s.groundLeft;
            s.groundDir = s.groundLeft ? kMoveDirLeft : kMoveDirRight;
        }
        if (turn || !o.moving || o.routeActive) {
            if (!DirectMove(o, s, s.groundDir, cfg.strafeDistance, kMoveEventMove, false, host, now)) {
                return false;
            }
            if (turn) s.groundTurnAt = now + static_cast<std::uint64_t>(cfg.strafeSwitchMs);
        }
        return true;
    }

    static bool Evade(const PolicyObservation& o, UnitPolicyState& s,
                      const native::Weapon& w, const PolicyTarget&,
                      bool committedShot, const PolicyConfig& cfg,
                      const PolicyHost& host, std::uint64_t now, bool canFire) noexcept {
        if (cfg.difficulty < 2 || !cfg.airStrafe || w.kind == native::WeaponKind::Melee ||
            now >= s.threatUntil) {
            return false;
        }
        if (!w.movingShot && canFire && !committedShot) return false;
        const auto intent = committedShot ? tactics::BoostIntent::UrgentRetreat : tactics::BoostIntent::Side;
        const auto bd = tactics::EvaluateBoost(
            s.boost, o.caps.boostFraction, o.grounded, intent,
            now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
        if (!bd.useDash && s.evadeBoost) {
            if (host.setMoveType) host.setMoveType(host.ctx, kMoveEventMove);
            if (host.setJumpTime) host.setJumpTime(host.ctx, 0.0f);
            s.evadeBoost = false;
        }
        const bool turn = now >= s.turnAt || committedShot;
        if (turn || !o.moving || o.routeActive) {
            if (turn) {
                s.left = !s.left;
                s.turnAt = now + static_cast<std::uint64_t>(cfg.strafeSwitchMs);
            }
            const int dir = s.left ? kMoveDirLeft : kMoveDirRight;
            DirectMove(o, s, dir, cfg.strafeDistance,
                       bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now);
            s.evadeBoost = bd.useDash;
            if (bd.allowJump && now >= s.hopAt && o.canJump) {
                if (host.setJumpTime) host.setJumpTime(host.ctx, static_cast<float>(cfg.jumpMs) / 1000.0f);
                s.hopAt = now + static_cast<std::uint64_t>(cfg.jumpCooldownMs);
            }
        }
        EmitLog(s, cfg, host, committedShot ? "ranged duel: committed-shot dodge" : "ranged duel: air strafe");
        return true;
    }

    static bool SpecialTarget(const PolicyObservation& o, const PolicyTarget& t) noexcept {
        return t.alive && !t.mapObstacle && !t.damageProtected &&
               (t.perceptionVisible || t.rangedVisible || t.visible) &&
               t.attackable && t.rangedDistance <= o.specialRange;
    }

    static bool HasOrdinarySlot(const PolicyObservation& o, int slot) noexcept {
        if (slot < 0 || slot >= 3) return false;
        return tactics::IsOrdinaryWeapon(o.caps.weapons[slot]);
    }

    static bool OrdinaryFinisher(const PolicyObservation& o, const PolicyTarget& t) noexcept {
        for (const auto& w : o.caps.weapons) {
            if (tactics::IsOrdinaryWeapon(w) && InRange(w, t, false) && w.ready &&
                w.damage >= static_cast<float>(t.hp)) {
                return true;
            }
        }
        return false;
    }

    static void KeepBoundGun(const PolicyObservation& o, const PolicyTarget& t,
                             const PolicyHost& host) noexcept {
        bool fire = false;
        if (!o.hurt) {
            for (const auto& w : o.caps.weapons) {
                if (tactics::IsOrdinaryWeapon(w) && w.slot == o.caps.selectedSlot &&
                    w.kind != native::WeaponKind::Melee &&
                    InRange(w, t, o.rangedBusy) && (w.ready || o.rangedBusy)) {
                    fire = true;
                }
            }
        }
        if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, fire);
        if (host.aimTarget) host.aimTarget(host.ctx, fire ? t.id : 0);
    }

    static bool ProfileTick(const PolicyObservation& o, UnitPolicyState& s,
                            std::uint32_t policyTargetId, const PolicyConfig& cfg,
                            const PolicyHost& host, std::uint64_t now,
                            bool deferSpecial) noexcept {
        if (cfg.difficulty < 1 || o.hp <= 0) return false;
        const bool specialControl = o.specialControlAllowed && !o.hurt;
        const bool lockedAttack = o.caps.meleeBusy && !o.hurt;
        auto& q = s.special;

        auto releaseLease = [&]() {
            q = {};
            if (host.profileLease) host.profileLease(host.ctx, -1);
            return false;
        };
        auto returnWeapon = [&]() {
            q.returning = true;
            if (q.returnAt == 0) q.returnAt = now;
            if (HasOrdinarySlot(o, o.caps.selectedSlot) ||
                !HasOrdinarySlot(o, q.returnSlot) || now - q.returnAt >= 250) {
                return releaseLease();
            }
            if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
            if (host.requestWeapon) host.requestWeapon(host.ctx, q.returnSlot);
            return true;
        };

        if (!q.active && o.caps.specialBusy) {
            if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
            s.orphanSpecial = true;
            return true;
        }
        if (s.orphanSpecial) {
            s.orphanSpecial = false;
            return false;
        }
        if (q.active) {
            if (o.caps.specialBusy) {
                if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
                q.startedBusy = true;
                q.returnAt = 0;
                return true;
            }
            const bool admitted = o.specialAcknowledged && o.specialAckSequence > q.ackBaseline;
            if (admitted && HasOrdinarySlot(o, o.caps.selectedSlot)) return releaseLease();
            if (admitted && o.specialFinished <= q.finishedBaseline) {
                if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
                if (o.attackNeutral) return returnWeapon();
                q.returnAt = 0;
                return true;
            }
            if (q.returning) return returnWeapon();
            if (q.startedBusy || o.specialFinished > q.finishedBaseline) return returnWeapon();
            if (o.attackNeutral) {
                if (q.neutralAt == 0) q.neutralAt = now;
            } else {
                q.neutralAt = 0;
            }
            if (!admitted && q.neutralAt != 0 && now - q.neutralAt >= 200) {
                s.specialRetryAt = now + 1000;
                return returnWeapon();
            }
            if (!specialControl || lockedAttack) {
                if (o.specialSelected || admitted || o.caps.specialBusy || o.rangedBusy) {
                    if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
                }
                return true;
            }
            const PolicyTarget* target = nullptr;
            for (std::size_t i = 0; i < o.targetCount; ++i) {
                if (o.targets[i].id == q.target && SpecialTarget(o, o.targets[i])) {
                    target = &o.targets[i];
                    break;
                }
            }
            if (!target) return returnWeapon();
            if (!q.defensive && !admitted &&
                (o.defenceMoving || target->alliedComboActive || OrdinaryFinisher(o, *target) ||
                 (!target->hurt && !target->meleeTracking && !target->meleeSwinging))) {
                return returnWeapon();
            }
            if (!o.spReady) return returnWeapon();
            if (host.setAttackTarget) host.setAttackTarget(host.ctx, q.target);
            if (!o.specialSelected) {
                KeepBoundGun(o, *target, host);
                if (host.requestWeapon) host.requestWeapon(host.ctx, 3);
            } else {
                if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, true);
            }
            return true;
        }

        if (deferSpecial || now < s.specialRetryAt || !o.specialAvailable || !o.spReady ||
            !specialControl || lockedAttack || o.caps.specialBusy || o.rangedBusy) {
            return false;
        }

        const PolicyTarget* target = nullptr;
        bool defensiveCast = false;
        const std::uint32_t activeTarget = policyTargetId ? policyTargetId : o.nativeTarget;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& t = o.targets[i];
            const bool melee = t.selectedTarget == o.id && (t.meleeTracking || t.meleeSwinging);
            const bool pressure = t.selectedTarget == o.id && t.rangedFiring;
            const bool received = t.id == o.meleeAttacker || (o.hurt && t.id == activeTarget);
            const bool defensive = received || (!t.alliedComboActive &&
                (melee || (pressure && !OrdinaryFinisher(o, t))));
            if (SpecialTarget(o, t) && defensive) {
                if (!target || t.id == o.meleeAttacker ||
                    (target->id != o.meleeAttacker && t.distance < target->distance)) {
                    target = &t;
                    defensiveCast = true;
                }
            }
        }
        if (!target && cfg.difficulty >= 2 && !o.defenceMoving) {
            for (std::size_t i = 0; i < o.targetCount; ++i) {
                const auto& t = o.targets[i];
                if (t.id == activeTarget && SpecialTarget(o, t) &&
                    (t.hurt || t.meleeTracking || t.meleeSwinging) &&
                    !t.alliedComboActive && !OrdinaryFinisher(o, t)) {
                    target = &t;
                    break;
                }
            }
        }
        if (!target) return false;

        q = {};
        q.active = true;
        q.target = target->id;
        q.returnSlot = o.caps.selectedSlot;
        q.started = now;
        q.neutralAt = o.attackNeutral ? now : 0;
        q.finishedBaseline = o.specialFinished;
        q.ackBaseline = o.specialAckSequence;
        q.defensive = defensiveCast;
        if (host.profileLease) host.profileLease(host.ctx, o.caps.selectedSlot);
        if (host.setAttackTarget) host.setAttackTarget(host.ctx, target->id);
        if (host.meleeGate) host.meleeGate(host.ctx, false, false);
        KeepBoundGun(o, *target, host);
        if (host.requestWeapon) host.requestWeapon(host.ctx, 3);
        return true;
    }

    static const PolicyTarget* FindProtectedTarget(const PolicyObservation& o,
                                                   const UnitPolicyState& s) noexcept {
        const PolicyTarget *held = nullptr, *nativeT = nullptr, *nearest = nullptr;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& t = o.targets[i];
            if (t.alive && t.enemy && ContactVisible(t) && t.damageProtected) {
                if (t.id == s.target) held = &t;
                else if (t.id == o.nativeTarget) nativeT = &t;
                else if (!nearest || t.distance < nearest->distance ||
                         (t.distance == nearest->distance && t.id < nearest->id)) {
                    nearest = &t;
                }
            }
        }
        return held ? held : (nativeT ? nativeT : nearest);
    }

    static const native::Weapon* SelectedOrFallbackWeapon(const PolicyObservation& o) noexcept {
        const native::Weapon* fallback = nullptr;
        for (const auto& w : o.caps.weapons) {
            if (!tactics::IsOrdinaryWeapon(w)) continue;
            if (w.slot == o.caps.selectedSlot) return &w;
            if (!fallback ||
                (w.kind != native::WeaponKind::Melee && fallback->kind == native::WeaponKind::Melee) ||
                w.range > fallback->range) {
                fallback = &w;
            }
        }
        return fallback;
    }

    static void PositionForProtected(const PolicyObservation& o, UnitPolicyState& s,
                                     const PolicyTarget& t, const tactics::UnitStyle&,
                                     const PolicyConfig& cfg, const PolicyHost& host,
                                     std::uint64_t now) noexcept {
        if (o.caps.specialBusy || o.rangedBusy) {
            if (host.releaseHeldIntent) host.releaseHeldIntent(host.ctx);
        } else if (!o.caps.meleeBusy) {
            if (host.setAttackOnOff) host.setAttackOnOff(host.ctx, false);
        }
        if (host.cadence) host.cadence(host.ctx, 0);
        if (host.setAttackTarget) host.setAttackTarget(host.ctx, t.id);
        if (host.aimTarget) host.aimTarget(host.ctx, t.id);
        s.weave = {};
        s.cover = {};
        s.flanking = false;
        s.cooldownMoving = false;
        if (host.setJumpTime) host.setJumpTime(host.ctx, 0.0f);

        const native::Weapon* w = SelectedOrFallbackWeapon(o);
        if (!w || o.caps.meleeBusy || o.caps.specialBusy) {
            EmitLog(s, cfg, host, "protected target: hold attack until native action ends");
            return;
        }
        const bool mayMove = !o.rangedBusy || o.moveCancelOpen || w->movingShot;
        if (!mayMove) {
            EmitLog(s, cfg, host, "protected target: hold legal stationary action");
            return;
        }
        if (o.defenceMoving) {
            if (host.setMoveType) host.setMoveType(host.ctx, kMoveEventMove);
            EmitLog(s, cfg, host, "protected target: retain defensive positioning");
            return;
        }
        const float range = (std::max)(w->range, 120.0f);
        const float desired = w->kind == native::WeaponKind::Melee
            ? (std::max)(120.0f, range * 0.8f)
            : (std::max)(300.0f, range * 0.65f);
        const float nearDist = (std::max)(90.0f, desired * 0.65f);
        const float farDist = desired + (std::max)(80.0f, range * 0.1f);
        const float distance = TargetDistance(*w, t);
        if (distance < nearDist) {
            DirectMove(o, s, kMoveDirBackward,
                       (std::min)(cfg.strafeDistance, (std::max)(100.0f, nearDist - distance + 80.0f)),
                       kMoveEventMove, false, host, now);
            EmitLog(s, cfg, host, "protected target: walk back to engagement range");
            return;
        }
        if (distance > farDist) {
            const float dx = o.pos.x - t.ground.x;
            const float dz = o.pos.z - t.ground.z;
            if (dx * dx + dz * dz > 1.0f && distance > 1.0f &&
                (!o.routeActive || now >= s.protectedRepathAt)) {
                const Vec3 p = {
                    t.ground.x + dx * desired / distance,
                    t.ground.y,
                    t.ground.z + dz * desired / distance,
                };
                s.protectedRepathAt = now + static_cast<std::uint64_t>(cfg.repathMs);
                if (host.route && host.route(host.ctx, t.id, false, &p, true) == 1) {
                    s.movementIntent = true;
                    s.movementIntentAt = now;
                    if (host.setMoveType) host.setMoveType(host.ctx, kMoveEventMove);
                    EmitLog(s, cfg, host, "protected target: walk to engagement range");
                    return;
                }
            } else if (o.routeActive) {
                if (host.setMoveType) host.setMoveType(host.ctx, kMoveEventMove);
                EmitLog(s, cfg, host, "protected target: continue engagement route");
                return;
            }
        }
        if (now >= s.protectedStepAt || !o.moving) {
            s.protectedLeft = !s.protectedLeft;
            s.protectedStepAt = now + static_cast<std::uint64_t>(cfg.strafeSwitchMs);
            DirectMove(o, s, s.protectedLeft ? kMoveDirLeft : kMoveDirRight,
                       (std::min)(cfg.strafeDistance, 200.0f), kMoveEventMove, false, host, now);
        }
        EmitLog(s, cfg, host, "protected target: walk for the next legal opening");
    }

    static const PolicyTarget* SelectRouteObstacle(const PolicyObservation& o,
                                                   UnitPolicyState& s,
                                                   const PolicyTarget* t,
                                                   const PolicyHost& host,
                                                   const PolicyConfig& cfg,
                                                   std::uint64_t,
                                                   bool& releasingOut) noexcept {
        releasingOut = false;
        if (!o.hasObstacle) return t;
        bool canBreach = false;
        for (const auto& w : o.caps.weapons) {
            if (tactics::IsUsableWeapon(w, o.rangedBusy && w.slot == o.caps.selectedSlot)) {
                canBreach = true;
                break;
            }
        }
        if (canBreach && o.obstacle.hp > 0 && o.obstacle.attackable && AnyVisible(o.obstacle) &&
            (!t || !AnyInRange(o, *t)) && !o.caps.specialBusy && !o.forcedMoving) {
            if (host.footOk && host.advancePoint) {
                const Vec3 toObs = Normalize({o.obstacle.ground.x - o.pos.x, 0.0f, o.obstacle.ground.z - o.pos.z});
                const Vec3 perp{toObs.z, 0.0f, -toObs.x};
                const Vec3 leftFlank{o.pos.x + perp.x * 220.0f, o.pos.y, o.pos.z + perp.z * 220.0f};
                const Vec3 rightFlank{o.pos.x - perp.x * 220.0f, o.pos.y, o.pos.z - perp.z * 220.0f};
                const bool leftOk = host.footOk(host.ctx, leftFlank) &&
                                    host.aerialGeom.ClearBody(o.pos, leftFlank, true);
                const bool rightOk = host.footOk(host.ctx, rightFlank) &&
                                     host.aerialGeom.ClearBody(o.pos, rightFlank, true);
                if (macro::ShouldFlankDestroyable(o.obstacle.hp, o.obstacle.maxHp, leftOk || rightOk)) {
                    const Vec3 flankPt = leftOk ? leftFlank : rightFlank;
                    if (host.advancePoint(host.ctx, flankPt, 240.0f, true)) {
                        EmitLog(s, cfg, host, "flank high-hp destroyable obstacle");
                        return t;
                    }
                }
            }
            const bool held = s.target == o.obstacle.id || o.nativeTarget == o.obstacle.id;
            if (o.meleeTracking && !o.meleeSwinging && !held) {
                if (host.meleeGate) host.meleeGate(host.ctx, true, true);
                EmitLog(s, cfg, host, "release blocked tracking before breaching a route obstacle");
                releasingOut = true;
                return t;
            }
            if (!o.caps.meleeBusy || held) {
                s.weave = {};
                s.cover = {};
                if (host.meleeGate) host.meleeGate(host.ctx, false, false);
                return &o.obstacle;
            }
        }
        return t;
    }

    static void BindTarget(const PolicyObservation& o, UnitPolicyState& s,
                           const PolicyTarget& t, const PolicyConfig& cfg,
                           const PolicyHost& host, std::uint64_t now) noexcept {
        if (s.target != t.id) {
            s.target = t.id;
            s.targetAt = now + static_cast<std::uint64_t>(cfg.targetHoldMs);
            s.repathAt = 0;
            s.meleeAdvanceTarget = 0;
            s.meleeAdvanceAt = 0;
            if (host.setAttackTarget) host.setAttackTarget(host.ctx, t.id);
            s.cover = {};
            s.flanking = false;
        } else if (o.nativeTarget != t.id && o.attackNeutral &&
                   !t.remembered && ContactVisible(t)) {
            if (host.setAttackTarget) host.setAttackTarget(host.ctx, t.id);
        }
    }

    static bool FinishBoostStart(const PolicyObservation& o, UnitPolicyState& s,
                                 const native::Weapon& w, bool inRange) noexcept {
        if (w.kind == native::WeaponKind::Melee || !w.ready || !inRange) {
            s.hasStationaryBoostAnchor = false;
            return false;
        }
        const bool starting = o.movementState == 72 || o.movementPending == 72;
        if (starting && !s.hasStationaryBoostAnchor) {
            s.stationaryBoostAnchor = o.pos;
            s.hasStationaryBoostAnchor = true;
        }
        if (!s.hasStationaryBoostAnchor) return false;
        const float dx = o.pos.x - s.stationaryBoostAnchor.x;
        const float dy = o.pos.y - s.stationaryBoostAnchor.y;
        const float dz = o.pos.z - s.stationaryBoostAnchor.z;
        const bool progressed = dx * dx + dz * dz > 0.01f || dy * dy > 4.0f;
        if (starting || (o.movementState == 92 && !progressed)) return true;
        s.hasStationaryBoostAnchor = false;
        return false;
    }

    squad::SquadAssignment ObserveSquadAndTargets(const PolicyObservation& o,
                                                  UnitPolicyState& s,
                                                  std::uint64_t now) {
        squad::BotSample self{};
        self.id = o.id;
        self.team = o.team;
        self.pos = o.pos;
        self.facing = o.forward;
        self.targetId = s.target ? s.target : o.nativeTarget;
        self.threatId = o.meleeAttacker ? o.meleeAttacker : s.target;
        self.rescueUrgent = o.hurt || o.meleePressure;
        self.underMeleeAttack = o.meleePressure;
        self.canBeAssigned = true;
        for (const auto& w : o.caps.weapons) {
            if (!tactics::IsOrdinaryWeapon(w) || w.kind == native::WeaponKind::Melee) continue;
            if (w.ready) self.hasReadyRanged = true;
            if (w.isKnockdown) self.hasKnockdownWeapon = true;
        }
        self.canEngageDirectLos = self.hasReadyRanged;
        squad_.ObserveBot(self, now);

        for (std::size_t i = 0; i < o.allyCount; ++i) {
            const auto& a = o.allies[i];
            if (!a.isHuman || a.id == 0) continue;
            squad::BotSample human{};
            human.id = a.id;
            human.team = o.team;
            human.pos = a.pos;
            human.facing = a.forward;
            human.targetId = a.selectedTarget;
            human.threatId = a.meleeAttacker ? a.meleeAttacker : a.selectedTarget;
            human.rescueUrgent = a.hurt || a.meleeAttacker != 0;
            human.underMeleeAttack = a.meleeAttacker != 0;
            human.canBeAssigned = false;
            squad_.ObserveBot(human, now);
        }

        std::array<squad::SquadEnemy, squad::kMaxEnemies> enemies{};
        std::size_t enemyCount = 0;
        for (std::size_t i = 0; i < o.targetCount; ++i) {
            const auto& t = o.targets[i];
            if (!t.alive || !t.enemy) continue;
            auto& est = enemyStates_[t.id];
            const bool teleported = est.hasPos && now >= est.seenAt &&
                (now - est.seenAt) <= 500 &&
                DistanceSq(t.ground, est.lastPos) > 350.0 * 350.0;
            if ((t.cloaked && !est.wasCloaked) || (!t.cloaked && est.wasCloaked) || teleported) {
                if (s.target == t.id) {
                    s.weave = {};
                }
                s.repathAt = 0;
            }
            if (t.knockedDown && !est.wasKnockedDown) {
                bool allyCredit = false;
                for (std::size_t j = 0; j < o.allyCount; ++j) {
                    const auto& a = o.allies[j];
                    if (a.selectedTarget == t.id || a.contactTarget == t.id || a.rangedTarget == t.id) {
                        allyCredit = true;
                        break;
                    }
                }
                est.downedByAlly = allyCredit;
                est.downedAtMs = allyCredit ? now : 0;
            } else if (!t.knockedDown) {
                est.downedByAlly = false;
                est.downedAtMs = 0;
            }
            est.hasPos = true;
            est.lastPos = t.ground;
            est.seenAt = now;
            est.wasCloaked = t.cloaked;
            est.wasKnockedDown = t.knockedDown;

            if (enemyCount < squad::kMaxEnemies) {
                auto& sqe = enemies[enemyCount++];
                sqe.id = t.id;
                sqe.team = t.team != o.team ? t.team : (o.team + 1u);
                sqe.pos = t.ground;
                sqe.knockedDown = t.knockedDown;
                sqe.downedByAlly = est.downedByAlly;
                sqe.downedAtMs = est.downedAtMs;
                sqe.alive = true;
            }
        }
        squad_.Recompute(o.team, enemies.data(), enemyCount, now);
        return squad_.AssignmentFor(o.id);
    }

    static bool TryMissionRegroup(const PolicyObservation& o, UnitPolicyState& s,
                                  const PolicyHost& host) noexcept {
        if (!host.advancePoint) return false;
        const PolicyAlly* human = nullptr;
        for (std::size_t i = 0; i < o.allyCount; ++i) {
            if (o.allies[i].isHuman) {
                human = &o.allies[i];
                break;
            }
        }
        if (!human) return false;
        const Vec3 slotPos = mission::ComputeRegroupSlot(human->pos, human->forward, o.wingmanSlot);
        if (DistanceSq(o.pos, slotPos) <= 130.0 * 130.0) {
            if (!s.noOpponentIdle && (o.moving || o.routeActive) && host.moveStop) {
                host.moveStop(host.ctx);
            }
            s.noOpponentIdle = true;
            s.movementIntent = false;
            return false;
        }
        s.noOpponentIdle = false;
        if (host.advancePoint(host.ctx, slotPos, 240.0f, false)) {
            s.movementIntent = true;
            return true;
        }
        return false;
    }

    static bool TryBatch3CombatManeuvers(const PolicyObservation& o, UnitPolicyState& s,
                                          const PolicyTarget& t, const tactics::UnitStyle& style,
                                          const squad::SquadAssignment& /*sqAsg*/,
                                          const tactics::WeaponEvalContext& evalCtx,
                                          float closingSpeed, const PolicyConfig& cfg,
                                          const PolicyHost& host, std::uint64_t now,
                                          bool& actedOut) noexcept {
        actedOut = false;
        if (o.caps.meleeBusy || o.caps.specialBusy || o.defenceMoving || o.hurt || o.forcedMoving) {
            return false;
        }

        // 1. Live enemy projectile dodge on Hard when incoming ray enters 75u torso tube.
        if (cfg.difficulty >= 2 && o.incomingProjectile.threatening) {
            const auto bd = tactics::EvaluateBoost(
                s.boost, o.caps.boostFraction, o.grounded, tactics::BoostIntent::UrgentRetreat,
                now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
            const int dir = o.incomingProjectile.dodgeRight >= 0 ? kMoveDirRight : kMoveDirLeft;
            if (DirectMove(o, s, dir, cfg.strafeDistance,
                           bd.useDash ? kMoveEventDash : kMoveEventMove, false, host, now)) {
                if (bd.allowJump && now >= s.hopAt && o.canJump && host.setJumpTime) {
                    host.setJumpTime(host.ctx, static_cast<float>(cfg.jumpMs) / 1000.0f);
                    s.hopAt = now + static_cast<std::uint64_t>(cfg.jumpCooldownMs);
                }
                actedOut = true;
                EmitLog(s, cfg, host, "incoming projectile dodge");
                return true;
            }
        }

        // 2. Diving-sword defense: perpendicular boost evade against airborne melee dive.
        const auto dive = aerial::EvaluateDivingSword(
            s.flight, o.pos, o.forward, t.ground, t.grounded, t.verticalVelocity,
            evalCtx.targetAlliedCombo || (t.meleeRange > 0.0f && t.meleeTracking), host.aerialGeom, now);
        if (dive.evadeActive) {
            if (host.cancelRoute) host.cancelRoute(host.ctx, false);
            const auto bd = tactics::EvaluateBoost(
                s.boost, o.caps.boostFraction, o.grounded, tactics::BoostIntent::UrgentRetreat,
                now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
            if (host.setMoveType) host.setMoveType(host.ctx, bd.useDash ? kMoveEventDash : kMoveEventMove);
            if (host.advancePoint && host.advancePoint(host.ctx, dive.evadePos, 240.0f, true)) {
                actedOut = true;
                EmitLog(s, cfg, host, "diving sword evade");
                return true;
            }
        }

        // 3. Stride-loop breaker: 1700ms oscillation triggers 1000ms lateral escape.
        const auto stride = s.strideLoop.Update(o.pos, now, o.forward);
        if (stride.escaping) {
            if (host.advancePoint && host.advancePoint(host.ctx, stride.escapePos, 240.0f, true)) {
                actedOut = true;
                EmitLog(s, cfg, host, "stride-loop escape");
                return true;
            }
        }

        // 4. After-control peel & counter-rush scoring for Marksman/Skirmisher.
        auto footingCheck = [&](Vec3 pt) -> bool {
            return !host.footOk || host.footOk(host.ctx, pt);
        };
        const auto afterCtrl = counter_rush::EvaluateAfterControl(
            {style.archetype, o.pos, t.ground, t.knockedDown, now, s.afterControlUntilMs},
            footingCheck);
        s.afterControlUntilMs = afterCtrl.nextActiveUntilMs;
        if (afterCtrl.active && host.advancePoint &&
            host.advancePoint(host.ctx, afterCtrl.peelPos, 240.0f, true)) {
            const auto bd = tactics::EvaluateBoost(
                s.boost, o.caps.boostFraction, o.grounded, tactics::BoostIntent::Retreat,
                now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
            if (host.setMoveType) host.setMoveType(host.ctx, bd.useDash ? kMoveEventDash : kMoveEventMove);
            actedOut = true;
            EmitLog(s, cfg, host, "after-control peel");
            return true;
        }

        if (style.archetype != tactics::Archetype::Brawler && !t.mapObstacle) {
            std::array<Vec3, 16> otherEnemies{};
            std::size_t otherCount = 0;
            for (std::size_t i = 0; i < o.targetCount && otherCount < otherEnemies.size(); ++i) {
                if (o.targets[i].alive && o.targets[i].enemy && o.targets[i].id != t.id) {
                    otherEnemies[otherCount++] = o.targets[i].ground;
                }
            }
            std::array<Vec3, 16> allyPos{};
            std::size_t allyCount = 0;
            Vec3 nearestAlly{};
            bool hasAlly = false;
            double bestAllyDistSq = 1e30;
            for (std::size_t i = 0; i < o.allyCount && allyCount < allyPos.size(); ++i) {
                allyPos[allyCount++] = o.allies[i].pos;
                const double dSq = DistanceSq(o.pos, o.allies[i].pos);
                if (!hasAlly || dSq < bestAllyDistSq) {
                    hasAlly = true;
                    bestAllyDistSq = dSq;
                    nearestAlly = o.allies[i].pos;
                }
            }
            counter_rush::CounterRushRequest crReq{};
            crReq.selfPos = o.pos;
            crReq.selfForward = o.forward;
            crReq.threatPos = t.ground;
            crReq.distance = t.rangedDistance;
            crReq.closingSpeed = closingSpeed;
            crReq.threatHasMelee = t.meleeRange > 0.0f || t.meleeTracking || t.meleeApproaching;
            crReq.hasAlly = hasAlly;
            crReq.nearestAllyPos = nearestAlly;
            crReq.otherEnemies = otherEnemies.data();
            crReq.otherEnemyCount = otherCount;
            crReq.allies = allyPos.data();
            crReq.allyCount = allyCount;
            const auto cr = counter_rush::EvaluateCounterRush(crReq, footingCheck);
            if (cr.active && host.advancePoint &&
                host.advancePoint(host.ctx, cr.retreatPos, 240.0f, true)) {
                const auto bd = tactics::EvaluateBoost(
                    s.boost, o.caps.boostFraction, o.grounded, tactics::BoostIntent::UrgentRetreat,
                    now, cfg.difficulty, cfg.boostReservePercent / 100.0f);
                if (host.setMoveType) host.setMoveType(host.ctx, bd.useDash ? kMoveEventDash : kMoveEventMove);
                actedOut = true;
                EmitLog(s, cfg, host, "counter-rush retreat");
                return true;
            }
        }

        // 5. Legal aerial tactical perch, PerchWatch breakout, and ledge climb.
        if (o.canJump && cfg.difficulty >= 2 && host.aerialGeom.ground != nullptr) {
            bool wantsBreakout = false;
            const auto watchPerch = aerial::UpdatePerchWatch(
                s.flight, t.id, o.pos, t.ground, t.hp, host.aerialGeom, now, wantsBreakout);
            const auto scanPerch = !s.flight.active && style.archetype == tactics::Archetype::Marksman
                ? aerial::ScanTacticalPerch(s.flight, o.pos, t.ground, true, host.aerialGeom, now)
                : aerial::PerchCandidate{};

            Vec3 climbGoal{};
            bool shouldStepFlight = s.flight.active;
            if (shouldStepFlight) {
                climbGoal = s.flight.landing;
            } else if (wantsBreakout && watchPerch.found) {
                shouldStepFlight = true;
                climbGoal = watchPerch.pos;
            } else if (scanPerch.found && scanPerch.heightGain >= 50.0f) {
                shouldStepFlight = true;
                climbGoal = scanPerch.pos;
            }

            if (shouldStepFlight) {
                const auto cmd = aerial::StepFlight(
                    s.flight, o.pos, climbGoal, o.grounded, o.verticalVelocity, host.aerialGeom, now);
                if (cmd.active && host.advancePoint) {
                    if (host.setJumpTime) host.setJumpTime(host.ctx, cmd.jumpSeconds);
                    if (host.setMoveType) host.setMoveType(host.ctx, cmd.dash ? kMoveEventDash : kMoveEventMove);
                    if (host.advancePoint(host.ctx, cmd.moveGoal, 240.0f, true)) {
                        actedOut = true;
                        EmitLog(s, cfg, host, "aerial tactical perch climb");
                        return true;
                    }
                }
            }

            if ((t.ground.y - o.pos.y) < -aerial::kUnsafeDropY &&
                !aerial::SafeDescent(o.pos, t.ground, host.aerialGeom) && host.moveStop) {
                host.moveStop(host.ctx);
                actedOut = true;
                EmitLog(s, cfg, host, "safe descent blocked sheer drop");
                return true;
            }
        }

        return false;
    }

    struct TrackedEnemyState {
        bool hasPos = false;
        Vec3 lastPos{};
        std::uint64_t seenAt = 0;
        bool wasCloaked = false;
        bool wasKnockedDown = false;
        bool downedByAlly = false;
        std::uint64_t downedAtMs = 0;
    };

    std::unordered_map<std::uint32_t, UnitPolicyState> states_;
    std::unordered_map<std::uint32_t, TrackedEnemyState> enemyStates_;
    tactics::PilotReads pilotReads_;
    squad::SquadCoordinator squad_;
    std::uint64_t sweepAt_ = 0;
};

}  // namespace battle_ai::policy
