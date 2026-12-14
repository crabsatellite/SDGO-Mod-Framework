#pragma once

#include <cmath>
#include <cstdint>

#include "combat_math.h"

namespace battle_ai::projectiles {

inline constexpr std::uint32_t kUnknownTeam = 0xFFFFFFFFu;
inline constexpr std::size_t kCapacity = 128;
inline constexpr std::uint64_t kTtlMs = 180;
inline constexpr float kMaxAheadDistance = 540.0f;
inline constexpr float kThreatTubeRadius = 75.0f;

struct ProjectileSample {
    std::uintptr_t key = 0;
    std::uint32_t ownerId = 0;
    std::uint32_t team = kUnknownTeam;
    Vec3 pos{};
    Vec3 vel{};
    bool expired = false;
};

struct IncomingProjectileThreat {
    bool threatening = false;
    float ahead = 0.0f;
    float missDistance = 0.0f;
    int dodgeRight = 0;  // +1 or -1 relative to selfForward right vector
    std::uint32_t shooterId = 0;
    Vec3 projectilePos{};
};

class Tracker {
public:
    void Clear() noexcept {
        for (auto& slot : slots_) {
            slot = Entry{};
        }
    }

    void Prune(std::uint64_t nowMs) noexcept {
        for (auto& slot : slots_) {
            if (!slot.active) {
                continue;
            }
            if (nowMs < slot.lastSeenMs || nowMs - slot.lastSeenMs > kTtlMs) {
                slot = Entry{};
            }
        }
    }

    void Observe(std::uintptr_t key, std::uint32_t ownerId, std::uint32_t team, Vec3 pos, bool expired,
                 std::uint64_t nowMs, Vec3 explicitVel = {}) noexcept {
        if (key == 0 || !Finite(pos)) {
            return;
        }
        Entry* match = nullptr;
        Entry* freeSlot = nullptr;
        Entry* oldest = &slots_[0];
        for (auto& slot : slots_) {
            if (slot.active && slot.key == key) {
                match = &slot;
                break;
            }
            if (!slot.active || nowMs < slot.lastSeenMs || nowMs - slot.lastSeenMs > kTtlMs) {
                if (!freeSlot) {
                    freeSlot = &slot;
                }
            } else if (slot.lastSeenMs < oldest->lastSeenMs) {
                oldest = &slot;
            }
        }

        if (expired) {
            if (match) {
                *match = Entry{};
            }
            return;
        }

        Entry* target = match ? match : (freeSlot ? freeSlot : oldest);
        Vec3 resolvedVel = explicitVel;
        if (Length(resolvedVel) <= 1.0f || !Finite(resolvedVel)) {
            resolvedVel = Vec3{};
            if (match && nowMs > match->lastSeenMs && nowMs - match->lastSeenMs <= kTtlMs) {
                const float dtSec = static_cast<float>(nowMs - match->lastSeenMs) * 0.001f;
                const Vec3 delta = pos - match->pos;
                if (dtSec > 1e-4f && Length(delta) > 1e-3f) {
                    const Vec3 candidate = delta * (1.0f / dtSec);
                    if (Finite(candidate) && Length(candidate) > 1.0f) {
                        resolvedVel = candidate;
                    }
                }
            } else if (match && Finite(match->vel) && Length(match->vel) > 1.0f) {
                resolvedVel = match->vel;
            }
        }

        target->active = true;
        target->key = key;
        target->ownerId = ownerId;
        target->team = team;
        target->pos = pos;
        target->vel = resolvedVel;
        target->lastSeenMs = nowMs;
    }

    void Observe(const ProjectileSample& sample, std::uint64_t nowMs) noexcept {
        Observe(sample.key, sample.ownerId, sample.team, sample.pos, sample.expired, nowMs, sample.vel);
    }

    IncomingProjectileThreat IncomingThreat(std::uint32_t selfId, std::uint32_t selfTeam, Vec3 selfTorsoPos,
                                            Vec3 selfForward, std::uint64_t nowMs) const noexcept {
        IncomingProjectileThreat best{};
        if (!Finite(selfTorsoPos)) {
            return best;
        }
        Vec3 right = Normalize({selfForward.z, 0.0f, -selfForward.x});
        const bool hasRight = Length(right) > 1e-4;

        for (const auto& slot : slots_) {
            if (!slot.active || nowMs < slot.lastSeenMs || nowMs - slot.lastSeenMs > kTtlMs) {
                continue;
            }
            if (slot.ownerId != 0 && slot.ownerId == selfId) {
                continue;
            }
            if (selfTeam != kUnknownTeam && slot.team != kUnknownTeam && slot.team == selfTeam) {
                continue;
            }
            if (!Finite(slot.pos) || !Finite(slot.vel) || Length(slot.vel) <= 1.0f) {
                continue;
            }

            const Vec3 dir = Normalize(slot.vel);
            const Vec3 rel = selfTorsoPos - slot.pos;
            const float ahead = static_cast<float>(Dot(rel, dir));
            if (ahead <= 0.0f || ahead >= kMaxAheadDistance) {
                continue;
            }

            const Vec3 closest = slot.pos + dir * ahead;
            const Vec3 perp = selfTorsoPos - closest;
            const float miss = static_cast<float>(Length(perp));
            if (miss >= kThreatTubeRadius) {
                continue;
            }

            if (best.threatening && ahead >= best.ahead) {
                continue;
            }

            Vec3 lateralAxis = hasRight ? right : Normalize({-dir.z, 0.0f, dir.x});
            if (Length(lateralAxis) <= 1e-4) {
                lateralAxis = {1.0f, 0.0f, 0.0f};
            }
            const double side = Dot(perp, lateralAxis);

            best.threatening = true;
            best.ahead = ahead;
            best.missDistance = miss;
            best.dodgeRight = side >= 0.0 ? 1 : -1;
            best.shooterId = slot.ownerId;
            best.projectilePos = slot.pos;
        }
        return best;
    }

    int ActiveCount(std::uint64_t nowMs) const noexcept {
        int count = 0;
        for (const auto& slot : slots_) {
            if (slot.active && nowMs >= slot.lastSeenMs && nowMs - slot.lastSeenMs <= kTtlMs) {
                ++count;
            }
        }
        return count;
    }

private:
    struct Entry {
        bool active = false;
        std::uintptr_t key = 0;
        std::uint32_t ownerId = 0;
        std::uint32_t team = kUnknownTeam;
        Vec3 pos{};
        Vec3 vel{};
        std::uint64_t lastSeenMs = 0;
    };

    Entry slots_[kCapacity]{};
};

}  // namespace battle_ai::projectiles
