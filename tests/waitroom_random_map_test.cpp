#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "sdgo/waitroom_random_map.h"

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
        using namespace sdgo::waitroom_random_map;

        const auto pkt = BuildFixedMapPacket(42);
        std::uint8_t wire[17] = {};
        std::memcpy(wire, &pkt, sizeof(wire));
        Check(wire[0] == 0x7C && wire[1] == 0x08 &&
              wire[6] == 0 && wire[7] == 42 && wire[8] == 0,
              "0x087C fixed map packet matches 17-byte wire layout");

        const auto pool = FilterEligibleMaps({0, 10, 20, 10, 300, 30}, 20);
        Check(pool.size() == 2 && pool[0] == 10 && pool[1] == 30,
              "FilterEligibleMaps drops 0/oob/duplicates and excludes current map");

        const auto single = FilterEligibleMaps({0, 20, 20}, 20);
        Check(single.size() == 1 && single[0] == 20,
              "FilterEligibleMaps keeps sole valid map when pool size is 1");

        Check(DebounceReady(1000, 0), "first keypress is always allowed");
        Check(!DebounceReady(1100, 1000), "repeat within 250ms is debounced");
        Check(DebounceReady(1250, 1000), "keypress at 250ms boundary is allowed");

        std::printf("%u checks passed\n", g_checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
