#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "combat_math.h"

namespace battle_ai::aerial {

inline constexpr std::uint64_t kPerchWatchMs = 6000;
inline constexpr std::uint64_t kSnagWindowMs = 450;
inline constexpr std::uint64_t kBypassMs = 650;
inline constexpr std::uint64_t kFailedDeckTtlMs = 30000;
inline constexpr std::uint64_t kSwordReplyMs = 1900;
inline constexpr float kPerchHeightMin = 30.0f;
inline constexpr float kPerchHeightMax = 240.0f;
inline constexpr float kHighEnemyDeltaY = 120.0f;
inline constexpr float kLipClearanceY = 65.0f;
inline constexpr float kSnagMinProgress = 24.0f;
inline constexpr float kExtraLiftOnSnag = 190.0f;
inline constexpr float kFailedDeckRadius = 180.0f;
inline constexpr float kUnsafeDropY = 120.0f;
inline constexpr float kDiveSwordVy = -95.0f;
inline constexpr float kDiveSwordEvadeDist = 230.0f;

struct AerialGeometry {
    bool (*ground)(void* ctx, Vec3 desired, float ceiling, float* floorY, bool* grounded) = nullptr;
    bool (*clearBody)(void* ctx, Vec3 from, Vec3 to, bool hazardsOnly) = nullptr;
    bool (*lineClear)(void* ctx, Vec3 from, Vec3 to) = nullptr;
    void* ctx = nullptr;

    bool Ground(Vec3 desired, float ceiling, float& floorY, bool& grounded) const noexcept {
        if (!ground) {
            floorY = desired.y;
            grounded = true;
            return true;
        }
        return ground(ctx, desired, ceiling, &floorY, &grounded);
    }

    bool ClearBody(Vec3 from, Vec3 to, bool hazardsOnly = false) const noexcept {
        return !clearBody || clearBody(ctx, from, to, hazardsOnly);
    }

    bool LineClear(Vec3 from, Vec3 to) const noexcept {
        return !lineClear || lineClear(ctx, from, to);
    }
};

struct PerchCandidate {
    bool found = false;
    Vec3 pos{};
    float heightGain = 0.0f;
    float score = 0.0f;
};

struct FailedDeck {
    bool active = false;
    Vec3 pos{};
    std::uint64_t untilMs = 0;
};

struct FlightState {
    bool active = false;
    Vec3 landing{};
    Vec3 lastCheckPos{};
    std::uint64_t lastProgressAtMs = 0;
    float extraLift = 0.0f;
    int bypassSign = 1;
    std::uint64_t bypassUntilMs = 0;
    std::uint8_t scanBearingIdx = 0;
    FailedDeck failedDecks[8]{};

    std::uint32_t highEnemyId = 0;
    std::uint64_t highEnemyUndamagedSinceMs = 0;
    int highEnemyLastHp = 0;

    std::uint64_t swordReplyUntilMs = 0;
    Vec3 swordEvadeTarget{};
};

struct FlightCommand {
    bool active = false;
    bool abortToFailed = false;
    Vec3 moveGoal{};
    float jumpSeconds = 0.0f;
    bool dash = false;
};

inline bool IsFailedDeck(const FlightState& state, Vec3 p, std::uint64_t nowMs) noexcept {
    for (const auto& deck : state.failedDecks) {
        if (!deck.active || nowMs >= deck.untilMs) {
            continue;
        }
        const float dx = p.x - deck.pos.x;
        const float dz = p.z - deck.pos.z;
        if (dx * dx + dz * dz <= kFailedDeckRadius * kFailedDeckRadius) {
            return true;
        }
    }
    return false;
}

inline void RecordFailedDeck(FlightState& state, Vec3 p, std::uint64_t nowMs) noexcept {
    FailedDeck* slot = nullptr;
    for (auto& deck : state.failedDecks) {
        if (!deck.active || nowMs >= deck.untilMs) {
            slot = &deck;
            break;
        }
    }
    if (!slot) {
        slot = &state.failedDecks[0];
        for (auto& deck : state.failedDecks) {
            if (deck.untilMs < slot->untilMs) {
                slot = &deck;
            }
        }
    }
    slot->active = true;
    slot->pos = p;
    slot->untilMs = nowMs + kFailedDeckTtlMs;
}

// Amortizes 8 compass bearings at 1 bearing per call so steady-state scans stay cheap.
inline PerchCandidate ScanTacticalPerch(FlightState& state, Vec3 selfPos, Vec3 enemyPos, bool hasEnemy,
                                        const AerialGeometry& geom, std::uint64_t nowMs,
                                        float searchRadius = 260.0f) noexcept {
    PerchCandidate best{};
    constexpr float kTwoPi = 6.283185307f;
    const std::uint8_t bearing = state.scanBearingIdx & 7u;
    state.scanBearingIdx = static_cast<std::uint8_t>((bearing + 1u) & 7u);

    const float angle = (static_cast<float>(bearing) * kTwoPi) / 8.0f;
    const float cosA = std::cos(angle);
    const float sinA = std::sin(angle);
    const std::array<float, 2> radii{searchRadius * 0.65f, searchRadius};

    for (const float r : radii) {
        const Vec3 probe{selfPos.x + cosA * r, selfPos.y, selfPos.z + sinA * r};
        if (IsFailedDeck(state, probe, nowMs)) {
            continue;
        }
        float floorY = 0.0f;
        bool grounded = false;
        if (!geom.Ground(probe, selfPos.y + 320.0f, floorY, grounded) || !grounded) {
            continue;
        }
        const float gain = floorY - selfPos.y;
        if (gain < kPerchHeightMin || gain > kPerchHeightMax) {
            continue;
        }
        const Vec3 landing{probe.x, floorY, probe.z};
        if (IsFailedDeck(state, landing, nowMs)) {
            continue;
        }
        if (hasEnemy &&
            !geom.LineClear({landing.x, floorY + 75.0f, landing.z},
                            {enemyPos.x, enemyPos.y + 75.0f, enemyPos.z})) {
            continue;
        }
        const float horizDist = r;
        const float score = gain + (hasEnemy ? 80.0f : 0.0f) - horizDist * 0.1f;
        if (!best.found || score > best.score) {
            best.found = true;
            best.pos = landing;
            best.heightGain = gain;
            best.score = score;
        }
    }
    return best;
}

// Tracks an elevated enemy undefeated/undamaged for >=6000ms and requests a legal climb/step-out.
inline PerchCandidate UpdatePerchWatch(FlightState& state, std::uint32_t enemyId, Vec3 selfPos,
                                       Vec3 enemyPos, int enemyHp, const AerialGeometry& geom,
                                       std::uint64_t nowMs, bool& wantsBreakout) noexcept {
    wantsBreakout = false;
    if (enemyId == 0 || (enemyPos.y - selfPos.y) < kHighEnemyDeltaY) {
        state.highEnemyId = 0;
        state.highEnemyUndamagedSinceMs = 0;
        state.highEnemyLastHp = 0;
        return PerchCandidate{};
    }

    if (state.highEnemyId != enemyId || enemyHp < state.highEnemyLastHp) {
        state.highEnemyId = enemyId;
        state.highEnemyLastHp = enemyHp;
        state.highEnemyUndamagedSinceMs = nowMs;
        return PerchCandidate{};
    }
    state.highEnemyLastHp = enemyHp;

    if (nowMs < state.highEnemyUndamagedSinceMs ||
        nowMs - state.highEnemyUndamagedSinceMs < kPerchWatchMs) {
        return PerchCandidate{};
    }

    wantsBreakout = true;
    PerchCandidate best{};
    const std::uint8_t savedIdx = state.scanBearingIdx;
    for (int i = 0; i < 8; ++i) {
        PerchCandidate c = ScanTacticalPerch(state, selfPos, enemyPos, true, geom, nowMs, 300.0f);
        if (c.found && (!best.found || c.score > best.score)) {
            best = c;
        }
    }
    state.scanBearingIdx = savedIdx;
    return best;
}

// Drives legal native climb onto an elevated landing spot with lip-wait clearance and snag detection.
inline FlightCommand StepFlight(FlightState& state, Vec3 selfPos, Vec3 landing, bool /*selfGrounded*/,
                                float verticalVel, const AerialGeometry& /*geom*/,
                                std::uint64_t nowMs) noexcept {
    FlightCommand cmd{};
    if (!Finite(selfPos) || !Finite(landing) || IsFailedDeck(state, landing, nowMs)) {
        state.active = false;
        cmd.abortToFailed = true;
        return cmd;
    }

    if (!state.active ||
        Length(Vec3{state.landing.x - landing.x, 0.0f, state.landing.z - landing.z}) > 80.0f) {
        state.active = true;
        state.landing = landing;
        state.lastCheckPos = selfPos;
        state.lastProgressAtMs = nowMs;
        state.extraLift = 0.0f;
        state.bypassUntilMs = 0;
    }

    if (nowMs > state.lastProgressAtMs && nowMs - state.lastProgressAtMs >= kSnagWindowMs) {
        const float progress = static_cast<float>(Length(selfPos - state.lastCheckPos));
        state.lastCheckPos = selfPos;
        state.lastProgressAtMs = nowMs;
        if (progress < kSnagMinProgress && selfPos.y < landing.y - 10.0f) {
            if (state.extraLift < kExtraLiftOnSnag) {
                state.extraLift = kExtraLiftOnSnag;
                state.bypassSign = -state.bypassSign;
                state.bypassUntilMs = nowMs + kBypassMs;
            } else {
                RecordFailedDeck(state, landing, nowMs);
                state.active = false;
                cmd.abortToFailed = true;
                return cmd;
            }
        }
    }

    const Vec3 horizToLanding{landing.x - selfPos.x, 0.0f, landing.z - selfPos.z};
    const float horizDist = static_cast<float>(Length(horizToLanding));
    const Vec3 dir = Length(horizToLanding) > 1e-4 ? Normalize(horizToLanding) : Vec3{1.0f, 0.0f, 0.0f};

    cmd.active = true;
    const float requiredLipY = landing.y + kLipClearanceY + state.extraLift * 0.25f;

    if (nowMs < state.bypassUntilMs) {
        const Vec3 perp{-dir.z * static_cast<float>(state.bypassSign), 0.0f,
                        dir.x * static_cast<float>(state.bypassSign)};
        cmd.moveGoal = {selfPos.x + perp.x * 200.0f, landing.y, selfPos.z + perp.z * 200.0f};
        cmd.jumpSeconds = 0.28f;
        cmd.dash = false;
        return cmd;
    }

    if (selfPos.y < requiredLipY) {
        // Lip-wait: climb cleanly before pushing horizontally across the ledge edge.
        if (horizDist < 150.0f) {
            cmd.moveGoal = {selfPos.x - dir.x * 80.0f, landing.y, selfPos.z - dir.z * 80.0f};
        } else {
            cmd.moveGoal = landing;
        }
        cmd.jumpSeconds = state.extraLift > 0.0f ? 0.32f : 0.24f;
        cmd.dash = false;
        return cmd;
    }

    cmd.moveGoal = landing;
    cmd.jumpSeconds = verticalVel < -20.0f ? 0.14f : 0.0f;
    cmd.dash = horizDist > 90.0f;
    return cmd;
}

// Guards against stepping off a sheer drop (>120u) unless an escape exit or step-back climbs safely.
inline bool SafeDescent(Vec3 selfPos, Vec3 desiredTarget, const AerialGeometry& geom) noexcept {
    float targetFloorY = 0.0f;
    bool targetGrounded = false;
    if (!geom.Ground(desiredTarget, selfPos.y + 120.0f, targetFloorY, targetGrounded)) {
        return false;
    }
    if (!targetGrounded) {
        return false;
    }
    if (selfPos.y - targetFloorY <= kUnsafeDropY) {
        return true;
    }

    const Vec3 dir = Normalize({desiredTarget.x - selfPos.x, 0.0f, desiredTarget.z - selfPos.z});
    const Vec3 perp = Length(dir) > 1e-4 ? Vec3{-dir.z, 0.0f, dir.x} : Vec3{1.0f, 0.0f, 0.0f};
    const std::array<Vec3, 3> exits{
        Vec3{desiredTarget.x + perp.x * 200.0f, desiredTarget.y, desiredTarget.z + perp.z * 200.0f},
        Vec3{desiredTarget.x - perp.x * 200.0f, desiredTarget.y, desiredTarget.z - perp.z * 200.0f},
        Vec3{desiredTarget.x - dir.x * 180.0f, desiredTarget.y, desiredTarget.z - dir.z * 180.0f},
    };
    int validExits = 0;
    for (const Vec3& exitPt : exits) {
        float fy = 0.0f;
        bool fg = false;
        if (geom.Ground(exitPt, selfPos.y + 120.0f, fy, fg) && fg &&
            (selfPos.y - fy) <= kUnsafeDropY && (fy - targetFloorY) <= kPerchHeightMax &&
            geom.ClearBody({desiredTarget.x, targetFloorY + 60.0f, desiredTarget.z},
                           {exitPt.x, fy + 60.0f, exitPt.z}, true)) {
            ++validExits;
        }
    }
    return validExits >= 2;
}

struct DivingSwordDecision {
    bool evadeActive = false;
    bool swordReplyActive = false;
    Vec3 evadePos{};
};

inline DivingSwordDecision EvaluateDivingSword(FlightState& state, Vec3 selfPos, Vec3 selfForward,
                                               Vec3 enemyPos, bool enemyGrounded, float enemyVy,
                                               bool enemyHasMelee, const AerialGeometry& geom,
                                               std::uint64_t nowMs) noexcept {
    DivingSwordDecision out{};
    const float horizDist = static_cast<float>(
        Length(Vec3{enemyPos.x - selfPos.x, 0.0f, enemyPos.z - selfPos.z}));
    if (!enemyGrounded && enemyVy < kDiveSwordVy && enemyHasMelee && horizDist < 650.0f &&
        enemyPos.y > selfPos.y + 30.0f) {
        state.swordReplyUntilMs = nowMs + kSwordReplyMs;
        Vec3 right = Normalize({selfForward.z, 0.0f, -selfForward.x});
        if (Length(right) <= 1e-4) {
            right = {1.0f, 0.0f, 0.0f};
        }
        const Vec3 candA = selfPos + right * kDiveSwordEvadeDist;
        const Vec3 candB = selfPos - right * kDiveSwordEvadeDist;
        float fyA = 0.0f;
        float fyB = 0.0f;
        bool gA = false;
        bool gB = false;
        const bool okA = geom.Ground(candA, selfPos.y + 140.0f, fyA, gA) && gA &&
                         std::abs(fyA - selfPos.y) <= kUnsafeDropY;
        const bool okB = geom.Ground(candB, selfPos.y + 140.0f, fyB, gB) && gB &&
                         std::abs(fyB - selfPos.y) <= kUnsafeDropY;
        if (okA || okB) {
            state.swordEvadeTarget = okA ? candA : candB;
            out.evadeActive = true;
            out.evadePos = state.swordEvadeTarget;
        } else {
            out.evadeActive = true;
            out.evadePos = candA;
        }
    }
    out.swordReplyActive = nowMs < state.swordReplyUntilMs;
    return out;
}

}  // namespace battle_ai::aerial
