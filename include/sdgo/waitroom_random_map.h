#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sdgo::waitroom_random_map {

constexpr std::uint16_t kSelectMapOpcode = 0x087Cu;
constexpr std::uint8_t kFixedSelectMode = 0u;
constexpr std::uint64_t kDefaultDebounceMs = 250u;

#pragma pack(push, 1)
struct SelectMapPacket {
    std::uint16_t opcode = kSelectMapOpcode;
    std::uint32_t reserved = 0;
    std::uint8_t select_mode = kFixedSelectMode;
    std::uint8_t map_id = 0;
    std::uint8_t pool_count = 0;
    std::array<std::uint8_t, 8> custom_pool = {};
};
#pragma pack(pop)
static_assert(sizeof(SelectMapPacket) == 17, "PT_REQ_SELECT_MAP must be 17 bytes");

inline SelectMapPacket BuildFixedMapPacket(std::uint8_t mapId)
{
    SelectMapPacket packet{};
    packet.opcode = kSelectMapOpcode;
    packet.reserved = 0;
    packet.select_mode = kFixedSelectMode;
    packet.map_id = mapId;
    packet.pool_count = 0;
    packet.custom_pool.fill(0);
    return packet;
}

inline std::vector<std::uint8_t> FilterEligibleMaps(
    const std::vector<std::uint32_t>& rawIds, std::uint8_t currentMapId)
{
    std::vector<std::uint8_t> unique;
    unique.reserve(rawIds.size());
    for (const std::uint32_t raw : rawIds) {
        if (raw == 0 || raw > 255u)
            continue;
        const auto id = static_cast<std::uint8_t>(raw);
        if (std::find(unique.begin(), unique.end(), id) == unique.end())
            unique.push_back(id);
    }
    if (unique.size() > 1 && currentMapId != 0) {
        std::vector<std::uint8_t> filtered;
        filtered.reserve(unique.size());
        for (const std::uint8_t id : unique) {
            if (id != currentMapId)
                filtered.push_back(id);
        }
        if (!filtered.empty())
            return filtered;
    }
    return unique;
}

inline bool DebounceReady(
    std::uint64_t nowMs, std::uint64_t lastSentMs,
    std::uint64_t debounceMs = kDefaultDebounceMs)
{
    if (lastSentMs == 0)
        return true;
    return nowMs >= lastSentMs && (nowMs - lastSentMs) >= debounceMs;
}

} // namespace sdgo::waitroom_random_map
