#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "combat_math.h"
#include "unit_tactics.h"

namespace battle_ai::tactics {

enum class MeleeMode : std::uint8_t {
    None,
    Chase,
    Bait,
    WhiffPunish,
    Probe,
    Feint,
    Guard,
    HeightChase,
};

struct MeleeState {
    // Enemy swing whiff tracker.
    std::uint32_t enemySwingId = 0;
    std::uint64_t enemySwingStartedAt = 0;
    int hpAtEnemySwing = 0;
    bool enemySwingingLast = false;

    // Active punish / probe / feint timers.
    std::uint64_t counterUntil = 0;
    std::uint64_t probeUntil = 0;
    std::uint64_t nextProbeAt = 0;
    std::uint64_t feintUntil = 0;
    std::uint64_t nextFeintAt = 0;

    // Passing-target sword hold window (max 360ms).
    std::uint64_t passHoldUntil = 0;
    std::uint32_t passHoldTarget = 0;

    // Post-rescue-break backout window (500ms).
    std::uint64_t rescueUnhookUntil = 0;
};

struct MeleeContext {
    Vec3 selfPos{};
    int selfHp = 1000;
    int selfMaxHp = 1000;
    bool selfMeleeBusy = false;
    bool selfMeleeSwinging = false;
    bool selfMeleeTracking = false;
    bool selfHurt = false;
    int nearbyEnemyCount = 1;
    int difficulty = 1;
    Archetype archetype = Archetype::Brawler;

    std::uint32_t targetId = 0;
    Vec3 targetPos{};
    Vec3 targetGround{};
    Vec3 targetVel{};
    Vec3 targetForward{};
    float meleeDistance = 0.0f;
    float ownMeleeRange = 0.0f;
    float ownStrikeRange = 0.0f;
    float enemyMeleeRange = 300.0f;
    bool targetMeleeTracking = false;
    bool targetMeleeSwinging = false;
    bool targetHurt = false;
    bool targetLandingOpening = false;
};

struct MeleePlan {
    MeleeMode mode = MeleeMode::None;
    float desiredDistance = 260.0f;
    bool allowSwing = true;
    bool overrideRetreat = false;
    bool wantLateralStrafe = false;
    bool wantBackstep = false;
    bool wantDash = false;
    float windupSeconds = 0.22f;
};

inline bool IsFacingPoint(Vec3 origin, Vec3 forward, Vec3 point, double minDot) noexcept {
    Vec3 delta = {point.x - origin.x, 0.0f, point.z - origin.z};
    Vec3 fwd = {forward.x, 0.0f, forward.z};
    const double dLen = Length(delta);
    const double fLen = Length(fwd);
    if (dLen < 1.0 || fLen < 0.5) return false;
    return Dot(delta, fwd) / (dLen * fLen) >= minDot;
}

// Fighting-game melee neutral state machine:
//   Whiff -> WhiffPunish (0.65s window, 0.075s windup, overrides Guard retreat)
//   Bait (step outside active enemy swing with lateral strafe)
//   HeightChase (avoid flat tracking when |dy| > 130)
//   Guard (low HP or outnumbered without punish opening)
//   Probe / Feint (Hard-difficulty spacing pressure)
inline MeleePlan EvaluateMeleeNeutral(MeleeState& state,
                                      const MeleeContext& ctx,
                                      std::uint64_t now) noexcept {
    MeleePlan plan{};
    if (ctx.ownMeleeRange <= 0.0f || ctx.targetId == 0) return plan;

    const bool enemyActiveSwing = ctx.targetMeleeTracking || ctx.targetMeleeSwinging;
    const bool enemyFacingSelf =
        IsFacingPoint(ctx.targetGround, ctx.targetForward, ctx.selfPos, 0.35);

    // 1. Observe enemy swing startup & detect whiff when it ends cleanly.
    if (enemyActiveSwing && ctx.meleeDistance <= 600.0f && enemyFacingSelf) {
        if (!state.enemySwingingLast || state.enemySwingId != ctx.targetId) {
            state.enemySwingId = ctx.targetId;
            state.enemySwingStartedAt = now;
            state.hpAtEnemySwing = ctx.selfHp;
        }
        state.enemySwingingLast = true;
    } else if (state.enemySwingingLast) {
        const std::uint64_t dur =
            (now >= state.enemySwingStartedAt) ? (now - state.enemySwingStartedAt) : 0;
        const bool sameTarget = state.enemySwingId == ctx.targetId;
        const bool undamaged = ctx.selfHp >= state.hpAtEnemySwing && !ctx.selfHurt;
        if (sameTarget && undamaged && dur >= 60 && dur <= 3000 && ctx.meleeDistance <= 620.0f) {
            state.counterUntil = now + 650;
        }
        state.enemySwingingLast = false;
        state.enemySwingId = 0;
    }

    // 2. Active rescue-break unhook backout.
    if (now < state.rescueUnhookUntil) {
        plan.mode = MeleeMode::Guard;
        plan.desiredDistance = (std::max)(340.0f, ctx.enemyMeleeRange + 140.0f);
        plan.allowSwing = false;
        plan.wantBackstep = true;
        plan.wantDash = true;
        return plan;
    }

    // 3. Height chase: do not flat-rush a target high above/below us.
    const float heightDiff = std::fabs(ctx.targetGround.y - ctx.selfPos.y);
    if (heightDiff > 130.0f && !ctx.selfMeleeBusy) {
        plan.mode = MeleeMode::HeightChase;
        plan.desiredDistance = (std::max)(260.0f, ctx.ownMeleeRange * 0.75f);
        plan.allowSwing = ctx.meleeDistance <= ctx.ownStrikeRange;
        return plan;
    }

    // 4. WhiffPunish: highest-priority aggressive counter window!
    if (now < state.counterUntil) {
        plan.mode = MeleeMode::WhiffPunish;
        plan.desiredDistance = 110.0f;
        plan.allowSwing = true;
        plan.overrideRetreat = true;
        plan.wantDash = true;
        plan.windupSeconds = 0.075f;
        return plan;
    }

    // 5. Bait: enemy actively swinging/tracking at us while we are free.
    const float safeEnemyReach = (std::max)(180.0f, ctx.enemyMeleeRange);
    if (enemyActiveSwing && enemyFacingSelf && !ctx.selfMeleeBusy &&
        ctx.meleeDistance <= (std::max)(460.0f, safeEnemyReach + 120.0f)) {
        plan.mode = MeleeMode::Bait;
        plan.desiredDistance = (std::max)(260.0f, safeEnemyReach + 85.0f);
        plan.allowSwing = false;
        plan.wantBackstep = ctx.meleeDistance < plan.desiredDistance;
        plan.wantLateralStrafe = true;
        plan.wantDash = ctx.meleeDistance < safeEnemyReach + 40.0f;
        return plan;
    }

    // 6. Guard: low HP or outnumbered brawler drops reckless sword rush.
    const float hpRatio = ctx.selfMaxHp > 0
        ? static_cast<float>(ctx.selfHp) / static_cast<float>(ctx.selfMaxHp)
        : 1.0f;
    if (ctx.archetype == Archetype::Brawler && !ctx.targetLandingOpening && !ctx.targetHurt &&
        (hpRatio < 0.30f || (ctx.nearbyEnemyCount > 1 && hpRatio < 0.60f))) {
        plan.mode = MeleeMode::Guard;
        plan.desiredDistance = (std::max)(340.0f, safeEnemyReach + 110.0f);
        plan.allowSwing = ctx.meleeDistance <= ctx.ownStrikeRange * 0.90f;
        plan.wantLateralStrafe = true;
        plan.wantBackstep = ctx.meleeDistance < plan.desiredDistance * 0.85f;
        return plan;
    }

    // 7. Hard-mode Probe & Feint neutral spacing for brawlers.
    if (ctx.difficulty >= 2 && ctx.archetype == Archetype::Brawler &&
        !ctx.selfMeleeBusy && !ctx.targetHurt && !ctx.targetLandingOpening) {
        if (now < state.probeUntil) {
            plan.mode = MeleeMode::Probe;
            plan.desiredDistance = safeEnemyReach + 85.0f;
            plan.allowSwing = ctx.meleeDistance <= ctx.ownStrikeRange;
            plan.wantLateralStrafe = true;
            return plan;
        }
        if (now < state.feintUntil) {
            plan.mode = MeleeMode::Feint;
            plan.desiredDistance = (std::max)(240.0f, safeEnemyReach * 0.85f);
            plan.allowSwing = false;
            plan.wantLateralStrafe = true;
            return plan;
        }
        if (now >= state.nextProbeAt && ctx.meleeDistance > safeEnemyReach + 30.0f &&
            ctx.meleeDistance <= safeEnemyReach + 240.0f) {
            state.probeUntil = now + 420;
            state.nextProbeAt = now + 3400;
            plan.mode = MeleeMode::Probe;
            plan.desiredDistance = safeEnemyReach + 85.0f;
            plan.allowSwing = false;
            plan.wantLateralStrafe = true;
            return plan;
        }
        if (now >= state.nextFeintAt && ctx.meleeDistance > ctx.ownStrikeRange &&
            ctx.meleeDistance <= (std::max)(320.0f, safeEnemyReach + 60.0f)) {
            state.feintUntil = now + 200;
            state.nextFeintAt = now + 2600;
            plan.mode = MeleeMode::Feint;
            plan.desiredDistance = (std::max)(240.0f, safeEnemyReach * 0.85f);
            plan.allowSwing = false;
            plan.wantLateralStrafe = true;
            return plan;
        }
    }

    // 8. Standard aggressive Chase / Punish opening.
    plan.mode = MeleeMode::Chase;
    plan.desiredDistance = ctx.targetLandingOpening ? 120.0f : (std::max)(140.0f, ctx.ownStrikeRange * 0.80f);
    plan.allowSwing = true;
    plan.wantDash = ctx.meleeDistance > ctx.ownStrikeRange * 1.15f;
    return plan;
}

// Holds a sword swing for up to 360ms if relative velocity over windup carries
// a non-staggered target outside strike reach (crossing sharply >65 deg or
// retreating faster than 95 u/s).
inline bool ShouldHoldPassingSwing(MeleeState& state,
                                   const MeleeContext& ctx,
                                   float windupSeconds,
                                   std::uint64_t now) noexcept {
    if (ctx.selfMeleeBusy || ctx.targetHurt || ctx.targetLandingOpening ||
        ctx.ownStrikeRange <= 0.0f || ctx.meleeDistance > ctx.ownMeleeRange) {
        state.passHoldUntil = 0;
        return false;
    }
    if (state.passHoldTarget == ctx.targetId && now >= state.passHoldUntil &&
        state.passHoldUntil != 0) {
        // Bounded hold expired: commit or move instead of hesitating forever.
        state.passHoldUntil = 0;
        state.passHoldTarget = 0;
        return false;
    }

    const Vec3 toTarget = {ctx.targetPos.x - ctx.selfPos.x, 0.0f, ctx.targetPos.z - ctx.selfPos.z};
    const Vec3 velH = {ctx.targetVel.x, 0.0f, ctx.targetVel.z};
    const double dist = Length(toTarget);
    const double speed = Length(velH);
    if (dist < 1.0 || speed < 75.0) {
        state.passHoldUntil = 0;
        return false;
    }

    const Vec3 unitTo = toTarget * static_cast<float>(1.0 / dist);
    const double retreatSpeed = Dot(velH, unitTo);
    const double cosMove = retreatSpeed / speed;
    // Crossing sharply (>65 degrees, |cos| < 0.4226) or retreating fast (>95 u/s).
    const bool sharpCross = std::fabs(cosMove) < 0.4226 && speed > 160.0;
    const bool fastRetreat = retreatSpeed > 95.0;
    if (!sharpCross && !fastRetreat) {
        state.passHoldUntil = 0;
        return false;
    }

    const Vec3 predicted = {
        toTarget.x + velH.x * windupSeconds,
        0.0f,
        toTarget.z + velH.z * windupSeconds,
    };
    const double predictedDist = Length(predicted);
    const double effectiveReach = ctx.ownStrikeRange > 0.0f
        ? static_cast<double>(ctx.ownStrikeRange)
        : static_cast<double>(ctx.ownMeleeRange) * 0.55;
    if (predictedDist > effectiveReach * 1.10) {
        if (state.passHoldTarget != ctx.targetId || state.passHoldUntil == 0) {
            state.passHoldTarget = ctx.targetId;
            state.passHoldUntil = now + 360;
        }
        return true;
    }

    state.passHoldUntil = 0;
    return false;
}

struct ComboBreakDecision {
    bool abortCombo = false;
    bool rescueThreat = false;
    bool whiffedCombo = false;
};

// Evaluates mid-combo hit confirmation and third-party threat rescue-abort.
inline ComboBreakDecision EvaluateComboSafety(MeleeState& state,
                                              bool meleeSwinging,
                                              bool comboKnown,
                                              int comboIndex,
                                              std::uint32_t victimId,
                                              std::uint32_t contactTarget,
                                              std::uint64_t contactAt,
                                              bool thirdPartyThreat,
                                              int difficulty,
                                              std::uint64_t now) noexcept {
    ComboBreakDecision out{};
    if (!meleeSwinging) return out;

    if (thirdPartyThreat && difficulty >= 2) {
        out.abortCombo = true;
        out.rescueThreat = true;
        state.rescueUnhookUntil = now + 500;
        return out;
    }

    // If we are past the opener without a recent contact receipt on the victim,
    // abort the whiffed combo instead of locking ourselves in empty-air swings.
    if (comboKnown && comboIndex >= 1 && victimId != 0) {
        const bool confirmed = contactTarget == victimId && contactAt != 0 &&
                               now >= contactAt && now - contactAt <= 480;
        if (!confirmed) {
            out.abortCombo = true;
            out.whiffedCombo = true;
        }
    }
    return out;
}

}  // namespace battle_ai::tactics
