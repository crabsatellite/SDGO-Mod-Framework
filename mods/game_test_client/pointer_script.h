#pragma once
#include <windows.h>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "sdgo/game_test.h"
#include "shop_pointer_input.h"

// Review recordings can follow a short list of ordinary pointer actions on a
// native page: "wait ms", "click x y" in the 1024x768 layout, "window" to report
// the actual window, client and embedded page geometry.
class PointerScript {
public:
    int Poll(const SdgoGameTestContextV1* context, ShopPointerInput& pointer) {
        if (!loaded_) Load();
        const ULONGLONG now = GetTickCount64();
        if (now < due_) return SDGO_GAME_TEST_WAIT;
        if (next_ >= steps_.size()) {
            if (moved_) pointer.Clear();
            moved_ = false;
            return SDGO_GAME_TEST_PASS;
        }
        const Step& step = steps_[next_];
        if (step.action == "wait") due_ = now + step.x;
        else if (step.action == "window") Report(context);
        else if (step.action == "click") {
            if (phase_ == 0 && !pointer.MoveToDesignPoint(step.x, step.y)) return SDGO_GAME_TEST_WAIT;
            if (phase_ == 1) pointer.SetLeftButton(true);
            if (phase_ == 2) pointer.SetLeftButton(false);
            moved_ = true;
            due_ = now + 150;
            if (++phase_ < 3) return SDGO_GAME_TEST_WAIT;
            phase_ = 0;
        } else {
            context->Assert(0, "the review pointer script contains only known actions");
            return SDGO_GAME_TEST_FAIL;
        }
        ++next_;
        return SDGO_GAME_TEST_WAIT;
    }
private:
    struct Step { std::string action; int x = 0, y = 0; };
    void Load() {
        loaded_ = true;
        wchar_t folder[MAX_PATH]{}, path[MAX_PATH]{};
        if (!GetEnvironmentVariableW(L"SDGO_GAME_TEST_RECORD_DIR", folder, MAX_PATH) ||
            !GetEnvironmentVariableW(L"SDGO_GAME_TEST_POINTER_SCRIPT", path, MAX_PATH)) return;
        folder_ = folder;
        std::ifstream input(path);
        for (std::string line; std::getline(input, line);) {
            std::istringstream words(line);
            Step step;
            if (words >> step.action) { words >> step.x >> step.y; steps_.push_back(step); }
        }
    }
    static BOOL CALLBACK Child(HWND window, LPARAM value) {
        wchar_t name[64]{};
        GetClassNameW(window, name, 64);
        if (wcscmp(name, L"AtlAxWin")) return TRUE;
        *reinterpret_cast<HWND*>(value) = window;
        return FALSE;
    }
    static BOOL CALLBACK Top(HWND window, LPARAM value) {
        DWORD process = 0;
        wchar_t name[64]{};
        GetWindowThreadProcessId(window, &process);
        GetClassNameW(window, name, 64);
        RECT client{};
        if (process != GetCurrentProcessId() || wcsstr(name, L"Proxy") || !GetClientRect(window, &client) || client.right < 640) return TRUE;
        *reinterpret_cast<HWND*>(value) = window;
        return FALSE;
    }
    void Report(const SdgoGameTestContextV1* context) {
        HWND game = nullptr, page = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), &Top, reinterpret_cast<LPARAM>(&game));
        if (!game) { context->Observe("review window: none"); return; }
        RECT outer{}, client{}, inner{};
        GetWindowRect(game, &outer);
        GetClientRect(game, &client);
        EnumChildWindows(game, &Child, reinterpret_cast<LPARAM>(&page));
        if (page) { GetWindowRect(page, &inner); MapWindowPoints(nullptr, game, reinterpret_cast<POINT*>(&inner), 2); }
        char text[256];
        sprintf_s(text, "review window: outer=%ld,%ld %ldx%ld client=%ldx%ld style=%08lX page=%ld,%ld %ldx%ld shown=%d",
            outer.left, outer.top, outer.right - outer.left, outer.bottom - outer.top, client.right, client.bottom,
            GetWindowLongW(game, GWL_STYLE), inner.left, inner.top, inner.right - inner.left, inner.bottom - inner.top,
            page && IsWindowVisible(page));
        context->Observe(text);
        if (page) Save(page, inner.right - inner.left, inner.bottom - inner.top);
    }
    // The embedded page is a child window, so a renderer capture never holds it.
    void Save(HWND page, int width, int height) {
        if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        void* bits = nullptr;
        const HDC screen = GetDC(page), memory = CreateCompatibleDC(screen);
        const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bitmap) {
            const HGDIOBJ old = SelectObject(memory, bitmap);
            PrintWindow(page, memory, 2);
            GdiFlush();
            const DWORD bytes = static_cast<DWORD>(width) * height * 4;
            BITMAPFILEHEADER header{0x4D42, sizeof(header) + sizeof(BITMAPINFOHEADER) + bytes, 0, 0, sizeof(header) + sizeof(BITMAPINFOHEADER)};
            std::ofstream output(folder_ + L"\\page-" + std::to_wstring(saved_++) + L".bmp", std::ios::binary);
            output.write(reinterpret_cast<const char*>(&header), sizeof(header));
            output.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(BITMAPINFOHEADER));
            output.write(static_cast<const char*>(bits), bytes);
            SelectObject(memory, old);
            DeleteObject(bitmap);
        }
        DeleteDC(memory);
        ReleaseDC(page, screen);
    }
    std::vector<Step> steps_;
    std::wstring folder_;
    size_t next_ = 0;
    ULONGLONG due_ = 0;
    int phase_ = 0, saved_ = 0;
    bool loaded_ = false, moved_ = false;
};
