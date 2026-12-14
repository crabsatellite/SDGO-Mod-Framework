#pragma once

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>

namespace sdgo::lobby_music {

struct BgmConfig {
    bool firstLoginIntro = true;
    std::wstring lobbyBgm;
    std::wstring battleBgm;
    std::wstring resultBgm;
};

enum class RequestCategory : uint8_t {
    LobbyDefault,
    BattleTrack,
    ResultScreen,
    Other,
};

struct BgmSpecParseResult {
    bool valid = false;
    bool isEmpty = false;
    bool isRandom = false;
    std::wstring normalizedPath; // e.g. L"bgm\\custom.mp3"
};

inline bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

inline std::wstring_view TrimWhitespace(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
    while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);
    return text;
}

inline BgmSpecParseResult ParseCustomBgmSpec(std::wstring_view raw) {
    BgmSpecParseResult out{};
    const std::wstring_view trimmed = TrimWhitespace(raw);
    if (trimmed.empty()) {
        out.valid = true;
        out.isEmpty = true;
        return out;
    }
    if (EqualsIgnoreCase(trimmed, L"random")) {
        out.valid = true;
        out.isRandom = true;
        return out;
    }

    std::wstring_view leaf = trimmed;
    if (leaf.size() >= 4 && EqualsIgnoreCase(leaf.substr(0, 4), L"bgm\\")) {
        leaf.remove_prefix(4);
    }
    if (leaf.empty() || leaf.size() > 120) return out;
    if (leaf.find(L"..") != std::wstring_view::npos) return out;
    for (wchar_t ch : leaf) {
        if (ch < 32 || ch == 127 || ch == L':' || ch == L'/' || ch == L'\\') return out;
    }
    if (leaf.size() < 5 || !EqualsIgnoreCase(leaf.substr(leaf.size() - 4), L".mp3")) return out;

    out.valid = true;
    out.normalizedPath = L"bgm\\";
    out.normalizedPath.append(leaf.begin(), leaf.end());
    return out;
}

inline bool IsLobbyState(uint32_t state) {
    return (state >= 4 && state <= 18) || state == 20 || (state >= 25 && state <= 29);
}

inline bool EndsWithMp3(std::wstring_view text) {
    return text.size() >= 5 && EqualsIgnoreCase(text.substr(text.size() - 4), L".mp3");
}

inline RequestCategory ClassifyNativeRequest(std::wstring_view requested, uint32_t appState) {
    if (EqualsIgnoreCase(requested, L"bgm\\0042.mp3") && IsLobbyState(appState)) {
        return RequestCategory::LobbyDefault;
    }
    if (EqualsIgnoreCase(requested, L"bgm\\0017.mp3")) {
        return RequestCategory::ResultScreen;
    }
    // Map battle BGM starts at the end of scene loading (app_state == 21) as
    // well as in active battle (app_state == 22).
    if ((appState == 22 || (appState == 21 && !EqualsIgnoreCase(requested, L"bgm\\0042.mp3"))) &&
        EndsWithMp3(requested)) {
        return RequestCategory::BattleTrack;
    }
    return RequestCategory::Other;
}

inline std::wstring PickRandomFromPool(const std::vector<std::wstring>& pool,
                                       bool excludeStandardTracks,
                                       std::wstring_view previousTrack,
                                       uint64_t seed) {
    if (pool.empty()) return {};
    std::vector<std::wstring> candidates;
    candidates.reserve(pool.size());
    for (const auto& item : pool) {
        const auto parsed = ParseCustomBgmSpec(item);
        if (!parsed.valid || parsed.isEmpty || parsed.isRandom) continue;
        if (excludeStandardTracks) {
            if (EqualsIgnoreCase(parsed.normalizedPath, L"bgm\\0042.mp3") ||
                EqualsIgnoreCase(parsed.normalizedPath, L"bgm\\0043.mp3") ||
                EqualsIgnoreCase(parsed.normalizedPath, L"bgm\\0017.mp3")) {
                continue;
            }
        }
        candidates.push_back(parsed.normalizedPath);
    }
    if (candidates.empty() && excludeStandardTracks) {
        for (const auto& item : pool) {
            const auto parsed = ParseCustomBgmSpec(item);
            if (parsed.valid && !parsed.isEmpty && !parsed.isRandom) {
                candidates.push_back(parsed.normalizedPath);
            }
        }
    }
    if (candidates.empty()) return {};
    if (candidates.size() > 1 && !previousTrack.empty()) {
        std::vector<std::wstring> nonRepeat;
        nonRepeat.reserve(candidates.size());
        for (const auto& c : candidates) {
            if (!EqualsIgnoreCase(c, previousTrack)) nonRepeat.push_back(c);
        }
        if (!nonRepeat.empty()) {
            candidates = std::move(nonRepeat);
        }
    }
    const size_t idx = static_cast<size_t>(seed % candidates.size());
    return candidates[idx];
}

struct SelectionResult {
    bool overridden = false;
    std::wstring path;
};

template <typename FileExistsFn>
inline SelectionResult SelectBgmTrack(std::wstring_view nativeRequest,
                                      uint32_t appState,
                                      bool battleSeen,
                                      bool introAvailable,
                                      const BgmConfig& config,
                                      const std::vector<std::wstring>& pool,
                                      std::wstring_view previousRandomBattle,
                                      uint64_t randomSeed,
                                      FileExistsFn&& fileExists,
                                      std::wstring& outWarning) {
    outWarning.clear();
    const RequestCategory category = ClassifyNativeRequest(nativeRequest, appState);
    std::wstring spec;
    bool excludeStandardForRandom = false;
    std::wstring_view previousRandom;

    switch (category) {
    case RequestCategory::LobbyDefault:
        spec = config.lobbyBgm;
        break;
    case RequestCategory::BattleTrack:
        spec = config.battleBgm;
        excludeStandardForRandom = true;
        previousRandom = previousRandomBattle;
        break;
    case RequestCategory::ResultScreen:
        spec = config.resultBgm;
        break;
    case RequestCategory::Other:
        break;
    }

    const BgmSpecParseResult parsed = ParseCustomBgmSpec(spec);
    if (!parsed.valid) {
        outWarning = L"invalid BGM setting ignored; retaining native selection";
    } else if (parsed.isRandom) {
        const std::wstring picked = PickRandomFromPool(pool, excludeStandardForRandom, previousRandom, randomSeed);
        if (!picked.empty()) {
            return {true, picked};
        }
        outWarning = L"no eligible .mp3 tracks found under BGM\\ for random mode; retaining native selection";
    } else if (!parsed.isEmpty) {
        if (fileExists(parsed.normalizedPath)) {
            return {true, parsed.normalizedPath};
        }
        outWarning = L"configured BGM file missing on disk: " + parsed.normalizedPath;
    }

    if (category == RequestCategory::LobbyDefault &&
        config.firstLoginIntro && !battleSeen && introAvailable) {
        return {true, L"bgm\\0043.mp3"};
    }
    return {false, std::wstring(nativeRequest)};
}

} // namespace sdgo::lobby_music
