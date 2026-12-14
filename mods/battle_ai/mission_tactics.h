#pragma once

#include <cstdint>

#include "combat_math.h"

namespace battle_ai::mission {

inline constexpr float kObjectiveTargetPriorityScale = 0.25f;

// Scales mission objective / destructible boss structure priority so PvP target logic
// does not recklessly tunnel scripted mission targets.
inline float TargetPriorityScale(bool isMissionObjectiveOrBoss) noexcept {
    return isMissionObjectiveOrBoss ? kObjectiveTargetPriorityScale : 1.0f;
}

// Computes V-formation regroup offsets behind the human leader when idle:
//   wingman 0 -> (-180, -200), wingman 1 -> (+180, -200), wingman 2 -> (0, -300).
inline Vec3 ComputeRegroupSlot(Vec3 humanPos, Vec3 humanForward, int wingmanIndex) noexcept {
    Vec3 fwd = Normalize({humanForward.x, 0.0f, humanForward.z});
    if (Length(fwd) <= 1e-4) {
        fwd = {0.0f, 0.0f, 1.0f};
    }
    const Vec3 right{fwd.z, 0.0f, -fwd.x};

    const int slot = ((wingmanIndex % 3) + 3) % 3;
    float lateral = 0.0f;
    float back = -200.0f;
    if (slot == 0) {
        lateral = -180.0f;
        back = -200.0f;
    } else if (slot == 1) {
        lateral = 180.0f;
        back = -200.0f;
    } else {
        lateral = 0.0f;
        back = -300.0f;
    }
    return {
        humanPos.x + right.x * lateral + fwd.x * back,
        humanPos.y,
        humanPos.z + right.z * lateral + fwd.z * back,
    };
}

}  // namespace battle_ai::mission
