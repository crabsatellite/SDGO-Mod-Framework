#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "native_capabilities.h"

namespace battle_ai::tactics {

enum class Archetype : std::uint8_t {
    Marksman,
    Skirmisher,
    Brawler,
};

enum class CombatResponse : std::uint8_t {
    HoldRange,
    ReloadSpacing,
    DenyRush,
    ChaseRetreat,
    TrackAir,
};

struct UnitStyle {
    Archetype archetype = Archetype::Skirmisher;
    float preferred = 850.0f;
    float meleeEnter = 280.0f;
    float reactionMs = 150.0f;
    float dodgeCooldownMs = 1050.0f;
    float moveScale = 1.0f;
    float maxRangedReach = 0.0f;
    float maxMeleeReach = 0.0f;
    bool hasSniper = false;
    bool hasKnockdownRanged = false;
    bool hasMelee = false;
    bool hasRanged = false;
};

struct WeaponEvalContext {
    float distance = 0.0f;
    float closingSpeed = 0.0f;   // >0 target approaching self; <0 retreating
    float targetSpeed = 0.0f;
    int targetHp = 1000;
    bool targetAirborne = false;
    bool targetLandingOpening = false;
    bool targetHurt = false;
    bool targetAlliedCombo = false;
    bool threatActive = false;
    bool defenceMoving = false;
    bool rescueMode = false;
    int difficulty = 1;
    Archetype archetype = Archetype::Skirmisher;
};

inline bool IsOrdinaryWeapon(const native::Weapon& w) noexcept {
    return w.valid && w.ordinary && w.slot >= 0 && w.slot < 3 && w.attackStyle != 2 &&
           w.range > 0.0f;
}

inline bool IsUsableWeapon(const native::Weapon& w, bool activeRanged = false) noexcept {
    return IsOrdinaryWeapon(w) && (w.ammoReady || activeRanged);
}

inline float ClampFloat(float v, float lo, float hi) noexcept {
    return (std::max)(lo, (std::min)(hi, v));
}

inline UnitStyle ClassifyUnitStyle(const native::Capabilities& caps,
                                   bool legacyMeleeRoleHint = false) noexcept {
    UnitStyle style{};
    int meleeCount = 0;
    int rangedCount = 0;
    std::uint8_t maxMeleeCombo = 0;

    for (const auto& w : caps.weapons) {
        if (!IsOrdinaryWeapon(w)) continue;
        if (w.kind == native::WeaponKind::Melee) {
            ++meleeCount;
            style.hasMelee = true;
            style.maxMeleeReach = (std::max)(style.maxMeleeReach, w.range);
            if (w.comboMax > maxMeleeCombo) maxMeleeCombo = w.comboMax;
        } else {
            ++rangedCount;
            style.hasRanged = true;
            style.maxRangedReach = (std::max)(style.maxRangedReach, w.range);
            if (w.isSniper || (w.rangeType == 3 && !w.movingShot && w.range >= 3800.0f)) {
                style.hasSniper = true;
            }
            if (w.isKnockdown) style.hasKnockdownRanged = true;
        }
    }

    const bool knownAttr = caps.unitAttribute <= 2;
    if (meleeCount > 0 && rangedCount == 0) {
        style.archetype = Archetype::Brawler;
    } else if (style.hasSniper) {
        style.archetype = Archetype::Marksman;
    } else if (knownAttr) {
        if (caps.unitAttribute == 0 && meleeCount > 0) {
            style.archetype = Archetype::Brawler;
        } else if (caps.unitAttribute == 2 && style.maxRangedReach >= 2200.0f) {
            style.archetype = Archetype::Marksman;
        } else {
            style.archetype = Archetype::Skirmisher;
        }
    } else if (legacyMeleeRoleHint && meleeCount > 0) {
        style.archetype = Archetype::Brawler;
    } else if (rangedCount >= 2 && (meleeCount == 0 || (maxMeleeCombo > 0 && maxMeleeCombo < 3)) &&
               style.maxRangedReach >= 2400.0f) {
        style.archetype = Archetype::Marksman;
    } else {
        style.archetype = Archetype::Skirmisher;
    }

    const float speedNorm = ClampFloat(static_cast<float>(caps.dashLevel) / 60.0f, 0.75f, 1.25f);
    const float agilityNorm = ClampFloat(static_cast<float>(caps.agilityLevel) / 45.0f, 0.75f, 1.25f);
    style.moveScale = ClampFloat(0.55f * speedNorm + 0.45f * agilityNorm, 0.75f, 1.20f);

    switch (style.archetype) {
    case Archetype::Marksman:
        style.preferred = style.maxRangedReach > 0.0f
            ? ClampFloat(style.maxRangedReach * 0.56f, 950.0f, 2200.0f)
            : 1200.0f;
        style.meleeEnter = style.maxMeleeReach > 0.0f
            ? ClampFloat(style.maxMeleeReach * 0.42f, 150.0f, 320.0f)
            : 0.0f;
        style.reactionMs = 175.0f;
        style.dodgeCooldownMs = ClampFloat(1250.0f / agilityNorm, 900.0f, 1350.0f);
        break;
    case Archetype::Brawler:
        style.preferred = style.maxMeleeReach > 0.0f
            ? ClampFloat(style.maxMeleeReach * 0.72f, 260.0f, 560.0f)
            : 450.0f;
        style.meleeEnter = style.maxMeleeReach > 0.0f
            ? ClampFloat(style.maxMeleeReach * 0.94f, 300.0f, 760.0f)
            : 0.0f;
        style.reactionMs = 105.0f;
        style.dodgeCooldownMs = ClampFloat(920.0f / agilityNorm, 800.0f, 1150.0f);
        break;
    case Archetype::Skirmisher:
    default:
        style.preferred = style.maxRangedReach > 0.0f
            ? ClampFloat(style.maxRangedReach * 0.42f, 620.0f, 1300.0f)
            : 750.0f;
        style.meleeEnter = style.maxMeleeReach > 0.0f
            ? ClampFloat(style.maxMeleeReach * 0.65f, 210.0f, 480.0f)
            : 0.0f;
        style.reactionMs = 140.0f;
        style.dodgeCooldownMs = ClampFloat(1050.0f / agilityNorm, 820.0f, 1250.0f);
        break;
    }

    return style;
}

// Shrinks preferred engagement range when a marksman/skirmisher's long-range
// primary is reloading so the unit stays active with secondary guns instead of
// idling far back out of reach.
inline UnitStyle ReadyRangeStyle(const UnitStyle& base,
                                 const native::Capabilities& caps) noexcept {
    UnitStyle adjusted = base;
    if (base.archetype == Archetype::Brawler || base.maxRangedReach <= 0.0f) {
        return adjusted;
    }
    float readyReach = 0.0f;
    for (const auto& w : caps.weapons) {
        if (!IsOrdinaryWeapon(w) || w.kind == native::WeaponKind::Melee) continue;
        if (w.ammoReady && w.ready) {
            readyReach = (std::max)(readyReach, w.range);
        }
    }
    if (readyReach > 0.0f && readyReach < base.maxRangedReach * 0.80f) {
        const float dynamicPreferred = ClampFloat(readyReach * 0.72f, 460.0f, base.preferred);
        adjusted.preferred = (std::min)(base.preferred, dynamicPreferred);
    }
    return adjusted;
}

inline CombatResponse ComputeCombatResponse(const UnitStyle& style,
                                            bool anyRangedAmmoReady,
                                            float distance,
                                            float closingSpeed,
                                            bool targetAirborne,
                                            float heightDiff) noexcept {
    if (!anyRangedAmmoReady && style.archetype != Archetype::Brawler) {
        return CombatResponse::ReloadSpacing;
    }
    if (style.archetype != Archetype::Brawler && closingSpeed > 140.0f && distance <= 950.0f) {
        return CombatResponse::DenyRush;
    }
    if (closingSpeed < -140.0f && distance > style.preferred * 0.85f) {
        return CombatResponse::ChaseRetreat;
    }
    if (targetAirborne && heightDiff > 120.0f) {
        return CombatResponse::TrackAir;
    }
    return CombatResponse::HoldRange;
}

inline float EffectivePreferredDistance(const UnitStyle& style,
                                        CombatResponse response) noexcept {
    switch (response) {
    case CombatResponse::ReloadSpacing:
        return style.preferred + 180.0f;
    case CombatResponse::DenyRush:
        return style.preferred + 140.0f;
    case CombatResponse::ChaseRetreat:
        return (std::max)(260.0f, style.preferred * 0.72f);
    case CombatResponse::TrackAir:
    case CombatResponse::HoldRange:
    default:
        return style.preferred;
    }
}

struct WeaponScoreResult {
    float score = -1.0f;
    bool suppressedByAlliedCombo = false;
    bool antiRushPriority = false;
};

inline WeaponScoreResult EvaluateWeaponUtility(const native::Weapon& w,
                                               const WeaponEvalContext& ctx,
                                               bool activeRanged = false) noexcept {
    WeaponScoreResult out{};
    if (!IsUsableWeapon(w, activeRanged)) return out;

    const float cycle = w.cycleMs > 0.0f ? (std::max)(w.cycleMs, 50.0f) : 300.0f;
    float score = (std::max)(w.damage, 1.0f) * 1000.0f / cycle;

    const float distance = (std::max)(ctx.distance, 0.0f);
    if (distance > w.range) {
        score *= 0.15f * w.range / (std::max)(distance, 1.0f);
    }

    if (w.kind == native::WeaponKind::Melee) {
        score *= (distance <= w.range * 0.90f) ? 1.20f : 0.60f;
        if (ctx.targetLandingOpening && distance <= w.range) {
            score *= 1.35f;
        }
    } else {
        if (distance < w.range * 0.08f) score *= 0.60f;
    }

    if (ctx.threatActive && w.movingShot) {
        score *= 1.15f;
    }
    if (!w.ready) {
        score *= 0.85f;
    }

    const bool finisher = w.damage >= static_cast<float>(ctx.targetHp) && ctx.targetHp > 0;

    // Allied-combo respect: never fire a non-lethal knockdown shot at a target
    // currently being juggled in a teammate's melee combo.
    if (ctx.targetAlliedCombo && w.isKnockdown && !finisher) {
        out.suppressedByAlliedCombo = true;
        score *= 0.05f;
        out.score = score;
        return out;
    }

    // Anti-rush / squad rescue knockdown priority for ranged/backline units.
    const bool rushed = ctx.archetype != Archetype::Brawler &&
                        ctx.closingSpeed > 140.0f && distance <= 850.0f;
    if (w.isKnockdown && w.kind != native::WeaponKind::Melee && (rushed || ctx.rescueMode)) {
        out.antiRushPriority = true;
        score *= 2.40f;
    }

    // Sniper discipline: wait for landing opening, slow target, or long range;
    // on Hard, backliners preserve non-moving knockdown guns at mid-range
    // unless an opening or rush is present.
    if (w.isSniper) {
        if (ctx.targetLandingOpening || ctx.targetSpeed < 180.0f || distance >= 1100.0f) {
            score *= 1.65f;
        } else {
            score *= 0.60f;
        }
    } else if (ctx.difficulty >= 2 && ctx.archetype == Archetype::Marksman &&
               w.isKnockdown && !w.movingShot && !rushed && !ctx.rescueMode && !finisher &&
               distance > 480.0f && distance < 980.0f &&
               !ctx.targetLandingOpening && !ctx.targetHurt) {
        score *= 0.72f;
    }

    // Anti-air & anti-speed bonus for homing missiles and funnels.
    if ((w.isHoming || w.isFunnel) && (ctx.targetAirborne || ctx.targetSpeed > 250.0f)) {
        score *= 1.55f;
    }

    if (finisher && distance <= w.range && w.ready) {
        score *= 1.35f;
    }

    out.score = score;
    return out;
}

}  // namespace battle_ai::tactics
