#include "log.h"

#include <windows.h>

#include <cstdio>

#include "sdgo/sdgo_api.h"

namespace
{
    CRITICAL_SECTION g_lock;
    bool g_lockReady = false;
    FILE* g_file = nullptr;
    int g_minLevel = SDGO_LOG_INFO;
    std::wstring g_currentPath;
    std::wstring g_previousPath;

    const char* LevelName(int level)
    {
        switch (level) {
        case SDGO_LOG_DEBUG: return "debug";
        case SDGO_LOG_INFO: return "info";
        case SDGO_LOG_WARN: return "warn";
        default: return "error";
        }
    }
}

void sdgo::log::Open(const std::wstring& dir, int minLevel)
{
    if (!g_lockReady) {
        InitializeCriticalSection(&g_lock);
        g_lockReady = true;
    }
    g_minLevel = minLevel;
    CreateDirectoryW(dir.c_str(), nullptr);
    // sdgo.log; while another instance of the game holds it, sdgo.2.log .. sdgo.4.log, each
    // with its own .prev (the rename fails on a file another instance holds)
    for (int n = 1; n <= 4 && !g_file; ++n) {
        const std::wstring name = dir + (n == 1 ? std::wstring(L"\\sdgo") : L"\\sdgo." + std::to_wstring(n));
        const std::wstring current = name + L".log";
        const std::wstring previous = name + L".prev.log";
        MoveFileExW(current.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING);
        g_file = _wfsopen(current.c_str(), L"w", _SH_DENYWR);
        if (g_file) {
            g_currentPath = current;
            if (GetFileAttributesW(previous.c_str()) != INVALID_FILE_ATTRIBUTES)
                g_previousPath = previous;
        }
    }
}

void sdgo::log::Write(const char* source, int level, const char* fmt, va_list args)
{
    if (!g_lockReady || level < g_minLevel)
        return;

    char message[2048];
    vsnprintf_s(message, sizeof(message), _TRUNCATE, fmt, args);

    SYSTEMTIME now = {};
    GetLocalTime(&now);

    EnterCriticalSection(&g_lock);
    if (g_file) {
        fprintf(g_file, "%02u:%02u:%02u.%03u [%s] %s: %s\n",
                now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
                LevelName(level), source ? source : "core", message);
        fflush(g_file);
    }
    LeaveCriticalSection(&g_lock);
}

void sdgo::log::Writef(const char* source, int level, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Write(source, level, fmt, args);
    va_end(args);
}

void sdgo::log::Flush() noexcept
{
    if (!g_lockReady)
        return;
    if (TryEnterCriticalSection(&g_lock)) {
        if (g_file)
            fflush(g_file);
        LeaveCriticalSection(&g_lock);
    }
}

std::vector<std::wstring> sdgo::log::GetSessionLogPaths()
{
    std::vector<std::wstring> paths;
    if (!g_lockReady)
        return paths;
    EnterCriticalSection(&g_lock);
    if (!g_currentPath.empty())
        paths.push_back(g_currentPath);
    if (!g_previousPath.empty())
        paths.push_back(g_previousPath);
    LeaveCriticalSection(&g_lock);
    return paths;
}
