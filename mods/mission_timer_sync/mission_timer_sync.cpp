#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <windows.h>

#include "sdgo/mission_script_timer.h"
#include "sdgo/sdgo_api.h"

namespace {
using GameApp = const std::uint8_t* (__cdecl*)();
using RadarUpdate = void (__thiscall*)(void*);
using SetCheckTimeFn = void (__thiscall*)(void*, std::int32_t);
using AddCheckTimeFn = void (__thiscall*)(void*, std::int32_t, std::int32_t);
using GetCheckTimeFn = std::int32_t (__thiscall*)(void*, std::int32_t);
using LaterCheckTimeFn = std::uint8_t (__thiscall*)(void*, std::int32_t, std::int32_t);
GameApp gameApp = nullptr;
RadarUpdate updateRadar = nullptr;
SetCheckTimeFn origSetCheckTime = nullptr;
AddCheckTimeFn origAddCheckTime = nullptr;
GetCheckTimeFn origGetCheckTime = nullptr;
LaterCheckTimeFn origLaterCheckTime = nullptr;
const void* missionModeVtable = nullptr;
const void* missionInterfaceVtable = nullptr;
std::mutex g_scriptTimerMutex;
sdgo::mission_script_timer::ClockTable g_scriptTimers;

std::int64_t MonotonicSeconds()
{
    return static_cast<std::int64_t>(GetTickCount64() / 1000ULL);
}

constexpr std::size_t kAppState = 0x4A0;
constexpr std::size_t kAppGameMain = 0x4A4;
constexpr std::size_t kGameMainMode = 0x0C;
constexpr std::size_t kModeInterface = 0x0C;
constexpr std::size_t kInterfaceRadar = 0x1BE8;
constexpr std::size_t kInterfaceDeadline = 0xC86;
constexpr std::size_t kInterfaceDuration = 0xC98;
constexpr std::size_t kRadarDigits = 0x2FC;
constexpr std::uint32_t kBattleState = 22;
constexpr int kSecondsPerDay = 24 * 60 * 60;

struct RadarDigits {
    std::int32_t minutes;
    std::int32_t seconds;
};

template <typename T>
T ReadField(const void* object, std::size_t offset)
{
    T value;
    std::memcpy(&value, static_cast<const std::uint8_t*>(object) + offset, sizeof(value));
    return value;
}

int SecondsOfDay(const SYSTEMTIME& time)
{
    return (time.wHour * 3600 + time.wMinute * 60 + time.wSecond) % kSecondsPerDay;
}

bool ReadMissionDigits(const void* radar, RadarDigits& digits)
{
    __try {
        const auto* app = gameApp();
        if (!app || ReadField<std::uint32_t>(app, kAppState) != kBattleState)
            return false;
        const auto* gameMain = ReadField<const void*>(app, kAppGameMain);
        const auto* mode = gameMain ? ReadField<const void*>(gameMain, kGameMainMode) : nullptr;
        if (!mode || ReadField<const void*>(mode, 0) != missionModeVtable)
            return false;
        const auto* hud = ReadField<const void*>(mode, kModeInterface);
        if (!hud || ReadField<const void*>(hud, 0) != missionInterfaceVtable ||
            ReadField<const void*>(hud, kInterfaceRadar) != radar)
            return false;

        const auto duration = ReadField<std::int32_t>(hud, kInterfaceDuration);
        const auto deadline = ReadField<SYSTEMTIME>(hud, kInterfaceDeadline);
        if (duration <= 0 || duration >= kSecondsPerDay ||
            deadline.wHour > 24 || deadline.wMinute >= 60 || deadline.wSecond >= 60)
            return false;

        SYSTEMTIME now{};
        GetLocalTime(&now);
        // The native deadline can cross midnight. Once it expires, its next
        // time-of-day occurrence is beyond the mission's initialized duration.
        const int untilDeadline = (SecondsOfDay(deadline) - SecondsOfDay(now) + kSecondsPerDay)
            % kSecondsPerDay;
        const int remaining = untilDeadline <= duration ? untilDeadline : 0;
        digits = {remaining / 60, remaining % 60};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall UpdateMissionRadar(void* radar, void*)
{
    // Keep the native update, including the operator notification that uses
    // its own tick count. The two fields below are consumed by the radar draw.
    updateRadar(radar);
    const auto error = GetLastError();
    RadarDigits digits{};
    if (ReadMissionDigits(radar, digits))
        std::memcpy(static_cast<std::uint8_t*>(radar) + kRadarDigits, &digits, sizeof(digits));
    SetLastError(error);
}

void __fastcall HookSetCheckTime(void* self, void*, std::int32_t key)
{
    origSetCheckTime(self, key);
    if (!self)
        return;
    const auto error = GetLastError();
    {
        std::lock_guard<std::mutex> lock(g_scriptTimerMutex);
        g_scriptTimers.Set(reinterpret_cast<std::uintptr_t>(self), key, MonotonicSeconds());
    }
    SetLastError(error);
}

void __fastcall HookAddCheckTime(void* self, void*, std::int32_t delta, std::int32_t key)
{
    origAddCheckTime(self, delta, key);
    if (!self)
        return;
    const auto error = GetLastError();
    {
        std::lock_guard<std::mutex> lock(g_scriptTimerMutex);
        g_scriptTimers.Add(reinterpret_cast<std::uintptr_t>(self), delta, key);
    }
    SetLastError(error);
}

std::int32_t __fastcall HookGetCheckTime(void* self, void*, std::int32_t key)
{
    if (self) {
        const auto error = GetLastError();
        std::int32_t elapsed = 0;
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(g_scriptTimerMutex);
            found = g_scriptTimers.Get(
                reinterpret_cast<std::uintptr_t>(self), key, MonotonicSeconds(), elapsed);
        }
        SetLastError(error);
        if (found)
            return elapsed;
    }
    return origGetCheckTime(self, key);
}

std::uint8_t __fastcall HookLaterCheckTime(
    void* self, void*, std::int32_t seconds, std::int32_t key)
{
    if (self) {
        const auto error = GetLastError();
        bool passed = false;
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(g_scriptTimerMutex);
            found = g_scriptTimers.Later(
                reinterpret_cast<std::uintptr_t>(self), seconds, key, MonotonicSeconds(), passed);
        }
        SetLastError(error);
        if (found)
            return passed ? 1u : 0u;
    }
    return origLaterCheckTime(self, seconds, key);
}
} // namespace

SDGO_MOD_ENTRY
{
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookCode) + sizeof(api->HookCode) ||
        !api->Symbol || !api->HookCode)
        return 0;

    gameApp = reinterpret_cast<GameApp>(api->Symbol(mod, "mission_timer.game_app"));
    missionModeVtable = api->Symbol(mod, "mission_timer.mission_mode_vtable");
    missionInterfaceVtable = api->Symbol(mod, "mission_timer.mission_interface_vtable");
    if (!gameApp || !missionModeVtable || !missionInterfaceVtable ||
        !api->HookCode(mod, "mission_timer.radar_update",
                       reinterpret_cast<void*>(&UpdateMissionRadar),
                       reinterpret_cast<void**>(&updateRadar)))
        return 0;

    if (!api->HookCode(mod, "mission_timer.script_set_check_time",
                       reinterpret_cast<void*>(&HookSetCheckTime),
                       reinterpret_cast<void**>(&origSetCheckTime)) ||
        !api->HookCode(mod, "mission_timer.script_add_check_time",
                       reinterpret_cast<void*>(&HookAddCheckTime),
                       reinterpret_cast<void**>(&origAddCheckTime)) ||
        !api->HookCode(mod, "mission_timer.script_get_check_time",
                       reinterpret_cast<void*>(&HookGetCheckTime),
                       reinterpret_cast<void**>(&origGetCheckTime)) ||
        !api->HookCode(mod, "mission_timer.script_later_check_time",
                       reinterpret_cast<void*>(&HookLaterCheckTime),
                       reinterpret_cast<void**>(&origLaterCheckTime)))
        return 0;
    return 1;
}
