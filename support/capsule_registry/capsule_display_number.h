#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace capsule_catalog {
// Only the ordinary-machine formatter calls this. Other identities and
// localization arguments retain their native representation.
inline uint32_t DisplayMachineNumber(uint32_t identity) {
    return identity >= 101 && identity <= 989901 && identity % 100 == 1
        ? identity / 100 : identity;
}

inline bool IsOrdinaryActivityMachineId(uint32_t identity) {
    return identity >= 101u && identity <= 989901u && identity % 100u == 1u;
}

inline uint32_t ResolveOrdinaryActivityDisplayNumber(
    const uint8_t* begin, const uint8_t* end, size_t stride,
    size_t machineIdOffset, uint32_t targetMachineId,
    uint32_t fallbackNumber) {
    if (!IsOrdinaryActivityMachineId(targetMachineId) || !begin || !end ||
        end < begin || stride < machineIdOffset + sizeof(uint32_t))
        return fallbackNumber;
    const size_t totalBytes = static_cast<size_t>(end - begin);
    if (totalBytes == 0 || totalBytes % stride != 0)
        return fallbackNumber;
    const size_t slots = totalBytes / stride;
    if (slots == 0 || slots > 4096u)
        return fallbackNumber;

    uint32_t ordinal = 0;
    for (size_t idx = slots; idx-- > 0;) {
        uint32_t mid = 0;
        std::memcpy(&mid, begin + idx * stride + machineIdOffset, sizeof(mid));
        if (!IsOrdinaryActivityMachineId(mid))
            continue;
        ++ordinal;
        if (mid == targetMachineId)
            return ordinal;
    }
    return fallbackNumber;
}
}
