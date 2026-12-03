#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <map>
#include <string_view>

#include "sdgo/mod_settings.h"
#include "sdgo/sdgo_api.h"

namespace {
constexpr std::size_t kRowSize = 0x3F;
constexpr std::size_t kGameLife = 0x28;
constexpr std::uint32_t kMaxLives = 99;
constexpr std::uint32_t kMaxGameModeId = 0x7FFFFFFF;
using Limits = std::map<std::uint32_t, std::uint32_t>;
using LoadModeFn = int(__thiscall*)(void*, std::uint32_t, const std::uint8_t*);

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
LoadModeFn g_loadMode = nullptr;
Limits g_limits;

bool ParseNumber(std::string_view text, std::uint32_t min, std::uint32_t max, std::uint32_t& value) {
    if (text.empty()) return false;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end && value >= min && value <= max;
}

bool ParseLimits(std::string_view text, Limits& limits) {
    if (text.empty()) return true;
    for (;;) {
        const auto comma = text.find(',');
        const auto rule = text.substr(0, comma);
        const auto separator = rule.find(':');
        std::uint32_t mode = 0;
        std::uint32_t lives = 0;
        if (separator == rule.npos ||
            !ParseNumber(rule.substr(0, separator), 1, kMaxGameModeId, mode) ||
            !ParseNumber(rule.substr(separator + 1), 1, kMaxLives, lives) ||
            !limits.emplace(mode, lives).second) return false;
        if (comma == text.npos) return true;
        text.remove_prefix(comma + 1);
    }
}

int __fastcall LoadMode(void* table, void*, std::uint32_t id, const std::uint8_t* row) {
    const auto rule = g_limits.find(id);
    if (rule == g_limits.end() || !row) return g_loadMode(table, id, row);

    std::uint32_t rowId = 0;
    std::uint32_t stockLives = 0;
    std::memcpy(&rowId, row, sizeof(rowId));
    std::memcpy(&stockLives, row + kGameLife, sizeof(stockLives));
    // Empty mission rows are part of the stock table. Keep them unavailable.
    if (rowId != id || stockLives == 0) return g_loadMode(table, id, row);

    std::array<std::uint8_t, kRowSize> effective{};
    std::memcpy(effective.data(), row, effective.size());
    std::memcpy(effective.data() + kGameLife, &rule->second, sizeof(rule->second));
    const int result = g_loadMode(table, id, effective.data());
    if (result == 1)
        g_api->Log(g_mod, SDGO_LOG_INFO, "mission mode %u: native lives %u -> %u", id, stockLives, rule->second);
    return result;
}
}

SDGO_MOD_ENTRY {
    sdgo::ModSettings settings(api, mod);
    char enabled[16]{};
    settings.String("Enabled", "0", enabled, sizeof(enabled));
    if (std::strcmp(enabled, "1") != 0) return 1;

    char rules[2048]{};
    Limits parsed;
    if (settings.String("Rules", "", rules, sizeof(rules)) >= sizeof(rules) - 1 ||
        !ParseLimits(rules, parsed)) {
        api->Log(mod, SDGO_LOG_WARN, "invalid mission life settings; using native limits");
        return 0;
    }
    if (parsed.empty()) return 1;
    g_api = api;
    g_mod = mod;
    g_limits.swap(parsed);
    return api->HookCode(mod, "mission_lives.load_mode", reinterpret_cast<void*>(&LoadMode),
                         reinterpret_cast<void**>(&g_loadMode));
}
