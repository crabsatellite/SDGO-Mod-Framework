#pragma once

#include <windows.h>
#include <cstdio>
#include <string>

namespace sdgo::diagnostics {
// Both the reporting Mod and a later crash use the same process identity.
// PID alone can point to an unrelated session after a restart.
inline std::wstring RecoveredPath(const std::wstring& root) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return {};
    wchar_t name[96]{};
    swprintf_s(name, L"\\logs\\crashes\\recovered-%08lx%08lx-pid%lu.jsonl",
        created.dwHighDateTime, created.dwLowDateTime, GetCurrentProcessId());
    return root + name;
}
}
