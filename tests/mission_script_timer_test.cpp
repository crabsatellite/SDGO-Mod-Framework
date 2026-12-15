#include <cstdio>
#include <stdexcept>

#include "sdgo/mission_script_timer.h"

namespace {
unsigned g_checks = 0;

void Check(bool ok, const char* msg)
{
    ++g_checks;
    if (!ok)
        throw std::runtime_error(msg);
    std::printf("PASS %s\n", msg);
}
} // namespace

int main()
{
    try {
        sdgo::mission_script_timer::ClockTable table;
        constexpr std::uintptr_t mode = 0x12345678u;

        // Simulate starting a timer at wall-clock 14:59:55 (monotonic t=3595)
        // and crossing top-of-hour 15:00:05 (monotonic t=3605) where naive
        // minute*60+second wraps to 5 - 3595 = -3590.
        table.Set(mode, 1, 3595);
        std::int32_t elapsed = 0;
        bool passed = false;
        Check(table.Get(mode, 1, 3605, elapsed) && elapsed == 10,
              "hour rollover keeps positive 10s elapsed time");
        Check(table.Later(mode, 5, 1, 3605, passed) && passed,
              "LaterCheckTime(5) returns true after 10s across hour boundary");
        Check(table.Later(mode, 10, 1, 3605, passed) && !passed,
              "LaterCheckTime uses strict greater-than (10 > 10 is false)");

        // AddCheckTime(+120) pushes start forward into the future -> negative elapsed
        // must remain legitimately negative (NOT wrapped by +3600).
        Check(table.Add(mode, 120, 1), "AddCheckTime updates recorded timer");
        Check(table.Get(mode, 1, 3605, elapsed) && elapsed == -110,
              "AddCheckTime(+120) preserves legitimate future offset");
        Check(table.Later(mode, 0, 1, 3605, passed) && !passed,
              "LaterCheckTime stays false while offset is still in the future");
        Check(table.Later(mode, 5, 1, 3721, passed) && passed,
              "LaterCheckTime triggers once monotonic time surpasses adjusted deadline");

        // Multi-hour / midnight span
        table.Set(mode, 2, 86390);
        Check(table.Get(mode, 2, 86400 + 3700, elapsed) && elapsed == 3710,
              "multi-hour and midnight rollover remain monotonic");

        // Unknown key falls back cleanly
        Check(!table.Get(mode, 999, 3605, elapsed) &&
              !table.Later(mode, 1, 999, 3605, passed) &&
              !table.Add(mode, 5, 999),
              "unknown timer key reports not-found for native fallback");

        // Same-owner key cardinality above kMaxEntries clears instead of growing unbounded.
        for (std::int32_t k = 0; k < 2100; ++k) {
            table.Set(mode, k + 100, 1000 + k);
        }
        std::int32_t postElapsed = 0;
        Check(table.Get(mode, 2199, 4000, postElapsed) && postElapsed == 4000 - (1000 + 2099),
              "latest entry retained after single-owner capacity rollover");
        Check(!table.Get(mode, 100, 4000, postElapsed),
              "earliest entry evicted when same-owner entries exceed kMaxEntries");

        std::printf("%u checks passed\n", g_checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
