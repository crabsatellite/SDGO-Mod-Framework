#include <windows.h>
#include <cmath>
#include <cstdio>
#include <string>
#include "../mods/native_display/display_choice.h"
#include "../mods/native_display/display_layout.h"

namespace {
int failures = 0;
void Check(bool passed, const char* what) {
    if (!passed) { ++failures; std::printf("failed: %s\n", what); }
}
}

int main() {
    using namespace native_display;
    wchar_t folder[MAX_PATH]{}, name[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, folder) || !GetTempFileNameW(folder, L"sdg", 0, name)) return 2;
    const std::wstring file = name;
    Check(!LoadChoice(file, L"desktop").active, "an empty file keeps the Manager default");
    DisplayChoice window;
    window.active = true;
    window.width = 1600;
    window.height = 900;
    Check(window.Framed(), "a plain size is an ordinary window");
    Check(SaveChoice(file, L"desktop", window), "the choice is saved");
    const auto again = LoadChoice(file, L"desktop");
    Check(again.active && again.Framed() && again.width == 1600 && again.height == 900, "the choice survives a restart");
    Check(!LoadChoice(file, L"1920x1080").active, "a later Manager change takes over");
    window.fullscreen = true;
    Check(!window.Framed() && SaveChoice(file, L"desktop", window) && LoadChoice(file, L"desktop").fullscreen, "full screen is remembered");
    window.width = 10;
    Check(SaveChoice(file, L"desktop", window) && !LoadChoice(file, L"desktop").active, "a damaged size is ignored");
    DeleteFileW(file.c_str());

    constexpr float fov = .785398f;
    Check(LoginFieldOfView(fov, 4.f / 3.f) == fov, "the original aspect keeps the original camera");
    for (const float aspect : {16.f / 9.f, 3827.f / 1932.f, 21.f / 9.f}) {
        const float wide = std::tan(LoginFieldOfView(fov, aspect) * .5f) * aspect;
        Check(std::abs(wide - std::tan(fov * .5f) * kLoginBackdropAspect) < .0005f, "a wide screen never sees past the login backdrop");
    }
    Check(LoginFieldOfView(0.f, 2.f) == 0.f, "an unusable camera is left alone");
    std::puts(failures ? "native display options: failed" : "native display options: passed");
    return failures ? 1 : 0;
}
