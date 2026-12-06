#pragma once

#include <cstdint>

namespace sdgo::nameplate_width {

constexpr std::uint32_t kNativeTextureWidth = 256u;
constexpr std::uint32_t kNativeTextureHeight = 32u;
constexpr std::uint32_t kMaxWidenedTextureWidth = 2048u;
constexpr std::uint32_t kHorizontalPaddingPx = 8u;
constexpr float kNativeBillboardWidth = 128.0f;
constexpr float kNativeBillboardHeight = 16.0f;

// Chooses the smallest power-of-two texture width in {256, 512, 1024, 2048}
// that fits measuredPx + padding within the device's MaxTextureWidth.
// When measured text + padding exceeds the device cap (>= 512), returns the
// largest supported power-of-two width rather than falling back to 256.
constexpr std::uint32_t SelectTextureWidth(int measuredPx,
                                             std::uint32_t maxDeviceWidth) noexcept {
    if (measuredPx <= 0) {
        return kNativeTextureWidth;
    }
    const std::uint32_t needed =
        static_cast<std::uint32_t>(measuredPx) + kHorizontalPaddingPx;
    if (needed <= kNativeTextureWidth) {
        return kNativeTextureWidth;
    }
    const std::uint32_t cap =
        (maxDeviceWidth >= kNativeTextureWidth && maxDeviceWidth < kMaxWidenedTextureWidth)
            ? maxDeviceWidth
            : (maxDeviceWidth > 0u && maxDeviceWidth < kNativeTextureWidth
                   ? kNativeTextureWidth
                   : kMaxWidenedTextureWidth);
    std::uint32_t selected = kNativeTextureWidth;
    for (const std::uint32_t candidate : {512u, 1024u, 2048u}) {
        if (candidate > cap) {
            break;
        }
        selected = candidate;
        if (candidate >= needed) {
            return candidate;
        }
    }
    return selected;
}

// Matches native 0x00BF653C..0x00BF655D staging pixel conversion:
// untouched background (0xFF000000) becomes transparent white (0x00FFFFFF);
// GDI luminance becomes ARGB alpha with 0x00FFFFFF color so vertex diffuse
// tinting reproduces native text colour cleanly.
constexpr std::uint32_t ConvertStagingPixel(std::uint32_t xrgb) noexcept {
    if (xrgb == 0xFF000000u) {
        return 0x00FFFFFFu;
    }
    return (xrgb << 8) | 0x00FFFFFFu;
}

constexpr bool IsPowerOfTwo(std::uint32_t value) noexcept {
    return value != 0u && (value & (value - 1u)) == 0u;
}

// Scales billboard world width proportionally (0.5 units per texel) only for
// widened overhead nameplate text textures initialized with default geometry.
constexpr float SelectBillboardWidth(float width,
                                     float height,
                                     const void* anchor,
                                     std::uint32_t texWidth,
                                     std::uint32_t texHeight) noexcept {
    if (anchor == nullptr &&
        width == kNativeBillboardWidth &&
        height == kNativeBillboardHeight &&
        texHeight == kNativeTextureHeight &&
        texWidth > kNativeTextureWidth &&
        texWidth <= kMaxWidenedTextureWidth &&
        IsPowerOfTwo(texWidth)) {
        return static_cast<float>(texWidth) * 0.5f;
    }
    return width;
}

} // namespace sdgo::nameplate_width
