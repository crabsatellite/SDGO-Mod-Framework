#pragma once

#include "sdgo/friend_unit_gift_protocol.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace sdgo::oc_custom::xp {
constexpr int cap = 12;
constexpr int stack = 9999;
using Counts = std::array<int, 4>;
constexpr Counts sizes{200, 1000, 1500, 5000};
enum class Action : int { inspect, apply, fill };
enum class Result : int { ok, stale, inventory, funds, level, excess, unavailable };

struct Stock {
    std::uint64_t uid{};
    int level{}, exp{}, gb{}, rental{};
    Counts full{}, empty{};
    std::array<int, cap> costs{};
};
struct Request {
    Stock before{};
    Action action{};
    Counts counts{};
};
struct Reply {
    Stock after{};
    Result result{};
};
inline int Total(const Counts& n) {
    int sum = 0;
    for (int i = 0; i < 4; ++i) sum += sizes[i] * n[i];
    return sum;
}
inline int Need(const Stock& s, int target) {
    if (s.level < 1 || target > cap || s.level >= target || s.rental) return 0;
    int sum = -s.exp;
    for (int lv = s.level; lv < target; ++lv) sum += s.costs[lv-1];
    return (std::max)(0, sum);
}
inline Result Preview(Stock& s, Action a, const Counts& n) {
    if (a == Action::inspect) return Result::ok;
    int smallest = sizes.back();
    for (int i = 0; i < 4; ++i) {
        if (n[i] < 0 || n[i] > (a == Action::fill ? (std::min)(stack - s.full[i], s.empty[i]) : s.full[i]))
            return Result::inventory;
        if (n[i]) smallest = (std::min)(smallest, sizes[i]);
    }
    const int value = Total(n);
    if (!value) return Result::inventory;
    if (a == Action::fill) {
        if (s.gb < value) return Result::funds;
        s.gb -= value;
    } else {
        int room = Need(s, cap);
        if (!room) return Result::level;
        if (value - smallest >= room || value - room > s.costs[cap-1]) return Result::excess;
        s.exp += value;
        while (s.level < cap && s.exp >= s.costs[s.level-1]) {
            s.exp -= s.costs[s.level-1];
            ++s.level;
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (a == Action::fill) s.empty[i] -= n[i];
        s.full[i] += a == Action::fill ? n[i] : -n[i];
    }
    return Result::ok;
}

// Bounded knapsack in hundreds of EXP. Binary bundles keep large inventories
// cheap. No minimum solution exceeds the target by a whole largest can.
inline Counts Plan(const Stock& s, int target) {
    const int need = Need(s, target);
    if (need <= 0 || Total(s.full) < need) return {};
    const int first = (need + 99) / 100;
    const int limit = first + sizes.back() / 100 - 1;
    struct Pick { int cans = 100000; Counts counts{}; };
    std::vector<Pick> dp(limit + 1);
    dp[0].cans = 0;
    for (int i = 3; i >= 0; --i) {
        int left = s.full[i];
        for (int bundle = 1; left > 0; bundle *= 2) {
            const int count = (std::min)(left, bundle);
            left -= count;
            const int amount = count * (sizes[i] / 100);
            for (int t = limit; t >= amount; --t) {
                const auto& prev = dp[t - amount];
                if (prev.cans + count >= dp[t].cans) continue;
                dp[t] = prev;
                dp[t].cans += count;
                dp[t].counts[i] += count;
            }
        }
    }
    for (int i = first; i <= limit; ++i)
        if (dp[i].cans < 100000) return dp[i].counts;
    return {};
}

// All fields are explicitly encoded so neither compiler padding nor a
// client-supplied account or item identifier crosses this interface.
constexpr std::size_t stockBytes = 8 + (4 + 8 + cap) * 4;
constexpr std::size_t requestBytes = stockBytes + 20, replyBytes = stockBytes + 4;
static_assert(requestBytes <= friend_unit_gift::kMaximumExtensionPayloadBytes);
inline void Encode(std::uint8_t* out, const Stock& s) {
    friend_unit_gift::wire::Write64(out, s.uid);
    out += 8;
    auto put = [&](int value) { friend_unit_gift::wire::Write32(out, value); out += 4; };
    put(s.level); put(s.exp); put(s.gb); put(s.rental);
    for (int v : s.full) put(v);
    for (int v : s.empty) put(v);
    for (int v : s.costs) put(v);
}
inline bool Decode(const std::uint8_t* in, Stock& s) {
    s.uid = friend_unit_gift::wire::Read64(in);
    in += 8;
    auto get = [&]() { in += 4; return static_cast<int>(friend_unit_gift::wire::Read32(in - 4)); };
    s.level = get(); s.exp = get(); s.gb = get(); s.rental = get();
    for (int& v : s.full) v = get();
    for (int& v : s.empty) v = get();
    for (int& v : s.costs) v = get();
    auto valid = [](int v) { return v >= 0 && v <= stack; };
    return s.uid && s.uid <= 0x7fffffffffffffffULL && s.level >= 0 && s.level <= 255 &&
           s.exp >= 0 && s.exp <= 10000000 && s.gb >= 0 && (s.rental == 0 || s.rental == 1) &&
           std::all_of(s.full.begin(), s.full.end(), valid) && std::all_of(s.empty.begin(), s.empty.end(), valid) &&
           std::all_of(s.costs.begin(), s.costs.end(), [](int v) { return v >= 0 && v <= 10000000; });
}
inline void Write(std::uint8_t* out, const Request& r) {
    Encode(out, r.before);
    friend_unit_gift::wire::Write32(out + stockBytes, static_cast<int>(r.action));
    for (int i = 0; i < 4; ++i) friend_unit_gift::wire::Write32(out + stockBytes + 4 + i * 4, r.counts[i]);
}
inline bool Read(const std::uint8_t* in, std::size_t size, Request& r) {
    if (!in || size != requestBytes || !Decode(in, r.before)) return false;
    r.action = static_cast<Action>(friend_unit_gift::wire::Read32(in + stockBytes));
    for (int i = 0; i < 4; ++i) {
        r.counts[i] = static_cast<int>(friend_unit_gift::wire::Read32(in + stockBytes + 4 + i * 4));
        if (r.counts[i] < 0 || r.counts[i] > stack) return false;
    }
    return r.action == Action::inspect ? !Total(r.counts) :
           (r.action == Action::fill || r.action == Action::apply) && Total(r.counts) > 0;
}
inline void Write(std::uint8_t* out, const Reply& r) {
    friend_unit_gift::wire::Write32(out, static_cast<int>(r.result));
    Encode(out + 4, r.after);
}
inline bool Read(const std::uint8_t* in, std::size_t size, Reply& r) {
    if (!in || size != replyBytes || !Decode(in + 4, r.after)) return false;
    r.result = static_cast<Result>(friend_unit_gift::wire::Read32(in));
    return r.after.level > 0 && r.result >= Result::ok && r.result <= Result::unavailable &&
           std::all_of(r.after.costs.begin(), r.after.costs.end(), [](int n) { return n > 0; });
}
} // namespace sdgo::oc_custom::xp
