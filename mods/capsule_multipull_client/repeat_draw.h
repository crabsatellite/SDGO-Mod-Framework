#pragma once
#include <cstdint>

// Repeating a draw may have to wait for the previous rewards or for another
// request on the shared connection. One click is remembered and sent once.
namespace sdgo::capsule_multipull::client {
class RepeatDraw {
public:
    enum class Step : std::uint8_t { wait, send, expired };
    static constexpr std::uint64_t kPatience = 45000;
    // Returns false for a repeated click, which never adds a second draw.
    bool Click(std::uint8_t count, std::uint64_t now) noexcept {
        if (!count || count_) return false;
        count_ = count;
        since_ = now;
        return true;
    }
    // A send ends the wait before the request leaves, whatever its outcome.
    Step Poll(bool ready, std::uint64_t now, std::uint8_t* count) noexcept {
        if (!count_) return Step::wait;
        if (!ready && now - since_ < kPatience) return Step::wait;
        *count = count_;
        count_ = 0;
        return ready ? Step::send : Step::expired;
    }
    void Cancel() noexcept { count_ = 0; }
    bool Waiting() const noexcept { return count_ != 0; }
private:
    std::uint8_t count_ = 0;
    std::uint64_t since_ = 0;
};
}
