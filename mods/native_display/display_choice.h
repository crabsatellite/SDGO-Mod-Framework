#pragma once
#include <windows.h>
#include <string>

// The game's own window, full-screen and size options. The Manager setting is
// the default until the player confirms a different value in the game. The
// choice remembers that default, so a later Manager change takes over again.
namespace native_display {
struct DisplayChoice {
    bool active = false;
    bool fullscreen = false;
    bool borderless = false;
    int width = 0, height = 0;
    bool Framed() const { return active && !fullscreen && !borderless; }
};

inline bool ValidSize(int w, int h) { return w >= 640 && h >= 480 && w <= 7680 && h <= 4320; }

inline DisplayChoice LoadChoice(const std::wstring& file, const wchar_t* managerValue) {
    wchar_t setting[32]{};
    GetPrivateProfileStringW(L"display", L"manager", L"", setting, 32, file.c_str());
    DisplayChoice choice;
    choice.fullscreen = GetPrivateProfileIntW(L"display", L"fullscreen", 0, file.c_str()) == 1;
    choice.borderless = GetPrivateProfileIntW(L"display", L"borderless", 0, file.c_str()) == 1;
    choice.width = static_cast<int>(GetPrivateProfileIntW(L"display", L"width", 0, file.c_str()));
    choice.height = static_cast<int>(GetPrivateProfileIntW(L"display", L"height", 0, file.c_str()));
    choice.active = !wcscmp(setting, managerValue) && ValidSize(choice.width, choice.height);
    return choice.active ? choice : DisplayChoice{};
}

inline bool SaveChoice(const std::wstring& file, const wchar_t* managerValue, const DisplayChoice& choice) {
    wchar_t text[256];
    swprintf_s(text, L"[display]\r\nmanager=%s\r\nfullscreen=%d\r\nborderless=%d\r\nwidth=%d\r\nheight=%d\r\n",
        managerValue, choice.fullscreen, choice.borderless, choice.width, choice.height);
    const std::wstring next = file + L".new";
    const HANDLE output = CreateFileW(next.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE) return false;
    const wchar_t mark = 0xFEFF;
    DWORD written = 0;
    const DWORD bytes = static_cast<DWORD>(wcslen(text) * sizeof(wchar_t));
    const bool saved = WriteFile(output, &mark, sizeof(mark), &written, nullptr) && written == sizeof(mark) &&
        WriteFile(output, text, bytes, &written, nullptr) && written == bytes;
    CloseHandle(output);
    if (saved && MoveFileExW(next.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(next.c_str());
    return false;
}
}
