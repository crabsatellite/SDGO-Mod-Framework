// Room-scoped random loadout policy. No game pointers, SQL or process state.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <vector>
#include "room_commands.h"

namespace sdgo::random_loadout {
constexpr int kBudget = 10;
constexpr int kMaxUnits = 4;
constexpr size_t kMaxCandidates = 4096;

struct Candidate {
    uint32_t owner = 0;
    uint32_t unit = 0;
    uint64_t serial = 0;
    uint32_t battles = 0;
    uint8_t rank = 0;
    uint8_t points = 0;
    bool eligible = false;
    std::array<uint8_t, 0x99> data{};
};

struct Restrictions {
    uint8_t minimumRank = 1;
    uint8_t maximumRank = 4;
    bool onlyC = false;
};

enum class Error { None, NoEligibleUnit, NoExactDeck, TooManyCandidates };
struct Selection {
    Error error = Error::None;
    std::vector<Candidate> units;
    bool alternativeToPrevious = false;
};

inline bool Command(const char* title, size_t length, const SdgoApi* api=nullptr) {
    SdgoRoomCommand command{};
    const auto bound=static_cast<uint32_t>((std::min)(length,size_t{UINT32_MAX}));
    return sdgo::room_commands::Find(api,title,bound,"rand",0,&command)
        || sdgo::room_commands::Find(api,title,bound,"random",0,&command);
}

inline std::vector<uint32_t> Identity(const std::vector<Candidate>& units) {
    std::vector<uint32_t> result;
    for (const auto& u : units) result.push_back(u.unit);
    std::sort(result.begin(), result.end());
    return result;
}

namespace detail {
inline uint64_t Combinations(size_t n, unsigned k) {
    if (n < k) return uint64_t{0};
    uint64_t count = 1;
    for (unsigned i = 1; i <= k; ++i) count = count * (n - i + 1) / i;
    return count;
}

template<class Random>
Selection ChooseDeckUniform(const std::vector<Candidate>& pool,
                              const std::vector<uint32_t>& previous,
                              Random& rng) {
    Selection result;
    // Count all unique inventory-copy subsets, up to four slots, exactly 10 points.
    // Same models are allowed when backed by different owned serials, just as in
    // the native ship setter. With <=4096 copies the counts fit in uint64_t.
    using Counts = std::array<std::array<uint64_t, kBudget + 1>, kMaxUnits + 1>;
    std::vector<Counts> suffix(pool.size() + 1);
    suffix.back()[0][0] = 1;
    for (size_t i = pool.size(); i-- > 0;) {
        suffix[i] = suffix[i + 1];
        const int p = pool[i].points;
        for (int k = 1; k <= kMaxUnits; ++k)
            for (int cost = p; cost <= kBudget; ++cost)
                suffix[i][k][cost] += suffix[i + 1][k - 1][cost - p];
    }
    uint64_t total = 0;
    for (int k = 1; k <= kMaxUnits; ++k) total += suffix[0][k][kBudget];
    if (!total) { result.error = Error::NoExactDeck; return result; }

    std::map<uint32_t, std::vector<size_t>> positions;
    for (size_t i = 0; i < pool.size(); ++i) positions[pool[i].unit].push_back(i);
    std::map<uint32_t, unsigned> oldNeed;
    for (uint32_t id : previous) ++oldNeed[id];
    auto blocked = [&](size_t from, const std::map<uint32_t, unsigned>& need) {
        uint64_t count = 1;
        for (const auto& entry : need) {
            const auto found = positions.find(entry.first);
            if (found == positions.end()) return uint64_t{0};
            const auto& indices = found->second;
            const size_t available = static_cast<size_t>(
                indices.end() - std::lower_bound(indices.begin(), indices.end(), from));
            count *= Combinations(available, entry.second);
            if (!count) break;
        }
        return count;
    };
    bool exclude = !previous.empty() && previous.size() <= kMaxUnits;
    int oldCost = 0;
    for (uint32_t id : previous) {
        auto it = std::lower_bound(pool.begin(), pool.end(), id,
                                   [](const Candidate& u, uint32_t key) { return u.unit < key; });
        if (it == pool.end() || it->unit != id) { exclude = false; break; }
        oldCost += it->points;
    }
    const uint64_t oldCount = exclude && oldCost == kBudget ? blocked(0, oldNeed) : 0;
    exclude = oldCount > 0 && total > oldCount;
    result.alternativeToPrevious = oldCount == 0 || total > oldCount;
    uint64_t rank = std::uniform_int_distribution<uint64_t>(0, total - (exclude ? oldCount : 0) - 1)(rng);
    int count = 1;
    for (; count <= kMaxUnits; ++count) {
        const uint64_t ways = suffix[0][count][kBudget] -
            (exclude && static_cast<size_t>(count) == previous.size() ? oldCount : 0);
        if (rank < ways) break;
        rank -= ways;
    }
    bool stillOld = exclude && static_cast<size_t>(count) == previous.size();
    auto needed = oldNeed;
    int remaining = kBudget;
    for (size_t i = 0; i < pool.size() && count; ++i) {
        const uint64_t skip = suffix[i + 1][count][remaining] - (stillOld ? blocked(i + 1, needed) : 0);
        if (rank < skip) continue;
        rank -= skip;
        if (stillOld) {
            auto need = needed.find(pool[i].unit);
            if (need == needed.end() || !need->second) stillOld = false;
            else if (--need->second == 0) needed.erase(need);
        }
        result.units.push_back(pool[i]);
        remaining -= pool[i].points;
        --count;
    }
    std::shuffle(result.units.begin(), result.units.end(), rng);
    return result;
}

template<class Random>
bool ChooseDeckMaxUnplayed(const std::vector<Candidate>& pool,
                           const std::set<uint32_t>& playedModels,
                           const std::vector<uint32_t>& previous,
                           Random& rng,
                           Selection& out) {
    auto isUnplayed = [&](const Candidate& c) {
        return c.battles == 0 && playedModels.find(c.unit) == playedModels.end();
    };
    using CountsU = std::array<std::array<std::array<uint64_t, kMaxUnits + 1>, kBudget + 1>, kMaxUnits + 1>;
    std::vector<CountsU> suffix(pool.size() + 1);
    suffix.back()[0][0][0] = 1;
    for (size_t i = pool.size(); i-- > 0;) {
        suffix[i] = suffix[i + 1];
        const int p = pool[i].points;
        const int uAdd = isUnplayed(pool[i]) ? 1 : 0;
        for (int k = 1; k <= kMaxUnits; ++k)
            for (int cost = p; cost <= kBudget; ++cost)
                for (int u = uAdd; u <= kMaxUnits; ++u)
                    suffix[i][k][cost][u] += suffix[i + 1][k - 1][cost - p][u - uAdd];
    }
    int bestU = 0;
    uint64_t total = 0;
    for (int u = kMaxUnits; u >= 1; --u) {
        uint64_t sum = 0;
        for (int k = 1; k <= kMaxUnits; ++k) sum += suffix[0][k][kBudget][u];
        if (sum > 0) {
            bestU = u;
            total = sum;
            break;
        }
    }
    if (!bestU) return false;

    std::map<uint32_t, std::vector<size_t>> positions;
    for (size_t i = 0; i < pool.size(); ++i) positions[pool[i].unit].push_back(i);
    std::map<uint32_t, unsigned> oldNeed;
    for (uint32_t id : previous) ++oldNeed[id];
    auto blocked = [&](size_t from, const std::map<uint32_t, unsigned>& need) {
        uint64_t count = 1;
        for (const auto& entry : need) {
            const auto found = positions.find(entry.first);
            if (found == positions.end()) return uint64_t{0};
            const auto& indices = found->second;
            const size_t available = static_cast<size_t>(
                indices.end() - std::lower_bound(indices.begin(), indices.end(), from));
            count *= Combinations(available, entry.second);
            if (!count) break;
        }
        return count;
    };
    bool exclude = !previous.empty() && previous.size() <= kMaxUnits;
    int oldCost = 0;
    int oldUnplayed = 0;
    for (uint32_t id : previous) {
        auto it = std::lower_bound(pool.begin(), pool.end(), id,
                                   [](const Candidate& u, uint32_t key) { return u.unit < key; });
        if (it == pool.end() || it->unit != id) { exclude = false; break; }
        oldCost += it->points;
        if (isUnplayed(*it)) ++oldUnplayed;
    }
    const uint64_t oldCount = (exclude && oldCost == kBudget && oldUnplayed == bestU) ? blocked(0, oldNeed) : 0;
    exclude = oldCount > 0 && total > oldCount;
    out.error = Error::None;
    out.units.clear();
    out.alternativeToPrevious = oldCount == 0 || total > oldCount;
    uint64_t rank = std::uniform_int_distribution<uint64_t>(0, total - (exclude ? oldCount : 0) - 1)(rng);
    int count = 1;
    for (; count <= kMaxUnits; ++count) {
        const uint64_t ways = suffix[0][count][kBudget][bestU] -
            (exclude && static_cast<size_t>(count) == previous.size() ? oldCount : 0);
        if (rank < ways) break;
        rank -= ways;
    }
    bool stillOld = exclude && static_cast<size_t>(count) == previous.size();
    auto needed = oldNeed;
    int remaining = kBudget;
    int remU = bestU;
    for (size_t i = 0; i < pool.size() && count; ++i) {
        const uint64_t skip = suffix[i + 1][count][remaining][remU] - (stillOld ? blocked(i + 1, needed) : 0);
        if (rank < skip) continue;
        rank -= skip;
        if (stillOld) {
            auto need = needed.find(pool[i].unit);
            if (need == needed.end() || !need->second) stillOld = false;
            else if (--need->second == 0) needed.erase(need);
        }
        out.units.push_back(pool[i]);
        remaining -= pool[i].points;
        if (isUnplayed(pool[i])) --remU;
        --count;
    }
    std::shuffle(out.units.begin(), out.units.end(), rng);
    return true;
}
} // namespace detail

template<class Random>
Selection Choose(const std::vector<Candidate>& inventory, uint32_t owner,
                 Restrictions restriction, bool deck, std::vector<uint32_t> previous,
                 Random& rng, bool preferUnplayed = false) {
    Selection result;
    std::set<uint32_t> playedModels;
    if (preferUnplayed) {
        for (const auto& u : inventory) {
            if (u.owner == owner && u.unit && u.battles > 0) playedModels.insert(u.unit);
        }
    }
    std::map<uint32_t, std::vector<const Candidate*>> groups;
    std::set<uint64_t> serials;
    for (const auto& u : inventory) {
        if (!u.eligible || u.owner != owner || !u.serial || !u.unit || u.points < 1 || u.points > kBudget
            || u.rank < restriction.minimumRank || u.rank > restriction.maximumRank
            || (restriction.onlyC && u.rank != 1)) continue;
        if (serials.insert(u.serial).second) groups[u.unit].push_back(&u);
    }
    if (groups.empty()) { result.error = Error::NoEligibleUnit; return result; }
    std::vector<Candidate> pool;
    for (const auto& entry : groups) {
        const auto& copies = entry.second;
        if (deck) {
            for (const auto* copy : copies) pool.push_back(*copy);
        } else {
            size_t pick = std::uniform_int_distribution<size_t>(0, copies.size() - 1)(rng);
            pool.push_back(*copies[pick]);
        }
    }
    if (pool.size() > kMaxCandidates) { result.error = Error::TooManyCandidates; return result; }
    std::sort(previous.begin(), previous.end());

    auto isUnplayed = [&](const Candidate& c) {
        return c.battles == 0 && playedModels.find(c.unit) == playedModels.end();
    };

    if (!deck) {
        std::vector<size_t> candidateIndices;
        if (preferUnplayed) {
            for (size_t i = 0; i < pool.size(); ++i)
                if (isUnplayed(pool[i])) candidateIndices.push_back(i);
        }
        if (candidateIndices.empty()) {
            for (size_t i = 0; i < pool.size(); ++i) candidateIndices.push_back(i);
        }
        std::vector<size_t> choices;
        for (size_t idx : candidateIndices)
            if (previous.size() != 1 || pool[idx].unit != previous[0]) choices.push_back(idx);
        result.alternativeToPrevious = !choices.empty();
        if (choices.empty()) choices.push_back(candidateIndices.front());
        result.units.push_back(pool[choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(rng)]]);
        return result;
    }

    if (preferUnplayed) {
        std::vector<Candidate> unplayedPool;
        for (const auto& c : pool) {
            if (isUnplayed(c)) unplayedPool.push_back(c);
        }
        if (!unplayedPool.empty()) {
            Selection unplayedOnly = detail::ChooseDeckUniform(unplayedPool, previous, rng);
            if (unplayedOnly.error == Error::None) return unplayedOnly;
            if (unplayedPool.size() < pool.size()) {
                Selection hybrid;
                if (detail::ChooseDeckMaxUnplayed(pool, playedModels, previous, rng, hybrid))
                    return hybrid;
            }
        }
    }
    return detail::ChooseDeckUniform(pool, previous, rng);
}
} // namespace sdgo::random_loadout
