#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace sdgo::pilot_equipment::client {

struct CutinFrame {
    bool active = false;
    float slide_progress = 0.0f;
    float alpha = 0.0f;
    float shimmer = 0.0f;
};

class CutinBannerState {
public:
    static constexpr std::uint64_t kSlideInMs = 220;
    static constexpr std::uint64_t kHoldEndMs = 1950;
    static constexpr std::uint64_t kTotalDurationMs = 2350;

    void Trigger(std::uint64_t nowMs,
                 std::uint32_t pilotId,
                 std::uint32_t skillId,
                 std::uint8_t style,
                 std::wstring texturePath) {
        active_ = true;
        start_ms_ = nowMs;
        pilot_id_ = pilotId;
        skill_id_ = skillId;
        style_ = style;
        texture_path_ = std::move(texturePath);
    }

    void Clear() noexcept {
        active_ = false;
        start_ms_ = 0;
        pilot_id_ = 0;
        skill_id_ = 0;
    }

    CutinFrame Evaluate(std::uint64_t nowMs) noexcept {
        if (!active_) return {};
        if (nowMs < start_ms_) return {};
        const std::uint64_t elapsed = nowMs - start_ms_;
        if (elapsed >= kTotalDurationMs) {
            Clear();
            return {};
        }
        CutinFrame frame{};
        frame.active = true;
        if (elapsed < kSlideInMs) {
            const float t = static_cast<float>(elapsed) / static_cast<float>(kSlideInMs);
            const float inv = 1.0f - t;
            frame.slide_progress = 1.0f - (inv * inv * inv);
            frame.alpha = std::clamp(t * 1.25f, 0.0f, 1.0f);
        } else if (elapsed < kHoldEndMs) {
            frame.slide_progress = 1.0f;
            frame.alpha = 1.0f;
        } else {
            const float fadeT = static_cast<float>(elapsed - kHoldEndMs) /
                                static_cast<float>(kTotalDurationMs - kHoldEndMs);
            frame.slide_progress = 1.0f;
            frame.alpha = std::clamp(1.0f - fadeT, 0.0f, 1.0f);
        }
        const float cycle = static_cast<float>(elapsed) / static_cast<float>(kTotalDurationMs);
        frame.shimmer = std::clamp(cycle, 0.0f, 1.0f);
        return frame;
    }

    bool active() const noexcept { return active_; }
    std::uint32_t pilot_id() const noexcept { return pilot_id_; }
    std::uint32_t skill_id() const noexcept { return skill_id_; }
    std::uint8_t style() const noexcept { return style_; }
    const std::wstring& texture_path() const noexcept { return texture_path_; }

private:
    bool active_ = false;
    std::uint64_t start_ms_ = 0;
    std::uint32_t pilot_id_ = 0;
    std::uint32_t skill_id_ = 0;
    std::uint8_t style_ = 0;
    std::wstring texture_path_;
};

class SkillRisingEdgeTracker {
public:
    void Reset() noexcept {
        last_document_ = nullptr;
        last_unit_object_id_ = 0;
        last_skill_ptr_ = nullptr;
        was_active_ = false;
    }

    bool Observe(const void* document,
                 const void* skill,
                 const void* fourthSlotSkill,
                 std::uint32_t unitObjectId,
                 bool isLocal,
                 bool activeNow) noexcept {
        if (!document || !skill || !fourthSlotSkill || !isLocal ||
            unitObjectId == 0 || skill != fourthSlotSkill) {
            return false;
        }
        if (document != last_document_ ||
            unitObjectId != last_unit_object_id_ ||
            skill != last_skill_ptr_) {
            last_document_ = document;
            last_unit_object_id_ = unitObjectId;
            last_skill_ptr_ = skill;
            // Require observing an inactive tick before firing on a rising edge,
            // so switching into an already-active state never replays the cut-in.
            was_active_ = activeNow;
            return false;
        }
        const bool triggered = !was_active_ && activeNow;
        was_active_ = activeNow;
        return triggered;
    }

    bool was_active() const noexcept { return was_active_; }

private:
    const void* last_document_ = nullptr;
    std::uint32_t last_unit_object_id_ = 0;
    const void* last_skill_ptr_ = nullptr;
    bool was_active_ = false;
};

} // namespace sdgo::pilot_equipment::client
