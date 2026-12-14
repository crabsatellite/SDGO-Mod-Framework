#pragma once

#include <algorithm>
#include <cstdint>

namespace battle_ai::tactics {

enum class BoostIntent : std::uint8_t {
    Idle,
    Side,
    Chase,
    Retreat,
    UrgentRetreat,
    Punish,
    JumpReserve,
};

struct BoostState {
    bool recovering = false;
    bool jumpReserved = false;
    std::uint64_t pulseEndAt = 0;
    std::uint64_t restUntil = 0;
    BoostIntent activeIntent = BoostIntent::Idle;
};

struct BoostDecision {
    bool useDash = false;
    bool allowJump = false;
    bool recovering = false;
};

struct BoostThresholds {
    float recoverEnter = 0.28f;
    float recoverExit = 0.85f;
    float urgentFloor = 0.14f;
    float jumpReserveFloor = 0.40f;
};

inline std::uint64_t BoostPulseMs(BoostIntent intent, int difficulty) noexcept {
    switch (intent) {
    case BoostIntent::Side:
        return difficulty >= 2 ? 260 : 220;
    case BoostIntent::Chase:
        return 520;
    case BoostIntent::Retreat:
        return 480;
    case BoostIntent::UrgentRetreat:
        return 600;
    case BoostIntent::Punish:
        return 300;
    case BoostIntent::JumpReserve:
    case BoostIntent::Idle:
    default:
        return 0;
    }
}

inline std::uint64_t BoostRestMs(BoostIntent intent, int difficulty) noexcept {
    switch (intent) {
    case BoostIntent::Side:
        return difficulty >= 2 ? 1200 : 1800;
    case BoostIntent::Chase:
        return difficulty >= 2 ? 1350 : 1650;
    case BoostIntent::Retreat:
        return 900;
    case BoostIntent::UrgentRetreat:
        return 400;
    case BoostIntent::Punish:
        return 1000;
    case BoostIntent::JumpReserve:
    case BoostIntent::Idle:
    default:
        return 0;
    }
}

// Hysteretic boost fuel manager backed by the real native boost gauge
// (ReadBoostFraction in [0, 1]). Replaces flat single-threshold reserve checks.
inline BoostDecision EvaluateBoost(BoostState& state,
                                   float boostFraction,
                                   bool grounded,
                                   BoostIntent intent,
                                   std::uint64_t now,
                                   int difficulty,
                                   float reserveFloor = 0.20f,
                                   bool needJumpFuel = false) noexcept {
    BoostDecision out{};
    const float clamped = (std::max)(0.0f, (std::min)(1.0f, boostFraction));
    const float enterRecover = (std::max)(0.28f, reserveFloor);
    const float exitRecover = (std::max)(0.85f, enterRecover + 0.15f);
    const float urgentFloor = (std::min)(0.14f, enterRecover * 0.65f);
    const float jumpFloor = (std::max)(0.40f, reserveFloor + 0.15f);

    if (clamped < enterRecover) {
        state.recovering = true;
    } else if (state.recovering && grounded && clamped >= exitRecover) {
        state.recovering = false;
    }
    state.jumpReserved = needJumpFuel && clamped < jumpFloor;

    out.recovering = state.recovering;
    out.allowJump = !state.recovering && clamped >= jumpFloor;

    if (intent == BoostIntent::Idle || intent == BoostIntent::JumpReserve) {
        if (now >= state.pulseEndAt) state.activeIntent = BoostIntent::Idle;
        return out;
    }

    const bool urgent = intent == BoostIntent::UrgentRetreat || intent == BoostIntent::Punish;
    if (clamped <= urgentFloor) {
        state.pulseEndAt = 0;
        state.activeIntent = BoostIntent::Idle;
        return out;
    }

    if (state.recovering && !urgent) {
        state.pulseEndAt = 0;
        state.activeIntent = BoostIntent::Idle;
        return out;
    }

    if (state.jumpReserved && !urgent) {
        return out;
    }

    // Continue an active pulse of matching or lower priority until it finishes.
    if (now < state.pulseEndAt && state.activeIntent != BoostIntent::Idle) {
        if (intent == BoostIntent::UrgentRetreat && state.activeIntent != BoostIntent::UrgentRetreat) {
            state.activeIntent = intent;
            state.pulseEndAt = now + BoostPulseMs(intent, difficulty);
            state.restUntil = state.pulseEndAt + BoostRestMs(intent, difficulty);
        }
        out.useDash = true;
        return out;
    }

    if (now < state.restUntil && intent != BoostIntent::UrgentRetreat) {
        return out;
    }

    const std::uint64_t duration = BoostPulseMs(intent, difficulty);
    if (duration == 0) return out;
    state.activeIntent = intent;
    state.pulseEndAt = now + duration;
    state.restUntil = state.pulseEndAt + BoostRestMs(intent, difficulty);
    out.useDash = true;
    return out;
}

inline void ResetBoostState(BoostState& state) noexcept {
    state = BoostState{};
}

}  // namespace battle_ai::tactics
