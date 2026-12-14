#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "combat_math.h"
#include "unit_tactics.h"

namespace battle_ai::counter_rush {

struct CounterRushRequest {
    Vec3 selfPos{};
    Vec3 selfForward{};
    Vec3 threatPos{};
    float distance = 0.0f;
    float closingSpeed = 0.0f;
    bool threatHasMelee = false;

    bool hasAlly = false;
    Vec3 nearestAllyPos{};

    const Vec3* otherEnemies = nullptr;
    std::size_t otherEnemyCount = 0;

    const Vec3* allies = nullptr;
    std::size_t allyCount = 0;
};

struct CounterRushDecision {
    bool active = false;
    Vec3 retreatPos{};
    float score = 0.0f;
    float angleOffset = 0.0f;
};

struct AfterControlRequest {
    tactics::Archetype archetype = tactics::Archetype::Skirmisher;
    Vec3 selfPos{};
    Vec3 targetPos{};
    bool targetKnockedDown = false;
    std::uint64_t nowMs = 0;
    std::uint64_t activeUntilMs = 0;
};

struct AfterControlDecision {
    bool active = false;
    Vec3 peelPos{};
    std::uint64_t nextActiveUntilMs = 0;
};

namespace detail {

inline Vec3 RotateHoriz(Vec3 dir, float radians) noexcept {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return {dir.x * c - dir.z * s, 0.0f, dir.x * s + dir.z * c};
}

inline float PointToSegmentDist2D(Vec3 p, Vec3 a, Vec3 b) noexcept {
    const Vec3 ab{b.x - a.x, 0.0f, b.z - a.z};
    const Vec3 ap{p.x - a.x, 0.0f, p.z - a.z};
    const double abLen2 = Dot(ab, ab);
    if (abLen2 <= 1e-6) {
        return static_cast<float>(Length(ap));
    }
    const double t = (std::max)(0.0, (std::min)(1.0, Dot(ap, ab) / abLen2));
    const Vec3 proj{a.x + ab.x * static_cast<float>(t), 0.0f, a.z + ab.z * static_cast<float>(t)};
    return static_cast<float>(Length(Vec3{p.x - proj.x, 0.0f, p.z - proj.z}));
}

}  // namespace detail

template <typename FootingFn>
CounterRushDecision EvaluateCounterRush(const CounterRushRequest& req, FootingFn&& footOk) noexcept {
    CounterRushDecision decision{};
    const bool ttiTrigger = req.closingSpeed > 150.0f && req.distance > 0.0f &&
                            (req.distance / req.closingSpeed) < 1.6f;
    const bool meleeTrigger = req.threatHasMelee && req.distance < 360.0f;
    if (!ttiTrigger && !meleeTrigger) {
        return decision;
    }

    Vec3 away = Normalize({req.selfPos.x - req.threatPos.x, 0.0f, req.selfPos.z - req.threatPos.z});
    if (Length(away) <= 1e-4) {
        away = Normalize({-req.selfForward.x, 0.0f, -req.selfForward.z});
        if (Length(away) <= 1e-4) {
            away = {0.0f, 0.0f, 1.0f};
        }
    }

    constexpr std::array<float, 5> kAngles{0.0f, 0.60f, -0.60f, 1.15f, -1.15f};
    constexpr float kRetreatRadius = 240.0f;

    const float selfThreatDist = static_cast<float>(
        Length(Vec3{req.selfPos.x - req.threatPos.x, 0.0f, req.selfPos.z - req.threatPos.z}));
    const float selfAllyDist = req.hasAlly
                                   ? static_cast<float>(Length(Vec3{req.selfPos.x - req.nearestAllyPos.x, 0.0f,
                                                                    req.selfPos.z - req.nearestAllyPos.z}))
                                   : 0.0f;

    bool found = false;
    for (const float ang : kAngles) {
        const Vec3 dir = detail::RotateHoriz(away, ang);
        const Vec3 cand{req.selfPos.x + dir.x * kRetreatRadius, req.selfPos.y,
                        req.selfPos.z + dir.z * kRetreatRadius};
        if (!footOk(cand)) {
            continue;
        }

        const float candThreatDist = static_cast<float>(
            Length(Vec3{cand.x - req.threatPos.x, 0.0f, cand.z - req.threatPos.z}));
        const float distGain = candThreatDist - selfThreatDist;

        const float allyApproach = req.hasAlly
                                       ? (selfAllyDist -
                                          static_cast<float>(Length(Vec3{cand.x - req.nearestAllyPos.x, 0.0f,
                                                                         cand.z - req.nearestAllyPos.z})))
                                       : 0.0f;
        const bool clearAllyLane =
            req.hasAlly && detail::PointToSegmentDist2D(cand, req.nearestAllyPos, req.threatPos) >= 80.0f;

        float otherDanger = 0.0f;
        if (req.otherEnemies && req.otherEnemyCount > 0) {
            for (std::size_t i = 0; i < req.otherEnemyCount; ++i) {
                const float d = static_cast<float>(
                    Length(Vec3{cand.x - req.otherEnemies[i].x, 0.0f, cand.z - req.otherEnemies[i].z}));
                if (d < 360.0f) {
                    otherDanger += (360.0f - d) * 0.25f;
                }
            }
        }

        float allyCrowd = 0.0f;
        if (req.allies && req.allyCount > 0) {
            for (std::size_t i = 0; i < req.allyCount; ++i) {
                const float d = static_cast<float>(
                    Length(Vec3{cand.x - req.allies[i].x, 0.0f, cand.z - req.allies[i].z}));
                if (d < 220.0f) {
                    allyCrowd += (220.0f - d) * 0.25f;
                }
            }
        }

        const float score = distGain * 0.55f + allyApproach * 0.90f +
                            (clearAllyLane ? 60.0f : 0.0f) - otherDanger * 2.0f - allyCrowd * 2.0f;
        if (!found || score > decision.score) {
            found = true;
            decision.active = true;
            decision.retreatPos = cand;
            decision.score = score;
            decision.angleOffset = ang;
        }
    }
    return decision;
}

template <typename FootingFn>
AfterControlDecision EvaluateAfterControl(const AfterControlRequest& req, FootingFn&& footOk) noexcept {
    AfterControlDecision decision{};
    decision.nextActiveUntilMs = req.activeUntilMs;

    if (req.archetype != tactics::Archetype::Marksman &&
        req.archetype != tactics::Archetype::Skirmisher) {
        decision.nextActiveUntilMs = 0;
        return decision;
    }

    const Vec3 awayHoriz{req.selfPos.x - req.targetPos.x, 0.0f, req.selfPos.z - req.targetPos.z};
    const float dist = static_cast<float>(Length(awayHoriz));
    if (dist >= 540.0f) {
        decision.nextActiveUntilMs = 0;
        return decision;
    }

    constexpr std::uint64_t kAfterControlDurationMs = 1500;
    if (req.targetKnockedDown && dist >= 110.0f && dist <= 480.0f) {
        decision.nextActiveUntilMs = req.nowMs + kAfterControlDurationMs;
    }

    if (req.nowMs >= decision.nextActiveUntilMs || dist > 600.0f) {
        if (dist > 600.0f) {
            decision.nextActiveUntilMs = 0;
        }
        return decision;
    }

    Vec3 away = Normalize(awayHoriz);
    if (Length(away) <= 1e-4) {
        away = {1.0f, 0.0f, 0.0f};
    }

    constexpr std::array<float, 3> kDiagonalAngles{0.55f, -0.55f, 0.0f};
    constexpr float kPeelStep = 240.0f;
    float bestDist = -1.0f;
    for (const float ang : kDiagonalAngles) {
        const Vec3 dir = detail::RotateHoriz(away, ang);
        const Vec3 cand{req.selfPos.x + dir.x * kPeelStep, req.selfPos.y, req.selfPos.z + dir.z * kPeelStep};
        if (!footOk(cand)) {
            continue;
        }
        const float newDist = static_cast<float>(
            Length(Vec3{cand.x - req.targetPos.x, 0.0f, cand.z - req.targetPos.z}));
        if (newDist > bestDist) {
            bestDist = newDist;
            decision.active = true;
            decision.peelPos = cand;
        }
    }
    return decision;
}

}  // namespace battle_ai::counter_rush
