#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include "../mods/announcements/embedded_browser.h"

// Hosts the real embedded page on a private desktop. A 100 pixel black square
// has to grow with the client area, exactly as the native page around it does.
namespace {
void Pump(DWORD duration) {
    const ULONGLONG end = GetTickCount64() + duration;
    while (GetTickCount64() < end) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        Sleep(10);
    }
}
SIZE BlackArea(HWND window) {
    RECT area{};
    GetClientRect(window, &area);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), area.right, -area.bottom, 1, 32, BI_RGB};
    void* bits = nullptr;
    const HDC screen = GetDC(window), memory = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    SIZE found{};
    if (bitmap) {
        const HGDIOBJ old = SelectObject(memory, bitmap);
        PatBlt(memory, 0, 0, area.right, area.bottom, WHITENESS);
        PrintWindow(window, memory, 2);
        GdiFlush();
        const auto* pixels = static_cast<const uint32_t*>(bits);
        LONG left = area.right, right = -1, top = area.bottom, bottom = -1;
        for (LONG y = 0; y < area.bottom; ++y) for (LONG x = 0; x < area.right; ++x)
            if ((pixels[y * area.right + x] & 0xFFFFFF) == 0) {
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
            }
        if (right >= left) found = {right - left + 1, bottom - top + 1};
        SelectObject(memory, old);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(window, screen);
    return found;
}
}

int main() {
    const HDESK desktop = CreateDesktopW(L"SDGO.PageScaleTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) return 2;
    WNDCLASSW type{};
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"SDGO.PageScaleTest";
    if (!RegisterClassW(&type)) return 3;
    const HWND parent = CreateWindowExW(0, type.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 1024, 768, nullptr, nullptr, type.hInstance, nullptr);
    uint32_t native[8]{};
    native[0] = reinterpret_cast<uint32_t>(parent);
    if (!parent || FAILED(announcement_browser::Create(native))) return 4;
    wchar_t folder[MAX_PATH]{}, file[MAX_PATH]{};
    GetTempPathW(MAX_PATH, folder);
    swprintf_s(file, L"%ssdgo-page-scale-%lu.html", folder, GetCurrentProcessId());
    FILE* page = nullptr;
    if (_wfopen_s(&page, file, L"wb") || !page) return 5;
    std::fputs("<!doctype html><meta http-equiv='X-UA-Compatible' content='IE=edge'><body style='margin:0;overflow:hidden'>"
               "<div style='margin:20px;width:100px;height:100px;background:#000'></div>", page);
    std::fclose(page);
    auto* browser = reinterpret_cast<IWebBrowser2*>(native[2]);
    VARIANT none{};
    const BSTR address = SysAllocString(file);
    browser->Navigate(address, &none, &none, &none, &none);
    SysFreeString(address);
    announcement_browser::Navigated(native);
    announcement_browser::Visible(native, true);
    int failures = 0;
    for (const SIZE size : {SIZE{1024, 768}, SIZE{2048, 1536}, SIZE{1280, 720}}) {
        MoveWindow(parent, 0, 0, size.cx, size.cy, TRUE);
        for (int turn = 0; turn < 25; ++turn) { announcement_browser::Follow(native); Pump(100); }
        RECT place{};
        GetWindowRect(announcement_browser::window, &place);
        MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&place), 2);
        const auto wanted = announcement_browser::Place(5, 203, 340, 390, size.cx, size.cy);
        const SIZE black = BlackArea(announcement_browser::window);
        const bool moved = place.left == wanted.x && place.top == wanted.y &&
            place.right - place.left == wanted.width && place.bottom - place.top == wanted.height;
        const bool scaled = std::abs(black.cx - wanted.zoom) <= 2 && std::abs(black.cy - wanted.zoom) <= 2;
        std::printf("client %ldx%ld: page %ldx%ld, zoom %d, square %ldx%ld%s\n", size.cx, size.cy, place.right - place.left,
            place.bottom - place.top, wanted.zoom, black.cx, black.cy, moved && scaled ? "" : " FAILED");
        failures += !moved || !scaled;
    }
    announcement_browser::Close();
    Pump(200);
    DeleteFileW(file);
    std::puts(failures ? "announcement page scale: failed" : "announcement page scale: passed");
    return failures ? 1 : 0;
}
