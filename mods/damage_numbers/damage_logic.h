#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <unordered_map>
#include <vector>

namespace sdgo::damage_numbers {

struct DamageConfig {
    int scalePercent = 100;     // [50, 200]
    int durationMs = 850;       // [300, 2500]
    bool showSelfDamage = true;
    bool showAllyDamage = false;
    bool showHealNumbers = false;
    int combineRapidMs = 0;     // [0, 300]
};

enum class PopupKind : uint8_t {
    EnemyNormal = 0,
    EnemyHeavy = 1,
    SelfDamage = 2,
    AllyDamage = 3,
    Heal = 4,
};

struct UnitSample {
    uint32_t objectId = 0;
    int32_t hp = 0;
    int32_t maxHp = 0;
    int32_t team = 0;
    int32_t hurtState = 0;
    bool alive = false;
    bool isLocal = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct DamagePopup {
    uint32_t targetId = 0;
    int32_t amount = 0;
    PopupKind kind = PopupKind::EnemyNormal;
    float worldX = 0.0f;
    float worldY = 0.0f;
    float worldZ = 0.0f;
    float jitterX = 0.0f;
    uint64_t createdMs = 0;
};

struct GlyphUv {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
};

inline GlyphUv DigitUv(int digit) noexcept {
    const int d = (digit < 0 || digit > 9) ? 0 : digit;
    // txrs\1535.txr (1024x1024): small crisp numerals laid out 1..9, 0.
    const int cell = (d + 9) % 10;
    return {
        static_cast<float>(cell * 48 + 8) / 1024.0f,
        146.0f / 1024.0f,
        static_cast<float>(cell * 48 + 34) / 1024.0f,
        171.0f / 1024.0f,
    };
}

inline bool ProjectWorldToScreen(float wx, float wy, float wz,
                                 const float view[16], const float proj[16],
                                 float vpX, float vpY, float vpW, float vpH,
                                 float& outSx, float& outSy) noexcept {
    if (!view || !proj || vpW <= 1.0f || vpH <= 1.0f) return false;
    if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) return false;

    const float vx = wx * view[0] + wy * view[4] + wz * view[8] + view[12];
    const float vy = wx * view[1] + wy * view[5] + wz * view[9] + view[13];
    const float vz = wx * view[2] + wy * view[6] + wz * view[10] + view[14];
    const float vw = wx * view[3] + wy * view[7] + wz * view[11] + view[15];

    const float cx = vx * proj[0] + vy * proj[4] + vz * proj[8] + vw * proj[12];
    const float cy = vx * proj[1] + vy * proj[5] + vz * proj[9] + vw * proj[13];
    const float cz = vx * proj[2] + vy * proj[6] + wz * 0.0f + vz * proj[10] + vw * proj[14];
    const float cw = vx * proj[3] + vy * proj[7] + vz * proj[11] + vw * proj[15];

    if (!std::isfinite(cw) || cw <= 0.001f) return false;
    const float ndcX = cx / cw;
    const float ndcY = cy / cw;
    const float ndcZ = cz / cw;
    if (ndcZ < 0.0f || ndcZ > 1.0f) return false;

    outSx = vpX + (ndcX * 0.5f + 0.5f) * vpW;
    outSy = vpY + (0.5f - ndcY * 0.5f) * vpH;
    return std::isfinite(outSx) && std::isfinite(outSy);
}

struct PopupVisual {
    float risePx = 0.0f;
    float scale = 1.0f;
    uint32_t argb = 0xFFFFFFFFu;
    uint32_t shadowArgb = 0xD0000000u;
};

inline PopupVisual EvaluatePopupVisual(const DamagePopup& p,
                                         uint64_t nowMs,
                                         const DamageConfig& cfg) noexcept {
    const uint64_t duration = static_cast<uint64_t>(std::clamp(cfg.durationMs, 300, 2500));
    const uint64_t age = nowMs >= p.createdMs ? (nowMs - p.createdMs) : 0;
    const float t = (std::min)(1.0f, static_cast<float>(age) / static_cast<float>(duration));

    float baseScale = static_cast<float>(std::clamp(cfg.scalePercent, 50, 200)) / 100.0f;
    if (p.kind == PopupKind::EnemyHeavy) {
        baseScale *= 1.28f;
    } else if (p.kind == PopupKind::AllyDamage || p.kind == PopupKind::Heal) {
        baseScale *= 0.92f;
    }

    // Brief impact pop-in during the first 120ms, settling to baseScale.
    const float punch = (age < 120)
        ? (1.0f + 0.35f * (1.0f - static_cast<float>(age) / 120.0f))
        : 1.0f;

    float alpha = 1.0f;
    if (t > 0.70f) {
        alpha = (std::max)(0.0f, (1.0f - t) / 0.30f);
    }
    const uint32_t aByte = static_cast<uint32_t>(std::lround(alpha * 255.0f)) & 0xFFu;
    const uint32_t sByte = static_cast<uint32_t>(std::lround(alpha * 208.0f)) & 0xFFu;

    uint32_t rgb = 0xFFFFFFu;
    switch (p.kind) {
    case PopupKind::EnemyNormal: rgb = 0xFFFFFFu; break;
    case PopupKind::EnemyHeavy:  rgb = 0xFFD447u; break;
    case PopupKind::SelfDamage:  rgb = 0xFF5C5Cu; break;
    case PopupKind::AllyDamage:  rgb = 0xFF9E64u; break;
    case PopupKind::Heal:        rgb = 0x5CE67Au; break;
    }

    PopupVisual vis{};
    vis.risePx = t * 44.0f;
    vis.scale = baseScale * punch;
    vis.argb = (aByte << 24) | rgb;
    vis.shadowArgb = (sByte << 24);
    return vis;
}

class DamageTracker {
public:
    static constexpr size_t kMaxActivePopups = 64;

    void Clear() {
        prev_.clear();
        popups_.clear();
        seq_ = 0;
    }

    const std::vector<DamagePopup>& Popups() const noexcept { return popups_; }

    size_t Update(const std::vector<UnitSample>& samples,
                  uint64_t nowMs,
                  const DamageConfig& cfg) {
        const uint64_t duration = static_cast<uint64_t>(std::clamp(cfg.durationMs, 300, 2500));
        popups_.erase(
            std::remove_if(popups_.begin(), popups_.end(),
                [nowMs, duration](const DamagePopup& p) {
                    return nowMs >= p.createdMs && (nowMs - p.createdMs) >= duration;
                }),
            popups_.end());

        int32_t localTeam = 0;
        for (const auto& s : samples) {
            if (s.isLocal) {
                localTeam = s.team;
                break;
            }
        }

        size_t emitted = 0;
        std::unordered_map<uint32_t, PrevState> nextPrev;
        nextPrev.reserve(samples.size());

        for (const auto& s : samples) {
            if (s.objectId == 0) continue;
            auto it = prev_.find(s.objectId);
            if (it != prev_.end()) {
                const PrevState& old = it->second;
                // Only emit when transitioning from a valid live pre-hit state, and guard
                // against respawn/form-swap maxHp re-initialization jumps. Allow hurtState==6
                // on the lethal frame when HP drops cleanly from >0 to 0.
                const bool lethalDrop = (old.alive && old.hp > 0 && s.hp == 0 && s.maxHp > 0 && s.maxHp == old.maxHp);
                const bool validPair = old.alive && old.hp > 0 && old.hurtState != 6 &&
                    (s.hurtState != 6 || lethalDrop) && s.maxHp > 0 && s.maxHp == old.maxHp;
                if (validPair && s.hp < old.hp) {
                    const int64_t diff64 = static_cast<int64_t>(old.hp) - static_cast<int64_t>(s.hp);
                    const int32_t dmg = static_cast<int32_t>(std::clamp<int64_t>(
                        diff64, 0, static_cast<int64_t>((std::numeric_limits<int32_t>::max)())));
                    if (dmg > 0 && diff64 <= static_cast<int64_t>(old.maxHp) * 2) {
                        PopupKind kind = PopupKind::EnemyNormal;
                        bool allowed = true;
                        if (s.isLocal) {
                            kind = PopupKind::SelfDamage;
                            allowed = cfg.showSelfDamage;
                        } else if (localTeam != 0 && localTeam != 5 && s.team == localTeam) {
                            kind = PopupKind::AllyDamage;
                            allowed = cfg.showAllyDamage;
                        } else if (dmg >= 2500 || static_cast<int64_t>(dmg) * 100 >= static_cast<int64_t>(s.maxHp) * 15) {
                            kind = PopupKind::EnemyHeavy;
                        }
                        if (allowed) {
                            EmitOrMerge(s, dmg, kind, nowMs, cfg);
                            ++emitted;
                        }
                    }
                } else if (cfg.showHealNumbers && validPair && s.alive && s.hp > old.hp) {
                    const int64_t heal64 = static_cast<int64_t>(s.hp) - static_cast<int64_t>(old.hp);
                    const int32_t heal = static_cast<int32_t>(std::clamp<int64_t>(
                        heal64, 0, static_cast<int64_t>((std::numeric_limits<int32_t>::max)())));
                    if (heal > 0 && heal64 < static_cast<int64_t>(s.maxHp)) {
                        EmitOrMerge(s, heal, PopupKind::Heal, nowMs, cfg);
                        ++emitted;
                    }
                }
            }
            nextPrev[s.objectId] = PrevState{s.hp, s.maxHp, s.hurtState, s.alive};
        }

        prev_.swap(nextPrev);
        return emitted;
    }

private:
    struct PrevState {
        int32_t hp = 0;
        int32_t maxHp = 0;
        int32_t hurtState = 0;
        bool alive = false;
    };

    void EmitOrMerge(const UnitSample& s,
                     int32_t amount,
                     PopupKind kind,
                     uint64_t nowMs,
                     const DamageConfig& cfg) {
        const uint64_t mergeWindow = static_cast<uint64_t>(std::clamp(cfg.combineRapidMs, 0, 300));
        if (mergeWindow > 0) {
            for (auto it = popups_.rbegin(); it != popups_.rend(); ++it) {
                if (it->targetId == s.objectId && it->kind == kind &&
                    nowMs >= it->createdMs && (nowMs - it->createdMs) <= mergeWindow) {
                    const int64_t merged = static_cast<int64_t>(it->amount) + static_cast<int64_t>(amount);
                    it->amount = static_cast<int32_t>(std::clamp<int64_t>(
                        merged, 1, static_cast<int64_t>((std::numeric_limits<int32_t>::max)())));
                    it->worldX = s.x;
                    it->worldY = s.y;
                    it->worldZ = s.z;
                    it->createdMs = nowMs;
                    return;
                }
            }
        }
        if (popups_.size() >= kMaxActivePopups) {
            popups_.erase(popups_.begin());
        }
        const int lane = static_cast<int>((seq_++) % 5) - 2; // [-2..+2]
        popups_.push_back(DamagePopup{
            s.objectId,
            amount,
            kind,
            s.x,
            s.y,
            s.z,
            static_cast<float>(lane) * 14.0f,
            nowMs,
        });
    }

    std::unordered_map<uint32_t, PrevState> prev_;
    std::vector<DamagePopup> popups_;
    uint32_t seq_ = 0;
};

} // namespace sdgo::damage_numbers
