#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <string>
#include <string_view>
#include <vector>

#include "bgm_selector.h"
#include "sdgo/sdgo_api.h"

namespace {
// The supported game's VC++ wide string has an eight-wchar inline union,
// followed by its length and capacity. This is a borrowed input view only;
// the native player copies it with the game's allocator when it retains it.
struct NativeString {
    union {
        const wchar_t* pointer;
        wchar_t inline_text[8];
    } storage;
    uint32_t length, capacity;
};
static_assert(sizeof(NativeString) == 24);
static_assert(offsetof(NativeString, length) == 16);

using PlayFn = void(__thiscall*)(void*, const NativeString*);
using TransitionFn = void(__thiscall*)(void*, const uint32_t*);
using StreamStatusFn = uint32_t(WINAPI*)(void*);

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
PlayFn g_play = nullptr;
TransitionFn g_transition = nullptr;
StreamStatusFn g_streamStatus = nullptr;
volatile LONG g_state = 0;
volatile LONG g_battleSeen = 0;
bool g_introAvailable = false;
sdgo::lobby_music::BgmConfig g_config{};
SRWLOCK g_bgmLock = SRWLOCK_INIT;
std::wstring g_lastRandomBattle;
uint64_t g_randomCounter = 0;
constexpr wchar_t kLobby[] = L"bgm\\0042.mp3";
constexpr wchar_t kIntro[] = L"bgm\\0043.mp3";

std::wstring Utf8ToWide(const char* utf8) {
    if (!utf8 || utf8[0] == '\0') return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (needed <= 1) return {};
    std::wstring out(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &out[0], needed);
    return out;
}

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), &out[0], needed, nullptr, nullptr);
    return out;
}

bool FileExistsOnDisk(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::vector<std::wstring> EnumerateBgmPool() {
    std::vector<std::wstring> files;
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW(L"BGM\\*.mp3", &fd);
    if (find == INVALID_HANDLE_VALUE) return files;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fd.cFileName[0] == L'\0') continue;
        files.emplace_back(fd.cFileName);
        if (files.size() >= 512) break;
    } while (FindNextFileW(find, &fd));
    FindClose(find);
    std::sort(files.begin(), files.end());
    return files;
}

std::wstring_view ReadNativeString(const NativeString* value) {
    if (!value || value->length == 0 || value->length >= 512 || value->capacity < value->length) {
        return {};
    }
    const wchar_t* text = value->capacity > 7 ? value->storage.pointer : value->storage.inline_text;
    if (!text) return {};
    return {text, value->length};
}

uint32_t TrackNumber(std::wstring_view text) {
    if (sdgo::lobby_music::EqualsIgnoreCase(text, kLobby)) return 42;
    if (sdgo::lobby_music::EqualsIgnoreCase(text, kIntro)) return 43;
    if (sdgo::lobby_music::EqualsIgnoreCase(text, L"bgm\\0017.mp3")) return 17;
    return 0;
}

void LogConfiguredSpec(const char* name, const std::wstring& value) {
    if (value.empty()) return;
    const auto parsed = sdgo::lobby_music::ParseCustomBgmSpec(value);
    const std::string utf8 = WideToUtf8(value);
    if (!parsed.valid) {
        g_api->Log(g_mod, SDGO_LOG_WARN,
            "%s='%s' is invalid (expected filename.mp3 or random); retaining native selection",
            name, utf8.c_str());
    } else if (parsed.isRandom) {
        const auto pool = EnumerateBgmPool();
        g_api->Log(g_mod, pool.empty() ? SDGO_LOG_WARN : SDGO_LOG_INFO,
            "%s=random active (discovered=%zu .mp3 tracks under BGM\\)",
            name, pool.size());
    } else if (!FileExistsOnDisk(parsed.normalizedPath)) {
        g_api->Log(g_mod, SDGO_LOG_WARN,
            "%s='%s' does not exist on disk; retaining native selection",
            name, utf8.c_str());
    } else {
        g_api->Log(g_mod, SDGO_LOG_INFO, "%s='%s' active", name, utf8.c_str());
    }
}

void __fastcall Play(void* sound, void*, const NativeString* requested) {
    const std::wstring_view reqView = ReadNativeString(requested);
    const uint32_t before = TrackNumber(reqView);
    const auto state = static_cast<uint32_t>(InterlockedCompareExchange(&g_state, 0, 0));
    const bool played = InterlockedCompareExchange(&g_battleSeen, 0, 0) != 0;

    std::vector<std::wstring> pool;
    const sdgo::lobby_music::RequestCategory category =
        sdgo::lobby_music::ClassifyNativeRequest(reqView, state);
    if ((category == sdgo::lobby_music::RequestCategory::LobbyDefault &&
         sdgo::lobby_music::ParseCustomBgmSpec(g_config.lobbyBgm).isRandom) ||
        (category == sdgo::lobby_music::RequestCategory::BattleTrack &&
         sdgo::lobby_music::ParseCustomBgmSpec(g_config.battleBgm).isRandom) ||
        (category == sdgo::lobby_music::RequestCategory::ResultScreen &&
         sdgo::lobby_music::ParseCustomBgmSpec(g_config.resultBgm).isRandom)) {
        pool = EnumerateBgmPool();
    }

    AcquireSRWLockExclusive(&g_bgmLock);
    const uint64_t seed = GetTickCount64() ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 16) ^ (++g_randomCounter);
    std::wstring warning;
    const auto choice = sdgo::lobby_music::SelectBgmTrack(
        reqView, state, played, g_introAvailable, g_config, pool, g_lastRandomBattle, seed,
        [](const std::wstring& p) { return FileExistsOnDisk(p); },
        warning);
    if (choice.overridden &&
        category == sdgo::lobby_music::RequestCategory::BattleTrack &&
        sdgo::lobby_music::ParseCustomBgmSpec(g_config.battleBgm).isRandom) {
        g_lastRandomBattle = choice.path;
    }
    ReleaseSRWLockExclusive(&g_bgmLock);

    if (!warning.empty()) {
        const std::string warnUtf8 = WideToUtf8(warning);
        g_api->Log(g_mod, SDGO_LOG_WARN, "%s", warnUtf8.c_str());
    }

    wchar_t stackPath[260]{};
    NativeString custom{};
    const NativeString* selected = requested;
    std::wstring_view selectedView = reqView;
    if (choice.overridden && !choice.path.empty() && choice.path.size() < 260) {
        std::wmemcpy(stackPath, choice.path.c_str(), choice.path.size());
        stackPath[choice.path.size()] = L'\0';
        custom.storage.pointer = stackPath;
        custom.length = static_cast<uint32_t>(choice.path.size());
        custom.capacity = custom.length;
        selected = &custom;
        selectedView = choice.path;
    }

    g_play(sound, selected);

    // Read back the stream opened by the original Miles player. No music
    // toggle, channel gain, loop setting or output device is changed here.
    void* stream = *reinterpret_cast<void**>(static_cast<uint8_t*>(sound) + 0xC8);
    const uint32_t status = stream && g_streamStatus ? g_streamStatus(stream) : 0;
    const std::string selectedUtf8 = WideToUtf8(selectedView);
    g_api->Log(g_mod, SDGO_LOG_INFO,
        "native BGM requested=%u selected=%u path='%s' app=%u battle_seen=%u stream_open=%u native_status=%u",
        before, TrackNumber(selectedView), selectedUtf8.c_str(), state,
        played ? 1u : 0u, stream ? 1u : 0u, status);
}

void __fastcall Transition(void* app, void*, const uint32_t* pending) {
    // Observe the actual transition, rather than the earlier queued request.
    // The mirrored destination also covers BGM requests made inside OnEnter.
    const auto current = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(app) + 0x4A0);
    if (current == 22) InterlockedExchange(&g_battleSeen, 1);
    if (pending && pending[0] == 4) InterlockedExchange(&g_battleSeen, 0);
    InterlockedExchange(&g_state, static_cast<LONG>(pending ? pending[0] : current));
    g_transition(app, pending);
    const auto entered = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(app) + 0x4A0);
    InterlockedExchange(&g_state, static_cast<LONG>(entered));
    if (entered == 22) InterlockedExchange(&g_battleSeen, 1);
}
} // namespace

SDGO_MOD_ENTRY {
    if (!api || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookCode) + sizeof(api->HookCode) ||
        !api->Symbol || !api->HookCode || !api->Log || g_play || g_transition) {
        return 0;
    }
    if (!api->Symbol(mod, "lobby_music.play") || !api->Symbol(mod, "lobby_music.transition")) {
        return 0;
    }

    g_introAvailable = FileExistsOnDisk(L"BGM\\0043.mp3");
    g_api = api;
    g_mod = mod;

    g_config = {};
    if (api->size >= offsetof(SdgoApi, SettingInt) + sizeof(api->SettingInt) && api->SettingInt) {
        g_config.firstLoginIntro = api->SettingInt(mod, "FirstLoginIntro", 1) != 0;
    }
    if (api->size >= offsetof(SdgoApi, SettingString) + sizeof(api->SettingString) && api->SettingString) {
        char buf[256]{};
        api->SettingString(mod, "LobbyBgm", "", buf, sizeof(buf));
        g_config.lobbyBgm = Utf8ToWide(buf);
        buf[0] = '\0';
        api->SettingString(mod, "BattleBgm", "", buf, sizeof(buf));
        g_config.battleBgm = Utf8ToWide(buf);
        buf[0] = '\0';
        api->SettingString(mod, "ResultBgm", "", buf, sizeof(buf));
        g_config.resultBgm = Utf8ToWide(buf);
    }

    const HMODULE miles = GetModuleHandleW(L"Mss32.dll");
    g_streamStatus = miles ? reinterpret_cast<StreamStatusFn>(GetProcAddress(miles, "_AIL_stream_status@4")) : nullptr;
    if (!api->HookCode(mod, "lobby_music.transition", reinterpret_cast<void*>(&Transition), reinterpret_cast<void**>(&g_transition)) ||
        !api->HookCode(mod, "lobby_music.play", reinterpret_cast<void*>(&Play), reinterpret_cast<void**>(&g_play))) {
        return 0;
    }

    if (g_config.firstLoginIntro) {
        api->Log(mod, g_introAvailable ? SDGO_LOG_INFO : SDGO_LOG_WARN,
            g_introAvailable ? "first login uses 0043; lobby requests after entering a battle retain 0042; login gate resets the session"
                             : "BGM/0043.mp3 is missing; retaining native music selection");
    } else {
        api->Log(mod, SDGO_LOG_INFO, "first login intro disabled (FirstLoginIntro=0)");
    }
    LogConfiguredSpec("LobbyBgm", g_config.lobbyBgm);
    LogConfiguredSpec("BattleBgm", g_config.battleBgm);
    LogConfiguredSpec("ResultBgm", g_config.resultBgm);
    return 1;
}
