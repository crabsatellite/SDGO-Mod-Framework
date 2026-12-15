#pragma once

#include <cstdint>
#include <unordered_map>

namespace sdgo::mission_script_timer {

// Replaces the shipped GetLocalTime() minute*60+second script timer (0..3599,
// which wraps by -3596 across top-of-hour :59:59 -> :00:00) with a monotonic
// seconds clock keyed by (scriptMode, timerKey).
class ClockTable {
public:
    static constexpr std::size_t kMaxEntries = 2048;

    void Set(std::uintptr_t owner, std::int32_t key, std::int64_t nowSeconds)
    {
        const auto compositeKey = MakeKey(owner, key);
        if (entries_.size() >= kMaxEntries && entries_.find(compositeKey) == entries_.end())
            entries_.clear();
        entries_[compositeKey] = nowSeconds;
    }

    bool Add(std::uintptr_t owner, std::int32_t delta, std::int32_t key)
    {
        const auto it = entries_.find(MakeKey(owner, key));
        if (it == entries_.end())
            return false;
        it->second += static_cast<std::int64_t>(delta);
        return true;
    }

    bool Get(
        std::uintptr_t owner, std::int32_t key, std::int64_t nowSeconds,
        std::int32_t& elapsed) const
    {
        const auto it = entries_.find(MakeKey(owner, key));
        if (it == entries_.end())
            return false;
        elapsed = static_cast<std::int32_t>(nowSeconds - it->second);
        return true;
    }

    bool Later(
        std::uintptr_t owner, std::int32_t seconds, std::int32_t key,
        std::int64_t nowSeconds, bool& passed) const
    {
        const auto it = entries_.find(MakeKey(owner, key));
        if (it == entries_.end())
            return false;
        passed = (nowSeconds - it->second) > static_cast<std::int64_t>(seconds);
        return true;
    }

    void Clear()
    {
        entries_.clear();
        lastOwner_ = 0;
    }

    std::size_t Size() const { return entries_.size(); }

private:
    static std::uint64_t MakeKey(std::uintptr_t owner, std::int32_t key)
    {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(owner)) << 32) |
               static_cast<std::uint64_t>(static_cast<std::uint32_t>(key));
    }

    std::uintptr_t lastOwner_ = 0;
    std::unordered_map<std::uint64_t, std::int64_t> entries_;
};

} // namespace sdgo::mission_script_timer
