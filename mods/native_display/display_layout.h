#pragma once

#include <algorithm>
#include <cmath>

namespace native_display {
struct Extent { int width, height; };

inline Extent DesktopTarget(int w, int h) {
    if (w <= 0 || h <= 0) return {};
    const double minimum = std::max({1.0, 1024.0 / w, 768.0 / h});
    const double ratio = std::min({minimum, 3840.0 / w, 2160.0 / h});
    return {static_cast<int>(std::round(w * ratio)), static_cast<int>(std::round(h * ratio))};
}
// The login backdrop is a flat picture painted for a 4:3 canvas and ends just
// beyond it. On wider screens keep its width in view and crop the height.
constexpr float kLoginBackdropAspect = 1.42f;
inline float LoginFieldOfView(float fov, float aspect) {
    if (!(aspect > kLoginBackdropAspect) || !(fov > 0.f) || !(fov < 3.f)) return fov;
    return 2.f * std::atan(std::tan(fov * .5f) * kLoginBackdropAspect / aspect);
}
inline float AutoHud(int w, int h) {
    return std::clamp(std::min(w / 1280.f, h / 900.f), 1.f, 2.f);
}
} // namespace native_display
