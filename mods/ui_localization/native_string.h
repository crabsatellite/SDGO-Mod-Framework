#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>

namespace sdgo::ui_localization {

inline constexpr std::size_t kNativeStringMaxText = 1024;

struct NativeString {
    union {
        wchar_t small[8];
        const wchar_t* pointer;
    } data{};
    std::uint32_t length = 0;
    std::uint32_t capacity = 7;
};
static_assert(sizeof(NativeString) == 24, "native UTF-16 string ABI");

inline bool CopyNativeString(const NativeString* source, wchar_t* output,
                             std::size_t* size) noexcept
{
    __try {
        if (!source || source->length > kNativeStringMaxText ||
            source->length > source->capacity ||
            (source->capacity < 8 && source->length > 7))
            return false;
        const auto* text =
            source->capacity < 8 ? source->data.small : source->data.pointer;
        if (!text) return false;
        std::memcpy(output, text, source->length * sizeof(wchar_t));
        output[source->length] = 0;
        *size = source->length;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline NativeString ViewNativeString(const wchar_t* text) noexcept
{
    NativeString result;
    result.length = static_cast<std::uint32_t>(std::wcslen(text));
    if (result.length < 8)
        std::memcpy(result.data.small, text,
                    (result.length + 1) * sizeof(wchar_t));
    else {
        result.data.pointer = text;
        result.capacity = result.length;
    }
    return result;
}

} // namespace sdgo::ui_localization
