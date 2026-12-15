#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace sdgo::motion_echo {

struct EchoConfig {
    int maxGhostsPerUnit = 5;   // [1, 10]
    int lifetimeMs = 280;       // [100, 800]
    int intervalMs = 45;        // [16, 200]
    int opacityPercent = 55;    // [15, 95]
    bool enableTransAm = true;
    bool enableMepe = true;
    bool enableHyperMode = true;
    bool enableWingsOfLight = true;
    bool enableLocalStealth = true;
};

enum class EchoCategory : uint8_t {
    None = 0,
    TransAm = 1,
    Mepe = 2,
    HyperMode = 3,
    WingsOfLight = 4,
    LocalStealth = 5,
};

struct EchoStyle {
    EchoCategory category = EchoCategory::None;
    uint32_t rgb = 0;
    bool additive = false;
    float baseAlphaScale = 1.0f;
};

struct UnitEchoInput {
    uint32_t unitId = 0;
    bool alternateForm = false;
    bool isLocal = false;
    bool alive = false;
    uint32_t activeSkillIds[2]{};
};

struct UnitTrailState {
    uint64_t lastCaptureMs = 0;
    float lastX = 0.0f;
    float lastY = 0.0f;
    float lastZ = 0.0f;
    bool hasPosition = false;
};

inline bool ContainsU32(const uint32_t* values, size_t count, uint32_t needle) noexcept {
    if (needle == 0) return false;
    for (size_t i = 0; i < count; ++i) {
        if (values[i] == needle) return true;
    }
    return false;
}

inline bool HasAnyActiveSkill(const UnitEchoInput& input,
                              const uint32_t* skillSet,
                              size_t count) noexcept {
    for (uint32_t id : input.activeSkillIds) {
        if (id != 0 && ContainsU32(skillSet, count, id)) return true;
    }
    return false;
}

inline bool HasUnitSkillPair(const UnitEchoInput& input,
                             const std::pair<uint32_t, uint32_t>* pairs,
                             size_t count) noexcept {
    for (size_t i = 0; i < count; ++i) {
        if (pairs[i].first != input.unitId) continue;
        if (input.activeSkillIds[0] == pairs[i].second ||
            input.activeSkillIds[1] == pairs[i].second) {
            return true;
        }
    }
    return false;
}

inline EchoStyle EvaluateEchoStyle(const UnitEchoInput& input,
                                   const EchoConfig& cfg) noexcept {
    if (!input.alive || input.unitId == 0) return {};

    static constexpr std::array<uint32_t, 31> kTransAmSkills = {
        70071, 70073, 70074, 70075, 70081, 70100, 70103, 70104,
        70106, 70107, 70110, 70136, 70137, 70148, 70154, 70165,
        70186, 70205, 70237, 70254, 70108, 71074, 71093, 71131,
        71135, 71150, 71152, 71276, 71323, 71328, 71337,
    };
    static constexpr std::array<uint32_t, 4> kMepeUnits = {
        10050, 21033, 26054, 11295,
    };
    static constexpr std::array<std::pair<uint32_t, uint32_t>, 9> kHyperModePairs = {{
        {17047, 70077},
        {17018, 70068},
        {17046, 70068},
        {17059, 70099},
        {17077, 70099},
        {17062, 70077},
        {17064, 70077},
        {17067, 70077},
        {17069, 70077},
    }};
    static constexpr std::array<uint32_t, 6> kWingsOfLightUnits = {
        16028, 11285, 26058, 26091, 15248, 15299,
    };
    static constexpr std::array<std::pair<uint32_t, uint32_t>, 5> kStealthPairs = {{
        {17065, 70031},
        {17026, 70084},
        {26092, 71095},
        {15367, 71095},
        {15368, 71095},
    }};

    if (cfg.enableTransAm && HasAnyActiveSkill(input, kTransAmSkills.data(), kTransAmSkills.size())) {
        return {EchoCategory::TransAm, 0xFF3B6Bu, true, 1.0f};
    }
    if (cfg.enableMepe && input.alternateForm && ContainsU32(kMepeUnits.data(), kMepeUnits.size(), input.unitId)) {
        return {EchoCategory::Mepe, 0xA8E6FFu, false, 0.90f};
    }
    if (cfg.enableHyperMode && HasUnitSkillPair(input, kHyperModePairs.data(), kHyperModePairs.size())) {
        return {EchoCategory::HyperMode, 0xFFD740u, true, 1.0f};
    }
    if (cfg.enableWingsOfLight && input.alternateForm &&
        ContainsU32(kWingsOfLightUnits.data(), kWingsOfLightUnits.size(), input.unitId)) {
        return {EchoCategory::WingsOfLight, 0x78D6FFu, true, 1.0f};
    }
    // Multiplayer stealth fairness: NEVER emit stealth afterimages for remote players.
    if (cfg.enableLocalStealth && input.isLocal &&
        HasUnitSkillPair(input, kStealthPairs.data(), kStealthPairs.size())) {
        return {EchoCategory::LocalStealth, 0x6658A6u, false, 0.85f};
    }
    return {};
}

inline bool ShouldCaptureGhost(const UnitTrailState& trail,
                               float x, float y, float z,
                               uint64_t nowMs,
                               const EchoConfig& cfg) noexcept {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    if (!trail.hasPosition) return false;
    const uint64_t interval = static_cast<uint64_t>(std::clamp(cfg.intervalMs, 16, 200));
    if (nowMs < trail.lastCaptureMs || (nowMs - trail.lastCaptureMs) < interval) {
        return false;
    }
    const float dx = x - trail.lastX;
    const float dy = y - trail.lastY;
    const float dz = z - trail.lastZ;
    return (dx * dx + dy * dy + dz * dz) >= 64.0f; // >= 8 world units
}

inline float ComputeGhostAlpha(uint64_t ageMs,
                               const EchoConfig& cfg,
                               float baseAlphaScale) noexcept {
    const uint64_t lifetime = static_cast<uint64_t>(std::clamp(cfg.lifetimeMs, 100, 800));
    if (ageMs >= lifetime) return 0.0f;
    const float rem = 1.0f - static_cast<float>(ageMs) / static_cast<float>(lifetime);
    const float opacity = static_cast<float>(std::clamp(cfg.opacityPercent, 15, 95)) / 100.0f;
    return std::clamp(rem * rem * opacity * baseAlphaScale, 0.0f, 1.0f);
}

struct MeshGroup {
    uint32_t start = 0;
    uint32_t triangles = 0;
    uint32_t material = 0;
};

inline bool ValidateAndCopyGroupIndices(const uint16_t* srcIndices,
                                        uint32_t maxRawIndices,
                                        uint32_t vertexCount,
                                        const MeshGroup* groups,
                                        uint32_t groupCount,
                                        uint16_t* outIndices,
                                        uint32_t outCapacity,
                                        uint32_t& outWritten) noexcept {
    outWritten = 0;
    if (!srcIndices || !groups || !outIndices || groupCount == 0 || maxRawIndices == 0) {
        return false;
    }
    uint32_t written = 0;
    for (uint32_t gi = 0; gi < groupCount; ++gi) {
        const MeshGroup& g = groups[gi];
        if (g.start > maxRawIndices || g.triangles > (maxRawIndices - g.start) / 3) {
            return false;
        }
        if (g.material >= 7 && g.material <= 9) continue; // native sticker layers
        if (written > outCapacity || g.triangles > (outCapacity - written) / 3) {
            return false;
        }
        for (uint32_t f = 0; f < g.triangles; ++f) {
            const uint32_t base = g.start + f * 3;
            const uint16_t a = srcIndices[base];
            const uint16_t b = srcIndices[base + 1];
            const uint16_t c = srcIndices[base + 2];
            if (a >= vertexCount || b >= vertexCount || c >= vertexCount) {
                return false;
            }
            outIndices[written++] = a;
            outIndices[written++] = b;
            outIndices[written++] = c;
        }
    }
    outWritten = written;
    return written > 0;
}

} // namespace sdgo::motion_echo
