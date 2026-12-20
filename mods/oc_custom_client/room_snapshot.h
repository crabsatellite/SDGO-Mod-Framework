#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace sdgo::oc_custom {
// The profile can still publish the previous room pointer for several ticks
// during settlement. Snapshot the title in one checked copy. Never dereference
// that transient pointer, including when the title straddles a page boundary.
inline bool SnapshotTitle(const std::uint8_t* room, char* text, std::uint32_t& length) noexcept {
    length = 0;
    text[0] = 0;
    constexpr std::uintptr_t offset = 0x79;
    std::uint8_t field[21]{};
    const auto address = reinterpret_cast<std::uintptr_t>(room);
    if (!address || address > UINTPTR_MAX - offset - sizeof(field)) return false;
    const auto lastError = GetLastError();
    SIZE_T copied = 0;
    const auto ok = ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address + offset),
                                      field, sizeof(field), &copied);
    SetLastError(lastError);
    if (!ok || copied != sizeof(field) || field[0] > 20) return false;
    length = field[0];
    std::memcpy(text, field + 1, length);
    text[length] = 0;
    return true;
}
}
