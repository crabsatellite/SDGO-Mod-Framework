#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "combat_math.h"

namespace battle_ai::macro {

inline constexpr std::uint64_t kScoutTtlMs = 6000;
inline constexpr float kScoutMinSep = 450.0f;
inline constexpr std::uint64_t kStrideWindowMs = 1700;
inline constexpr std::uint64_t kStrideMinSpanMs = 1350;
inline constexpr std::uint64_t kStrideEscapeMs = 1000;
inline constexpr float kStrideMinPath = 150.0f;
inline constexpr float kStrideNetCap = 96.0f;
inline constexpr float kStrideNetRatio = 0.28f;
inline constexpr float kStrideEscapeDist = 240.0f;
inline constexpr std::uint64_t kVisitedTtlMs = 15000;
inline constexpr float kVisitedPenaltyRadius = 260.0f;
inline constexpr float kCorridorProbeDist = 320.0f;

class TeamScoutTable {
public:
    void Clear() noexcept {
        for (auto& slot : claims_) {
            slot = ClaimSlot{};
        }
    }

    void Claim(std::uint32_t botId, std::uint32_t team, Vec3 anchor, std::uint64_t nowMs) noexcept {
        if (botId == 0 || !Finite(anchor)) {
            return;
        }
        ClaimSlot* match = nullptr;
        ClaimSlot* freeSlot = nullptr;
        ClaimSlot* oldest = &claims_[0];
        for (auto& slot : claims_) {
            if (slot.active && slot.botId == botId) {
                match = &slot;
                break;
            }
            if (!slot.active || nowMs < slot.claimedAtMs || nowMs - slot.claimedAtMs > kScoutTtlMs) {
                if (!freeSlot) {
                    freeSlot = &slot;
                }
            } else if (slot.claimedAtMs < oldest->claimedAtMs) {
                oldest = &slot;
            }
        }
        ClaimSlot* dst = match ? match : (freeSlot ? freeSlot : oldest);
        dst->active = true;
        dst->botId = botId;
        dst->team = team;
        dst->anchor = anchor;
        dst->claimedAtMs = nowMs;
    }

    bool IsConflict(std::uint32_t selfId, std::uint32_t team, Vec3 candidate,
                    std::uint64_t nowMs) const noexcept {
        for (const auto& slot : claims_) {
            if (!slot.active || slot.botId == selfId || slot.team != team) {
                continue;
            }
            if (nowMs < slot.claimedAtMs || nowMs - slot.claimedAtMs > kScoutTtlMs) {
                continue;
            }
            const float dx = candidate.x - slot.anchor.x;
            const float dz = candidate.z - slot.anchor.z;
            if (dx * dx + dz * dz < kScoutMinSep * kScoutMinSep) {
                return true;
            }
        }
        return false;
    }

private:
    struct ClaimSlot {
        bool active = false;
        std::uint32_t botId = 0;
        std::uint32_t team = 0;
        Vec3 anchor{};
        std::uint64_t claimedAtMs = 0;
    };

    ClaimSlot claims_[16]{};
};

struct StrideEscapeResult {
    bool escaping = false;
    Vec3 escapePos{};
};

class StrideLoopDetector {
public:
    void Reset() noexcept {
        count_ = 0;
        cursor_ = 0;
        escapeUntilMs_ = 0;
        escapePos_ = {};
    }

    StrideEscapeResult Update(Vec3 pos, std::uint64_t nowMs, Vec3 forward) noexcept {
        StrideEscapeResult res{};
        if (!Finite(pos)) {
            return res;
        }
        if (nowMs < escapeUntilMs_) {
            res.escaping = true;
            res.escapePos = escapePos_;
            return res;
        }

        if (count_ > 0 && nowMs < samples_[(cursor_ + kCap - 1) % kCap].ms) {
            Reset();
        }
        samples_[cursor_] = {pos, nowMs};
        cursor_ = (cursor_ + 1) % kCap;
        if (count_ < kCap) {
            ++count_;
        }

        // Gather chronological samples inside kStrideWindowMs.
        std::array<Sample, kCap> window{};
        std::size_t n = 0;
        const std::size_t start = count_ < kCap ? 0 : cursor_;
        for (std::size_t i = 0; i < count_; ++i) {
            const Sample& s = samples_[(start + i) % kCap];
            if (nowMs >= s.ms && nowMs - s.ms <= kStrideWindowMs) {
                window[n++] = s;
            }
        }
        if (n < 3) {
            return res;
        }
        const std::uint64_t span = window[n - 1].ms - window[0].ms;
        if (span < kStrideMinSpanMs) {
            return res;
        }

        float totalPath = 0.0f;
        for (std::size_t i = 1; i < n; ++i) {
            const float dx = window[i].pos.x - window[i - 1].pos.x;
            const float dz = window[i].pos.z - window[i - 1].pos.z;
            totalPath += std::sqrt(dx * dx + dz * dz);
        }
        const float netDx = window[n - 1].pos.x - window[0].pos.x;
        const float netDz = window[n - 1].pos.z - window[0].pos.z;
        const float netDisp = std::sqrt(netDx * netDx + netDz * netDz);
        const float netLimit = (std::min)(kStrideNetCap, totalPath * kStrideNetRatio);

        if (totalPath > kStrideMinPath && netDisp < netLimit) {
            Vec3 right = Normalize({forward.z, 0.0f, -forward.x});
            if (Length(right) <= 1e-4) {
                right = {1.0f, 0.0f, 0.0f};
            }
            sideSign_ = -sideSign_;
            escapePos_ = pos + right * (kStrideEscapeDist * static_cast<float>(sideSign_));
            escapeUntilMs_ = nowMs + kStrideEscapeMs;
            res.escaping = true;
            res.escapePos = escapePos_;
        }
        return res;
    }

private:
    struct Sample {
        Vec3 pos{};
        std::uint64_t ms = 0;
    };
    static constexpr std::size_t kCap = 16;
    Sample samples_[kCap]{};
    std::size_t count_ = 0;
    std::size_t cursor_ = 0;
    std::uint64_t escapeUntilMs_ = 0;
    Vec3 escapePos_{};
    int sideSign_ = 1;
};

struct CorridorChoice {
    bool found = false;
    Vec3 point{};
    float score = 0.0f;
};

class SearchCorridor {
public:
    void Reset() noexcept {
        for (auto& v : visited_) {
            v = VisitedPoint{};
        }
        visitCursor_ = 0;
    }

    void MarkVisited(Vec3 p, std::uint64_t nowMs) noexcept {
        if (!Finite(p)) {
            return;
        }
        visited_[visitCursor_] = {true, p, nowMs};
        visitCursor_ = (visitCursor_ + 1) % kVisitedCap;
    }

    template <typename ClearFn>
    CorridorChoice PickExplorePoint(Vec3 selfPos, Vec3 selfForward, ClearFn&& corridorOk,
                                    std::uint64_t nowMs) const noexcept {
        CorridorChoice best{};
        constexpr float kTwoPi = 6.283185307f;
        Vec3 fwd = Normalize({selfForward.x, 0.0f, selfForward.z});
        if (Length(fwd) <= 1e-4) {
            fwd = {0.0f, 0.0f, 1.0f};
        }

        for (int i = 0; i < 12; ++i) {
            const float ang = (static_cast<float>(i) * kTwoPi) / 12.0f;
            const Vec3 dir{std::cos(ang), 0.0f, std::sin(ang)};
            const Vec3 cand{selfPos.x + dir.x * kCorridorProbeDist, selfPos.y,
                            selfPos.z + dir.z * kCorridorProbeDist};
            if (!corridorOk(selfPos, cand)) {
                continue;
            }

            float score = static_cast<float>(Dot(dir, fwd)) * 45.0f + 100.0f;
            for (const auto& vp : visited_) {
                if (!vp.active || nowMs < vp.ms || nowMs - vp.ms > kVisitedTtlMs) {
                    continue;
                }
                const float dx = cand.x - vp.pos.x;
                const float dz = cand.z - vp.pos.z;
                const float dist = std::sqrt(dx * dx + dz * dz);
                if (dist < kVisitedPenaltyRadius) {
                    score -= (kVisitedPenaltyRadius - dist) * 1.5f;
                }
            }
            if (!best.found || score > best.score) {
                best.found = true;
                best.point = cand;
                best.score = score;
            }
        }
        return best;
    }

private:
    struct VisitedPoint {
        bool active = false;
        Vec3 pos{};
        std::uint64_t ms = 0;
    };
    static constexpr std::size_t kVisitedCap = 6;
    VisitedPoint visited_[kVisitedCap]{};
    std::size_t visitCursor_ = 0;
};

// High-HP destroyable cover with a clear flank route should be bypassed rather than soaked.
inline bool ShouldFlankDestroyable(int hp, int maxHp, bool clearFlank) noexcept {
    if (!clearFlank || maxHp <= 0 || hp <= 0) {
        return false;
    }
    return hp > 600 || (hp * 100 > maxHp * 45);
}

}  // namespace battle_ai::macro
