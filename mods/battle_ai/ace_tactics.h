#pragma once

#include <cstdint>

#include "ace_policy.h"

namespace battle_ai::ace {

enum class AcePersona : std::uint8_t {
    None,
    Counter,
    Crossfire,
    Flank,
    Intercept,
    Duelist,
    Sniper,
};

struct AceModifiers {
    AcePersona persona = AcePersona::None;
    float targetWeightScale = 1.0f;
    float flankBias = 0.0f;
    float counterBias = 0.0f;
    float rangedBias = 0.0f;
    float pursueBias = 0.0f;
    float orbitAngleBias = 0.0f;
};

inline bool HasAcePersonaFlag(std::uint32_t pilotId) noexcept {
    return (pilotId & kAcePilotBit) != 0;
}

inline AcePersona ResolvePersona(std::uint32_t pilotId) noexcept {
    if (!HasAcePersonaFlag(pilotId)) {
        return AcePersona::None;
    }
    const std::uint32_t rawId = pilotId & ~kAceMetadataMask;
    switch (rawId % 6u) {
        case 0:
            return AcePersona::Counter;
        case 1:
            return AcePersona::Crossfire;
        case 2:
            return AcePersona::Flank;
        case 3:
            return AcePersona::Intercept;
        case 4:
            return AcePersona::Duelist;
        case 5:
        default:
            return AcePersona::Sniper;
    }
}

// SDGO rock-paper-scissors triangle: 0=Rock, 1=Scissors, 2=Paper.
// Advantage (+1 mod 3) -> 1.08f; disadvantage -> 0.90f; neutral/unknown -> 1.00f.
inline float MatchupFactor(int ownAttr, int targetAttr) noexcept {
    if (ownAttr < 0 || ownAttr > 2 || targetAttr < 0 || targetAttr > 2 || ownAttr == targetAttr) {
        return 1.00f;
    }
    if ((ownAttr + 1) % 3 == targetAttr) {
        return 1.08f;
    }
    return 0.90f;
}

inline AceModifiers EvaluateAceModifiers(std::uint32_t pilotId, int ownAttr, int targetAttr) noexcept {
    AceModifiers mod{};
    mod.persona = ResolvePersona(pilotId);
    if (mod.persona == AcePersona::None) {
        return mod;
    }
    const float matchup = MatchupFactor(ownAttr, targetAttr);
    mod.targetWeightScale = matchup;
    switch (mod.persona) {
        case AcePersona::Counter:
            mod.counterBias = 0.25f;
            mod.flankBias = 0.08f;
            break;
        case AcePersona::Crossfire:
            mod.flankBias = 0.20f;
            mod.rangedBias = 0.12f;
            mod.orbitAngleBias = 0.45f;
            break;
        case AcePersona::Flank:
            mod.flankBias = 0.30f;
            mod.pursueBias = 0.15f;
            mod.orbitAngleBias = 0.70f;
            break;
        case AcePersona::Intercept:
            mod.pursueBias = 0.25f;
            mod.counterBias = 0.15f;
            break;
        case AcePersona::Duelist:
            mod.pursueBias = 0.20f;
            mod.counterBias = 0.20f;
            break;
        case AcePersona::Sniper:
            mod.rangedBias = 0.30f;
            mod.targetWeightScale *= 1.05f;
            break;
        case AcePersona::None:
        default:
            break;
    }
    return mod;
}

}  // namespace battle_ai::ace
