#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

#include "combat_math.h"

namespace battle_ai::tactics {

struct TargetTrack {
    std::uint32_t id = 0;
    std::uint64_t generation = 0;
    Vec3 lastPos{};
    Vec3 velocity{};
    Vec3 prevHorizDir{};
    std::uint64_t lastSampleAt = 0;
    std::uint64_t steadySince = 0;
    std::uint64_t landedAt = 0;
    std::uint64_t landingOpeningUntil = 0;
    bool wasAirborne = false;
    bool initialized = false;

    // Periodic 180-degree strafe reversal detector (3 half-periods).
    std::uint64_t lastReversalAt = 0;
    float halfPeriods[3]{};
    std::uint8_t periodCount = 0;
    std::uint8_t periodCursor = 0;
    bool periodicStrafe = false;
    float avgHalfPeriod = 0.0f;
};

struct TargetObservationSample {
    std::uint32_t id = 0;
    std::uint64_t generation = 0;
    Vec3 pos{};
    bool grounded = true;
    float verticalVelocity = 0.0f;
    bool landingStagger = false;
};

inline Vec3 HorizontalVec(Vec3 v) noexcept {
    return {v.x, 0.0f, v.z};
}

class PilotReads {
public:
    TargetTrack& Observe(const TargetObservationSample& sample, std::uint64_t now) {
        auto& track = tracks_[sample.id];
        if (!track.initialized || track.id != sample.id ||
            (sample.generation != 0 && track.generation != sample.generation) ||
            now < track.lastSampleAt || now - track.lastSampleAt > 1200) {
            track = TargetTrack{};
            track.id = sample.id;
            track.generation = sample.generation;
            track.lastPos = sample.pos;
            track.lastSampleAt = now;
            track.steadySince = now;
            track.wasAirborne = !sample.grounded || sample.verticalVelocity > 40.0f ||
                                sample.verticalVelocity < -60.0f;
            track.initialized = true;
            if (sample.landingStagger) {
                track.landedAt = now;
                track.landingOpeningUntil = now + 450;
            }
            Prune(now);
            return track;
        }

        const bool airborneNow = !sample.grounded || sample.verticalVelocity > 40.0f ||
                                 sample.verticalVelocity < -60.0f;
        if (track.wasAirborne && sample.grounded && std::abs(sample.verticalVelocity) <= 45.0f) {
            track.landedAt = now;
            track.landingOpeningUntil = (std::max)(track.landingOpeningUntil, now + 650);
        }
        if (sample.landingStagger) {
            track.landedAt = now;
            track.landingOpeningUntil = (std::max)(track.landingOpeningUntil, now + 400);
        }
        track.wasAirborne = airborneNow;

        const std::uint64_t dtMs = now - track.lastSampleAt;
        if (dtMs >= 20) {
            const float invDt = 1000.0f / static_cast<float>(dtMs);
            Vec3 raw = (sample.pos - track.lastPos) * invDt;
            if (!Finite(raw) || Length(raw) >= 50000.0) {
                raw = Vec3{};
            }
            const Vec3 rawH = HorizontalVec(raw);
            const Vec3 prevH = HorizontalVec(track.velocity);
            const double rawLen = Length(rawH);
            const double prevLen = Length(prevH);

            // Turn-aware velocity: immediately reset smoothing on reversal so
            // aim never lags behind a strafing pilot.
            if (rawLen > 10.0 && prevLen > 10.0 && Dot(rawH, prevH) < 0.0) {
                track.velocity = raw;
                track.steadySince = now;
            } else if (prevLen <= 1.0) {
                track.velocity = raw;
            } else {
                track.velocity = raw * 0.55f + track.velocity * 0.45f;
            }

            // Detect sharp 180-degree strafe reversals to read rhythmic strafing.
            if (rawLen > 90.0) {
                const Vec3 unitDir = rawH * static_cast<float>(1.0 / rawLen);
                if (Length(track.prevHorizDir) > 0.5) {
                    const double alignment = Dot(unitDir, track.prevHorizDir);
                    if (alignment < -0.75) {
                        if (track.lastReversalAt != 0 && now > track.lastReversalAt) {
                            const float halfPeriod =
                                static_cast<float>(now - track.lastReversalAt) * 0.001f;
                            if (halfPeriod >= 0.18f && halfPeriod <= 1.20f) {
                                track.halfPeriods[track.periodCursor] = halfPeriod;
                                track.periodCursor = static_cast<std::uint8_t>((track.periodCursor + 1) % 3);
                                if (track.periodCount < 3) ++track.periodCount;
                                RecomputePeriodicity(track);
                            } else {
                                track.periodCount = 0;
                                track.periodicStrafe = false;
                            }
                        }
                        track.lastReversalAt = now;
                        track.prevHorizDir = unitDir;
                    } else if (alignment > 0.65) {
                        track.prevHorizDir = unitDir;
                    }
                } else {
                    track.prevHorizDir = unitDir;
                }
            } else if (track.lastReversalAt != 0 && now - track.lastReversalAt > 1500) {
                track.periodicStrafe = false;
                track.periodCount = 0;
            }

            track.lastPos = sample.pos;
            track.lastSampleAt = now;
        }
        return track;
    }

    const TargetTrack* Find(std::uint32_t id) const noexcept {
        auto it = tracks_.find(id);
        return it == tracks_.end() ? nullptr : &it->second;
    }

    bool HasLandingOpening(std::uint32_t id, std::uint64_t now) const noexcept {
        const auto* t = Find(id);
        return t != nullptr && now < t->landingOpeningUntil;
    }

    AimSolution PredictAim(std::uint32_t targetId,
                           Vec3 origin,
                           Vec3 targetPos,
                           Vec3 fallbackVelocity,
                           double projectileSpeed,
                           double maxLeadSeconds,
                           std::uint64_t now,
                           bool usePeriodicStrafeRead) const noexcept {
        const auto* track = Find(targetId);
        const Vec3 vel = (track && track->initialized && now >= track->lastSampleAt &&
                          now - track->lastSampleAt <= 1000)
                             ? track->velocity
                             : fallbackVelocity;
        AimSolution base = Aim(origin, targetPos, vel, projectileSpeed, maxLeadSeconds);
        if (!usePeriodicStrafeRead || !track || !track->periodicStrafe || !base.intercept ||
            base.seconds <= 0.05 || track->lastReversalAt == 0 || now < track->lastReversalAt) {
            return base;
        }

        const double elapsed = static_cast<double>(now - track->lastReversalAt) * 0.001;
        const double untilTurn = static_cast<double>(track->avgHalfPeriod) - elapsed;
        if (untilTurn > 0.02 && base.seconds > untilTurn) {
            // Reflect the post-turn portion back into the predicted reversal.
            const double effectiveHorizon = untilTurn - 0.55 * (base.seconds - untilTurn);
            Vec3 horizVel = HorizontalVec(vel);
            Vec3 adjusted = {
                targetPos.x + horizVel.x * static_cast<float>(effectiveHorizon),
                targetPos.y + vel.y * static_cast<float>(base.seconds),
                targetPos.z + horizVel.z * static_cast<float>(effectiveHorizon),
            };
            if (Finite(adjusted)) {
                Vec3 dir = Normalize(adjusted - origin);
                if (Finite(dir) && Length(dir) > 0.5) {
                    base.point = adjusted;
                    base.direction = dir;
                }
            }
        }
        return base;
    }

    void Clear() { tracks_.clear(); }

private:
    static void RecomputePeriodicity(TargetTrack& track) noexcept {
        if (track.periodCount < 3) {
            track.periodicStrafe = false;
            return;
        }
        float lo = track.halfPeriods[0];
        float hi = track.halfPeriods[0];
        float sum = 0.0f;
        for (int i = 0; i < 3; ++i) {
            lo = (std::min)(lo, track.halfPeriods[i]);
            hi = (std::max)(hi, track.halfPeriods[i]);
            sum += track.halfPeriods[i];
        }
        track.periodicStrafe = (hi - lo) < 0.14f;
        track.avgHalfPeriod = sum / 3.0f;
    }

    void Prune(std::uint64_t now) {
        if (tracks_.size() <= 512) return;
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            if (now >= it->second.lastSampleAt && now - it->second.lastSampleAt > 10000) {
                it = tracks_.erase(it);
            } else {
                ++it;
            }
        }
    }

    std::unordered_map<std::uint32_t, TargetTrack> tracks_;
};

// Detects an enemy in ranged firing/windup aiming tightly at us inside a
// dangerous close-to-mid distance so the bot triggers an immediate evade.
inline bool DetectCommittedShot(Vec3 selfPos,
                                Vec3 targetPos,
                                Vec3 targetForward,
                                bool targetRangedFiring,
                                std::uint32_t targetAttackState,
                                float maxRange = 760.0f) noexcept {
    const bool firing = targetRangedFiring || targetAttackState == 0x34;
    if (!firing) return false;
    const Vec3 delta = HorizontalVec(selfPos - targetPos);
    const double dist = Length(delta);
    if (!std::isfinite(dist) || dist < 10.0 || dist > static_cast<double>(maxRange)) return false;
    const Vec3 fwd = HorizontalVec(targetForward);
    const double fwdLen = Length(fwd);
    if (!std::isfinite(fwdLen) || fwdLen < 0.5) return false;
    const double cosAngle = Dot(delta, fwd) / (dist * fwdLen);
    return cosAngle > 0.993;
}

}  // namespace battle_ai::tactics
