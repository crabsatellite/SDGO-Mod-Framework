#pragma once

#include <algorithm>
#include <cstdint>

#include "native_capabilities.h"
#include "unit_tactics.h"

namespace battle_ai::tactics {

struct FormSummary {
    bool anyAmmo = false;
    bool anyRanged = false;
    bool anyRangedAmmo = false;
    bool anyInRange = false;
    bool anyReady = false;
    bool hasFinisher = false;
    float maxRange = 0.0f;
    float maxMeleeRange = 0.0f;
    float bestRangedDps = 0.0f;
    float bestMeleeDps = 0.0f;
    float suitability = 0.0f;
    bool mobileTravelForm = false;
};

inline FormSummary EvaluateFormSuitability(const native::Capabilities& caps,
                                           float meleeDistance,
                                           float rangedDistance,
                                           bool meleeVisible,
                                           bool rangedVisible,
                                           bool attackable,
                                           bool damageProtected,
                                           const WeaponEvalContext& evalCtx) noexcept {
    FormSummary summary{};
    summary.mobileTravelForm = caps.dashLevel >= 70;
    float bestUtility = 0.0f;

    for (const auto& w : caps.weapons) {
        if (!IsOrdinaryWeapon(w)) continue;
        const bool isMelee = w.kind == native::WeaponKind::Melee;
        if (!isMelee) summary.anyRanged = true;
        if (!w.ammoReady) continue;

        summary.anyAmmo = true;
        summary.maxRange = (std::max)(summary.maxRange, w.range);
        if (isMelee) {
            summary.maxMeleeRange = (std::max)(summary.maxMeleeRange, w.range);
        } else {
            summary.anyRangedAmmo = true;
        }

        const float dist = isMelee ? meleeDistance : rangedDistance;
        const bool vis = isMelee ? meleeVisible : rangedVisible;
        const bool inRange = !damageProtected && attackable && vis && dist <= w.range;
        if (inRange) {
            summary.anyInRange = true;
            if (w.ready) {
                summary.anyReady = true;
                if (w.damage >= static_cast<float>(evalCtx.targetHp) && evalCtx.targetHp > 0) {
                    summary.hasFinisher = true;
                }
                const float cycle = w.cycleMs > 0.0f ? (std::max)(w.cycleMs, 50.0f) : 300.0f;
                const float dps = (std::max)(w.damage, 1.0f) * 1000.0f / cycle;
                if (isMelee) summary.bestMeleeDps = (std::max)(summary.bestMeleeDps, dps);
                else summary.bestRangedDps = (std::max)(summary.bestRangedDps, dps);
            }
        }

        WeaponEvalContext localCtx = evalCtx;
        localCtx.distance = dist;
        const auto scored = EvaluateWeaponUtility(w, localCtx, false);
        if (scored.score > 0.0f) {
            float normalized = scored.score / 2500.0f;
            if (inRange && w.ready) normalized += 1.0f;
            else if (inRange) normalized += 0.55f;
            bestUtility = (std::max)(bestUtility, normalized);
        }
    }

    // Continuous suitability combines weapon engagement utility, readiness,
    // ammo health, and MA/MS travel mobility advantage at long distance.
    float score = bestUtility;
    if (summary.anyReady) score += 0.40f;
    if (summary.anyAmmo) score += 0.25f;
    if (rangedDistance > 750.0f && summary.mobileTravelForm) {
        score += 0.45f;
    } else if (rangedDistance < 650.0f && !summary.mobileTravelForm && summary.maxMeleeRange > 0.0f) {
        score += 0.25f;
    }
    summary.suitability = score;
    return summary;
}

struct FormSwitchDecision {
    bool shouldTransform = false;
    const char* reason = "";
};

inline FormSwitchDecision DecideFormSwitch(const native::Capabilities& currentCaps,
                                           const native::Capabilities& otherCaps,
                                           float meleeDistance,
                                           float rangedDistance,
                                           bool meleeVisible,
                                           bool rangedVisible,
                                           bool attackable,
                                           bool damageProtected,
                                           const WeaponEvalContext& evalCtx,
                                           bool tacticalCooldownReady) noexcept {
    FormSwitchDecision out{};
    const auto cur = EvaluateFormSuitability(
        currentCaps, meleeDistance, rangedDistance, meleeVisible, rangedVisible,
        attackable, damageProtected, evalCtx);
    const auto nxt = EvaluateFormSuitability(
        otherCaps, meleeDistance, rangedDistance, meleeVisible, rangedVisible,
        attackable, damageProtected, evalCtx);

    if (cur.hasFinisher) return out;

    // 1. Hard necessity: current bank empty or unable to engage while parked bank can.
    if (!cur.anyAmmo && nxt.anyInRange) {
        out.shouldTransform = true;
        out.reason = "transform: current ammunition unavailable";
        return out;
    }
    if (!cur.anyInRange && nxt.anyInRange) {
        out.shouldTransform = true;
        out.reason = "transform: other native form fits engagement";
        return out;
    }
    // 2. Distant melee-only form switching to ranged form.
    if (!cur.anyRangedAmmo && cur.maxMeleeRange > 0.0f &&
        meleeDistance > cur.maxMeleeRange * 1.5f &&
        nxt.anyRangedAmmo && nxt.maxRange > cur.maxRange + 200.0f) {
        out.shouldTransform = true;
        out.reason = "transform: switch from distant melee form to ranged form";
        return out;
    }
    // 3. Close melee opportunity in parked form.
    if (nxt.maxMeleeRange > 0.0f && meleeDistance <= nxt.maxMeleeRange * 0.9f &&
        nxt.bestMeleeDps > cur.bestRangedDps * 1.5f && nxt.bestMeleeDps > cur.bestMeleeDps) {
        out.shouldTransform = true;
        out.reason = "transform: switch to stronger close-range melee form";
        return out;
    }

    if (!tacticalCooldownReady) return out;

    // 4. MA/MS travel distance hysteresis (>750u enter MA, <650u return to MS).
    const bool maDiff = otherCaps.dashLevel >= currentCaps.dashLevel + 10;
    const bool msDiff = currentCaps.dashLevel >= otherCaps.dashLevel + 10;
    if (maDiff && rangedDistance > 750.0f && !cur.anyInRange && nxt.anyAmmo) {
        out.shouldTransform = true;
        out.reason = "transform: enter high-mobility travel form (>750u)";
        return out;
    }
    if (msDiff && rangedDistance < 650.0f && nxt.anyInRange) {
        out.shouldTransform = true;
        out.reason = "transform: exit travel form for close combat (<650u)";
        return out;
    }

    // 5. General cooldown-aware suitability threshold (+0.30 hysteresis margin).
    if (nxt.anyInRange && nxt.suitability > cur.suitability + 0.30f) {
        out.shouldTransform = true;
        out.reason = "transform: parked form higher tactical suitability";
        return out;
    }

    return out;
}

}  // namespace battle_ai::tactics
