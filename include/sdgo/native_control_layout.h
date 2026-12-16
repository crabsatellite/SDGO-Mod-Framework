#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace sdgo::native_ui {

// Native button hit boxes, text rectangles and sprite frames have independent
// extents. Fit each instance from its original frame, including hover/pressed.
// Never rescale a shared frame or accumulate rounding on a reopened dialog.
template<class T> inline T Field(const void* p, std::size_t offset = 0) {
    T v{};
    std::memcpy(&v, static_cast<const std::uint8_t*>(p) + offset, sizeof v);
    return v;
}
template<class T> inline void Store(void* p, std::size_t offset, T v) {
    std::memcpy(static_cast<std::uint8_t*>(p) + offset, &v, sizeof v);
}

inline bool FitSkins(void* control, bool preserveAspect = false) {
    auto** begin = Field<void**>(control, 0x1A4);
    auto** end = Field<void**>(control, 0x1A8);
    if (!begin || !end || end <= begin || end - begin > 16) return false;
    const int width = Field<int>(control, 0x154);
    const int height = Field<int>(control, 0x158);
    if (width <= 0 || height <= 0) return false;
    bool painted = false;
    for (auto** slot = begin; slot != end; ++slot) {
        auto* sprite = *slot ? Field<void*>(*slot) : nullptr;
        auto* data = sprite ? Field<void*>(sprite, 0x168) : nullptr;
        auto** frames = data ? Field<void**>(data, 0x0C) : nullptr;
        if (!frames || !*frames) continue; // native transparent button state
        const int w = Field<int>(*frames, 4), h = Field<int>(*frames, 8);
        if (w <= 0 || h <= 0) continue;
        float sx = static_cast<float>(width) / w, sy = static_cast<float>(height) / h;
        if (preserveAspect) sx = sy = std::min(sx, sy);
        Store(sprite, 0x94, sx);
        Store(sprite, 0x98, sy);
        Store<std::uint8_t>(sprite, 0xA0, 1);
        painted = true;
    }
    return painted;
}

using RefreshGeometry = void(__thiscall*)(void*);
inline void Place(void* control, RefreshGeometry refresh, int x, int y, int w, int h) {
    Store(control, 0x148, static_cast<float>(x));
    Store(control, 0x14C, static_cast<float>(y));
    Store(control, 0x154, w);
    Store(control, 0x158, h);
    refresh(control);
}

inline void SetState(void* control, bool visible, bool enabled, void* buttonVtable) {
    Store<std::uint8_t>(control, 0x162, visible);
    Store<std::uint8_t>(control, 0x163, visible);
    Store<std::uint8_t>(control, 0x167, visible && enabled);
    if ((!visible || !enabled) && Field<void*>(control) == buttonVtable) {
        Store<std::uint16_t>(control, 0x21C, 0);
        Store<std::uint8_t>(control, 0x164, 0);
        Store<std::uint32_t>(control, 0x18C, 0);
    }
}
} // namespace sdgo::native_ui
