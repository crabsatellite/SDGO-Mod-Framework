#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "combat_math.h"

namespace battle_ai::squad {

inline constexpr std::size_t kMaxBots = 16;
inline constexpr std::size_t kMaxEnemies = 16;
inline constexpr std::uint64_t kPruneMs = 600;
inline constexpr std::uint64_t kRecomputeCadenceMs = 250;
inline constexpr std::uint64_t kPursuitHysteresisMs = 4000;
inline constexpr std::uint64_t kCoverRecoveryMs = 2850;
inline constexpr float kIsolatedEnemySep = 700.0f;
inline constexpr float kTeammateRepulsionRadius = 260.0f;
inline constexpr float kPincerWingOrbitRad = 1.65f;
inline constexpr float kSupportOrbitRad = 1.25f;

enum class SquadRole : std::uint8_t {
    None,
    Rescue,
    PincerLead,
    PincerWing,
    Pursuer,
    Support,
};

struct BotSample {
    std::uint32_t id = 0;
    std::uint32_t team = 0;
    Vec3 pos{};
    Vec3 facing{};
    std::uint32_t targetId = 0;
    std::uint32_t threatId = 0;
    bool rescueUrgent = false;
    bool underMeleeAttack = false;
    bool canEngageDirectLos = false;
    bool hasReadyRanged = false;
    bool hasKnockdownWeapon = false;
    bool disabled = false;
    bool canBeAssigned = true;
    std::uint64_t lastSeenMs = 0;
};

struct SquadEnemy {
    std::uint32_t id = 0;
    std::uint32_t team = 0;
    Vec3 pos{};
    bool knockedDown = false;
    bool downedByAlly = false;
    std::uint64_t downedAtMs = 0;
    bool alive = true;
};

struct SquadAssignment {
    std::uint32_t botId = 0;
    SquadRole role = SquadRole::None;
    std::uint32_t assignedTargetId = 0;
    std::uint32_t protectAllyId = 0;
    float orbitAngleOffset = 0.0f;
    float sectorAngle = 0.0f;
    Vec3 repulsionOffset{};
    bool coverRecovery = false;
    std::uint32_t recoveryTargetId = 0;
};

class SquadCoordinator {
public:
    void Clear() noexcept {
        for (auto& slot : bots_) {
            slot = BotSlot{};
        }
        for (auto& state : teams_) {
            state = TeamState{};
        }
    }

    void ObserveBot(const BotSample& sample, std::uint64_t nowMs) noexcept {
        if (sample.id == 0) {
            return;
        }
        BotSlot* match = nullptr;
        BotSlot* freeSlot = nullptr;
        for (auto& slot : bots_) {
            if (slot.active && slot.sample.id == sample.id) {
                match = &slot;
                break;
            }
            if (!slot.active || nowMs < slot.sample.lastSeenMs || nowMs - slot.sample.lastSeenMs > kPruneMs) {
                if (!freeSlot) {
                    freeSlot = &slot;
                }
            }
        }
        if (sample.disabled) {
            if (match) {
                *match = BotSlot{};
            }
            return;
        }
        BotSlot* dst = match ? match : freeSlot;
        if (!dst) {
            return;
        }
        dst->active = true;
        dst->sample = sample;
        dst->sample.lastSeenMs = nowMs;
        if (!match) {
            dst->assignment = SquadAssignment{};
            dst->assignment.botId = sample.id;
        }
    }

    void Prune(std::uint64_t nowMs) noexcept {
        for (auto& slot : bots_) {
            if (slot.active && (nowMs < slot.sample.lastSeenMs || nowMs - slot.sample.lastSeenMs > kPruneMs)) {
                slot = BotSlot{};
            }
        }
    }

    void Recompute(std::uint32_t team, const SquadEnemy* enemies, std::size_t enemyCount,
                   std::uint64_t nowMs, bool force = false) noexcept {
        Prune(nowMs);
        TeamState& ts = TeamSlot(team);
        if (!force && ts.lastRecomputeMs != 0 && nowMs >= ts.lastRecomputeMs &&
            nowMs - ts.lastRecomputeMs < kRecomputeCadenceMs) {
            return;
        }
        ts.lastRecomputeMs = nowMs;

        // Gather active bots for this team sorted deterministically by bot ID.
        // Assignable bots receive roles/sector slots; non-assignable allies (humans) can still request Rescue.
        std::array<BotSlot*, kMaxBots> allTeammates{};
        std::size_t teammateCount = 0;
        std::array<BotSlot*, kMaxBots> teamBots{};
        std::size_t botCount = 0;
        for (auto& slot : bots_) {
            if (slot.active && slot.sample.team == team && !slot.sample.disabled) {
                allTeammates[teammateCount++] = &slot;
                if (slot.sample.canBeAssigned) {
                    teamBots[botCount++] = &slot;
                }
            }
        }
        if (botCount == 0) {
            return;
        }
        std::sort(teamBots.begin(), teamBots.begin() + botCount, [](const BotSlot* a, const BotSlot* b) {
            return a->sample.id < b->sample.id;
        });

        constexpr float kTwoPi = 6.283185307f;
        std::array<bool, kMaxBots> roleTaken{};
        for (std::size_t i = 0; i < botCount; ++i) {
            auto& asg = teamBots[i]->assignment;
            asg = SquadAssignment{};
            asg.botId = teamBots[i]->sample.id;
            asg.sectorAngle = (static_cast<float>(i) * kTwoPi) / static_cast<float>(botCount);
            asg.repulsionOffset = ComputeRepulsion(teamBots[i]->sample, teamBots, botCount);
        }

        // 1. Rescue peel: pick best healthy assignable helper per distressed teammate (bot or human).
        for (std::size_t i = 0; i < teammateCount; ++i) {
            const BotSample& distressed = allTeammates[i]->sample;
            if (!distressed.rescueUrgent && !distressed.underMeleeAttack) {
                continue;
            }
            const std::uint32_t threatId = distressed.threatId ? distressed.threatId : distressed.targetId;
            std::size_t bestIdx = kMaxBots;
            for (std::size_t j = 0; j < botCount; ++j) {
                if (teamBots[j]->sample.id == distressed.id || roleTaken[j]) {
                    continue;
                }
                const BotSample& cand = teamBots[j]->sample;
                if (cand.rescueUrgent || cand.underMeleeAttack) {
                    continue;
                }
                if (bestIdx == kMaxBots ||
                    BetterRescuer(cand, teamBots[bestIdx]->sample, distressed.pos)) {
                    bestIdx = j;
                }
            }
            if (bestIdx < botCount) {
                roleTaken[bestIdx] = true;
                auto& asg = teamBots[bestIdx]->assignment;
                asg.role = SquadRole::Rescue;
                asg.protectAllyId = distressed.id;
                asg.assignedTargetId = threatId;
            }
        }

        // 2. Pincer on an isolated live enemy (>700u from every other live enemy).
        std::size_t freeCount = 0;
        for (std::size_t i = 0; i < botCount; ++i) {
            if (!roleTaken[i]) {
                ++freeCount;
            }
        }
        if (freeCount >= 2 && enemies && enemyCount > 0) {
            const SquadEnemy* isolated = FindIsolatedEnemy(enemies, enemyCount, team);
            if (isolated) {
                std::size_t leadIdx = kMaxBots;
                std::size_t wingIdx = kMaxBots;
                float bestLeadDist = 1e30f;
                float bestWingDist = 1e30f;
                for (std::size_t i = 0; i < botCount; ++i) {
                    if (roleTaken[i]) {
                        continue;
                    }
                    const float d = static_cast<float>(Length(Horiz(teamBots[i]->sample.pos - isolated->pos)));
                    if (d < bestLeadDist) {
                        wingIdx = leadIdx;
                        bestWingDist = bestLeadDist;
                        leadIdx = i;
                        bestLeadDist = d;
                    } else if (d < bestWingDist) {
                        wingIdx = i;
                        bestWingDist = d;
                    }
                }
                if (leadIdx < botCount && wingIdx < botCount) {
                    roleTaken[leadIdx] = true;
                    roleTaken[wingIdx] = true;
                    auto& leadAsg = teamBots[leadIdx]->assignment;
                    leadAsg.role = SquadRole::PincerLead;
                    leadAsg.assignedTargetId = isolated->id;
                    leadAsg.orbitAngleOffset = 0.0f;

                    auto& wingAsg = teamBots[wingIdx]->assignment;
                    wingAsg.role = SquadRole::PincerWing;
                    wingAsg.assignedTargetId = isolated->id;
                    wingAsg.orbitAngleOffset = (wingIdx % 2 == 0) ? kPincerWingOrbitRad : -kPincerWingOrbitRad;
                }
            }
        }

        // 3. Pursuer + Support with 4000ms hysteresis.
        std::size_t pursuerIdx = kMaxBots;
        if (ts.pursuerBotId != 0 && nowMs >= ts.pursuerSinceMs &&
            nowMs - ts.pursuerSinceMs < kPursuitHysteresisMs) {
            for (std::size_t i = 0; i < botCount; ++i) {
                if (!roleTaken[i] && teamBots[i]->sample.id == ts.pursuerBotId) {
                    pursuerIdx = i;
                    break;
                }
            }
        }
        if (pursuerIdx == kMaxBots) {
            float bestDist = 1e30f;
            for (std::size_t i = 0; i < botCount; ++i) {
                if (roleTaken[i]) {
                    continue;
                }
                const float d = EnemyProximity(teamBots[i]->sample, enemies, enemyCount);
                if (pursuerIdx == kMaxBots || d < bestDist) {
                    pursuerIdx = i;
                    bestDist = d;
                }
            }
            if (pursuerIdx < botCount) {
                ts.pursuerBotId = teamBots[pursuerIdx]->sample.id;
                ts.pursuerSinceMs = nowMs;
            }
        }
        if (pursuerIdx < botCount) {
            roleTaken[pursuerIdx] = true;
            teamBots[pursuerIdx]->assignment.role = SquadRole::Pursuer;
            teamBots[pursuerIdx]->assignment.assignedTargetId = teamBots[pursuerIdx]->sample.targetId;
            int wingParity = 0;
            for (std::size_t i = 0; i < botCount; ++i) {
                if (roleTaken[i]) {
                    continue;
                }
                roleTaken[i] = true;
                auto& asg = teamBots[i]->assignment;
                asg.role = SquadRole::Support;
                asg.assignedTargetId = teamBots[i]->sample.targetId != 0
                                           ? teamBots[i]->sample.targetId
                                           : teamBots[pursuerIdx]->sample.targetId;
                asg.orbitAngleOffset = (wingParity % 2 == 0) ? kSupportOrbitRad : -kSupportOrbitRad;
                ++wingParity;
            }
        }

        // 4. Cover recovery (2850ms wakeup watch) on ally-knocked enemies.
        if (enemies && enemyCount > 0) {
            for (std::size_t e = 0; e < enemyCount; ++e) {
                const auto& enemy = enemies[e];
                if (!enemy.alive || !enemy.knockedDown || !enemy.downedByAlly) {
                    continue;
                }
                if (nowMs < enemy.downedAtMs || nowMs - enemy.downedAtMs > kCoverRecoveryMs) {
                    continue;
                }
                std::size_t bestBot = kMaxBots;
                float bestDist = 1e30f;
                for (std::size_t i = 0; i < botCount; ++i) {
                    auto& asg = teamBots[i]->assignment;
                    if (asg.role == SquadRole::Rescue || asg.coverRecovery) {
                        continue;
                    }
                    const float d = static_cast<float>(Length(Horiz(teamBots[i]->sample.pos - enemy.pos)));
                    if (bestBot == kMaxBots || d < bestDist) {
                        bestBot = i;
                        bestDist = d;
                    }
                }
                if (bestBot < botCount) {
                    teamBots[bestBot]->assignment.coverRecovery = true;
                    teamBots[bestBot]->assignment.recoveryTargetId = enemy.id;
                }
            }
        }
    }

    SquadAssignment AssignmentFor(std::uint32_t botId) const noexcept {
        for (const auto& slot : bots_) {
            if (slot.active && slot.sample.id == botId) {
                return slot.assignment;
            }
        }
        return SquadAssignment{};
    }

private:
    struct BotSlot {
        bool active = false;
        BotSample sample{};
        SquadAssignment assignment{};
    };

    struct TeamState {
        bool used = false;
        std::uint32_t team = 0;
        std::uint64_t lastRecomputeMs = 0;
        std::uint32_t pursuerBotId = 0;
        std::uint64_t pursuerSinceMs = 0;
    };

    static Vec3 Horiz(Vec3 v) noexcept { return {v.x, 0.0f, v.z}; }

    static bool BetterRescuer(const BotSample& a, const BotSample& b, Vec3 distressedPos) noexcept {
        const int aDirect = (a.canEngageDirectLos && a.hasReadyRanged) ? 1 : 0;
        const int bDirect = (b.canEngageDirectLos && b.hasReadyRanged) ? 1 : 0;
        if (aDirect != bDirect) {
            return aDirect > bDirect;
        }
        const int aKd = a.hasKnockdownWeapon ? 1 : 0;
        const int bKd = b.hasKnockdownWeapon ? 1 : 0;
        if (aKd != bKd) {
            return aKd > bKd;
        }
        return Length(Horiz(a.pos - distressedPos)) < Length(Horiz(b.pos - distressedPos));
    }

    static Vec3 ComputeRepulsion(const BotSample& self, const std::array<BotSlot*, kMaxBots>& teamBots,
                                 std::size_t botCount) noexcept {
        Vec3 total{};
        for (std::size_t i = 0; i < botCount; ++i) {
            const BotSample& other = teamBots[i]->sample;
            if (other.id == self.id) {
                continue;
            }
            const Vec3 delta = Horiz(self.pos - other.pos);
            const float dist = static_cast<float>(Length(delta));
            if (dist < 1e-3f || dist >= kTeammateRepulsionRadius) {
                continue;
            }
            const float weight = (kTeammateRepulsionRadius - dist) / kTeammateRepulsionRadius;
            total = total + Normalize(delta) * weight;
        }
        const float mag = static_cast<float>(Length(total));
        if (mag > 1.0f) {
            total = total * (1.0f / mag);
        }
        return total;
    }

    static const SquadEnemy* FindIsolatedEnemy(const SquadEnemy* enemies, std::size_t count,
                                                 std::uint32_t allyTeam) noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            const auto& cand = enemies[i];
            if (!cand.alive || cand.team == allyTeam) {
                continue;
            }
            bool isolated = true;
            for (std::size_t j = 0; j < count; ++j) {
                if (i == j || !enemies[j].alive || enemies[j].team == allyTeam) {
                    continue;
                }
                if (Length(Horiz(cand.pos - enemies[j].pos)) <= kIsolatedEnemySep) {
                    isolated = false;
                    break;
                }
            }
            if (isolated) {
                return &cand;
            }
        }
        return nullptr;
    }

    static float EnemyProximity(const BotSample& bot, const SquadEnemy* enemies,
                                std::size_t count) noexcept {
        if (!enemies || count == 0) {
            return 0.0f;
        }
        float best = 1e30f;
        for (std::size_t i = 0; i < count; ++i) {
            if (!enemies[i].alive || enemies[i].team == bot.team) {
                continue;
            }
            if (bot.targetId != 0 && enemies[i].id == bot.targetId) {
                return static_cast<float>(Length(Horiz(bot.pos - enemies[i].pos)));
            }
            const float d = static_cast<float>(Length(Horiz(bot.pos - enemies[i].pos)));
            if (d < best) {
                best = d;
            }
        }
        return best;
    }

    TeamState& TeamSlot(std::uint32_t team) noexcept {
        for (auto& ts : teams_) {
            if (ts.used && ts.team == team) {
                return ts;
            }
        }
        for (auto& ts : teams_) {
            if (!ts.used) {
                ts.used = true;
                ts.team = team;
                return ts;
            }
        }
        return teams_[0];
    }

    BotSlot bots_[kMaxBots]{};
    TeamState teams_[4]{};
};

}  // namespace battle_ai::squad
