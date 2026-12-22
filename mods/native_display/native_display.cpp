#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numeric>
#include "sdgo/sdgo_api.h"
#include "offscreen_msaa.h"
#include "lighting/scene.h"
#include "sprite_presentation.h"

namespace {

using RendererInit = bool(__thiscall*)(void*, HWND, int, int, bool, DWORD);
using RendererChange = bool(__thiscall*)(void*, bool, int, int, bool, bool);
using WindowPosition = decltype(&SetWindowPos);

const SdgoApi* hostApi;
SdgoMod* ownerMod;
void* configReturn;
void* mouseReturn;
RendererInit originalInit;
RendererChange originalChange;
WindowPosition originalPosition;
uint8_t* application;
void* renderer;
HWND gameWindow;
bool placing;
bool menuCanvas = true;
constexpr int menuWidth = 1024;
constexpr int menuHeight = 768;

struct Size { int width, height; };
Size preset{};
Size battleRender{};
RECT bounds{};
RECT displayBounds{};
RECT menuViewport{};
int Width(const RECT& rect) { return rect.right - rect.left; }
int Height(const RECT& rect) { return rect.bottom - rect.top; }
int RenderWidth() { return menuCanvas ? menuWidth : battleRender.width; }
int RenderHeight() { return menuCanvas ? menuHeight : battleRender.height; }

RECT Centered(const RECT& area, Size size) {
    const LONG left = area.left + (Width(area) - size.width) / 2;
    const LONG top = area.top + (Height(area) - size.height) / 2;
    return {left, top, left + size.width, top + size.height};
}

Size Fit(const RECT& area, Size ratio) {
    const int common = std::gcd(ratio.width, ratio.height);
    const Size unit{ratio.width / common, ratio.height / common};
    const int count = std::min(Width(area) / unit.width, Height(area) / unit.height);
    return {unit.width * count, unit.height * count};
}

void __stdcall ObserveApplication(uint8_t* app) { application = app; }

__declspec(naked) void ConfigSite() {
    __asm { pushfd }
    __asm { pushad }
    __asm { push edi }
    __asm { call ObserveApplication }
    __asm { popad }
    __asm { popfd }
    __asm { jmp dword ptr [configReturn] }
}

bool SelectBounds(HWND window) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
    const RECT area = info.rcMonitor;
    const Size desktop{Width(area), Height(area)};
    if (desktop.width < menuWidth || desktop.height < menuHeight) return false;
    battleRender = preset.width ? preset : desktop;
    if (battleRender.width > 3840 || battleRender.height > 2160) return false;
    const bool fits = battleRender.width <= desktop.width && battleRender.height <= desktop.height;
    displayBounds = Centered(area, fits ? battleRender : Fit(area, battleRender));
    const RECT target{0, 0, battleRender.width, battleRender.height};
    menuViewport = Centered(target, Fit(target, {menuWidth, menuHeight}));
    return !IsRectEmpty(&displayBounds);
}

void SelectCanvas(bool menu) {
    menuCanvas = menu;
    // Keep one physical target. Only the layout and its pointer mapping change.
    bounds = displayBounds;
    native_display::SetMenuViewport(menu ? &menuViewport : nullptr);
    native_display::SetSpriteCanvas(battleRender.width, battleRender.height, !menu);
}

LONG CanvasCoordinate(LONG value, int logical, LONG actual) {
    const int64_t product = static_cast<int64_t>(value) * logical;
    return static_cast<LONG>((product < 0 ? product - actual + 1 : product) / actual);
}

void __stdcall MapRenderPoint(HWND window, POINT* point) {
    if (!gameWindow || window != gameWindow || !point) return;
    const DWORD error = GetLastError();
    RECT client{};
    if (GetClientRect(window, &client) && client.right > 0 && client.bottom > 0) {
        const int width = RenderWidth(), height = RenderHeight();
        if (menuCanvas) {
            // Map through the physical back buffer first. Points in the bars
            // remain outside the canvas, including just left of the origin.
            point->x = CanvasCoordinate(CanvasCoordinate(point->x, battleRender.width, client.right) -
                menuViewport.left, width, Width(menuViewport));
            point->y = CanvasCoordinate(CanvasCoordinate(point->y, battleRender.height, client.bottom) -
                menuViewport.top, height, Height(menuViewport));
        } else {
            point->x = CanvasCoordinate(point->x, width, client.right);
            point->y = CanvasCoordinate(point->y, height, client.bottom);
            const float scale = native_display::ResultScale();
            if (scale > 1) {
                point->x = width / 2 + static_cast<LONG>((point->x - width / 2) / scale);
                point->y = height / 2 + static_cast<LONG>((point->y - height / 2) / scale);
            }
        }
    }
    SetLastError(error);
}

__declspec(naked) void MouseSite() {
    __asm { pushfd }
    __asm { pushad }
    __asm { push edi }
    __asm { push ebx }
    __asm { call MapRenderPoint }
    __asm { popad }
    __asm { popfd }
    __asm { jmp dword ptr [mouseReturn] }
}

LRESULT CALLBACK RenderPointer(HWND window, UINT message, WPARAM keys, LPARAM position, UINT_PTR id, DWORD_PTR) {
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, &RenderPointer, id);
        if (window == gameWindow) {
            native_display::ReleaseArtwork();
            gameWindow = nullptr;
            renderer = nullptr;
        }
    }
    if (window == gameWindow && message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) {
        POINT point{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
        const bool screen = message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL;
        if (!screen || ScreenToClient(window, &point)) {
            MapRenderPoint(window, &point);
            if (!screen || ClientToScreen(window, &point)) position = MAKELPARAM(point.x, point.y);
        }
    }
    return DefSubclassProc(window, message, keys, position);
}

template<class T> T& Field(size_t offset) { return *reinterpret_cast<T*>(application + offset); }

void ApplyNativeLayout() {
    Field<int>(0x134) = RenderWidth();
    Field<int>(0x138) = RenderHeight();
    // The native battle HUD and pointer transforms use these coordinate
    // factors independently. In particular, (512,384) is the reticle centre.
    Field<float>(0x98) = static_cast<float>(RenderWidth()) / menuWidth;
    Field<float>(0x9c) = static_cast<float>(RenderHeight()) / menuHeight;
    Field<uint8_t>(0xa4) = 0;   // ScreenMode is windowed directly on the same monitor.
    Field<uint8_t>(0x140) = 0;  // GameMode also remains windowed.
    Field<uint8_t>(0x458) = 1;  // Follow the native borderless scene transition.
}

BOOL FillBounds(HWND window, HWND after, UINT flags) {
    placing = true;
    const LONG old = GetWindowLongW(window, GWL_STYLE);
    const LONG style = (old & ~static_cast<LONG>(WS_OVERLAPPEDWINDOW)) | static_cast<LONG>(WS_POPUP);
    const DWORD error = GetLastError();
    bool styled = true;
    if (style != old) {
        SetLastError(ERROR_SUCCESS);
        styled = SetWindowLongW(window, GWL_STYLE, style) || GetLastError() == ERROR_SUCCESS;
        if (styled) flags |= SWP_FRAMECHANGED;
    }
    SetLastError(error);
    const BOOL positioned = styled && originalPosition(window, after, bounds.left, bounds.top, Width(bounds), Height(bounds),
        flags & ~(SWP_NOMOVE | SWP_NOSIZE));
    if (!positioned && styled && style != old) {
        const DWORD failed = GetLastError();
        SetWindowLongW(window, GWL_STYLE, old);
        SetLastError(failed);
    }
    placing = false;
    return positioned;
}

BOOL WINAPI Position(HWND window, HWND after, int x, int y, int cx, int cy, UINT flags) {
    constexpr UINT noGeometry = SWP_NOMOVE | SWP_NOSIZE;
    if (gameWindow && window == gameWindow && !placing && !IsIconic(window) && (flags & noGeometry) != noGeometry) {
        if (FillBounds(window, after, flags)) return TRUE;
    }
    return originalPosition(window, after, x, y, cx, cy, flags);
}

bool __fastcall Init(void* self, void*, HWND window, int w, int h, bool vsync, DWORD flags) {
    if (!application || Field<HWND>(0x3c) != window || !IsWindow(window) || !SelectBounds(window) ||
        !SetWindowSubclass(window, &RenderPointer, 1, 0)) {
        hostApi->Log(ownerMod, SDGO_LOG_WARN, "native display could not bind the game window and a compatible monitor rectangle");
        return originalInit(self, window, w, h, vsync, flags);
    }
    SelectCanvas(true);
    if (!FillBounds(window, nullptr, SWP_NOACTIVATE | SWP_NOZORDER)) {
        RemoveWindowSubclass(window, &RenderPointer, 1);
        return originalInit(self, window, w, h, vsync, flags);
    }
    gameWindow = window;
    ApplyNativeLayout();
    const bool initialized = originalInit(self, window, battleRender.width, battleRender.height, vsync, flags & ~1u);
    if (initialized) {
        renderer = self;
        hostApi->Log(ownerMod, SDGO_LOG_INFO, "native display menu %dx%d in borderless %dx%d; battle preset %dx%d",
            RenderWidth(), RenderHeight(), Width(bounds), Height(bounds), battleRender.width, battleRender.height);
    }
    return initialized;
}

bool __fastcall Change(void* self, void*, bool windowed, int w, int h, bool vsync, bool force) {
    if (!renderer || self != renderer || !IsWindow(gameWindow) || placing)
        return originalChange(self, windowed, w, h, vsync, force);
    const bool previous = menuCanvas;
    const int state = Field<int>(0x4a0);
    // Entering combat (state 21) may itself request 1024x768. On the way
    // out the renderer restores the menu *before* the app leaves state 22.
    const bool returningToMenu=w == menuWidth && h == menuHeight && state != 21;
    if (returningToMenu && !previous && native_display::frameEvents.lost)
        native_display::frameEvents.lost();
    SelectCanvas(returningToMenu);
    RECT current{};
    if (!IsIconic(gameWindow) &&
        (!GetWindowRect(gameWindow, &current) || !EqualRect(&current, &bounds) ||
         (GetWindowLongW(gameWindow, GWL_STYLE) & WS_OVERLAPPEDWINDOW)) &&
        !FillBounds(gameWindow, nullptr, SWP_NOACTIVATE | SWP_NOZORDER)) {
        SelectCanvas(previous);
        return originalChange(self, windowed, w, h, vsync, force);
    }
    ApplyNativeLayout();
    const bool result = originalChange(self, true, battleRender.width, battleRender.height, vsync, force);
    if (!result) {
        SelectCanvas(previous);
        ApplyNativeLayout();
    }
    hostApi->Log(ownerMod, SDGO_LOG_INFO, "native display %s %dx%d in borderless %dx%d, force=%u result=%u state=%d request=%dx%d",
        menuCanvas ? "menu" : "battle", RenderWidth(), RenderHeight(), Width(bounds), Height(bounds),
        static_cast<unsigned>(force), static_cast<unsigned>(result), state, w, h);
    return result;
}

} // namespace

SDGO_MOD_ENTRY {
    hostApi = api;
    ownerMod = mod;
    char value[16]{};
    api->SettingString(mod, "Resolution", "desktop", value, sizeof(value));
    if (!strcmp(value, "1080p")) preset = {1920, 1080};
    else if (!strcmp(value, "1440p")) preset = {2560, 1440};
    else if (!strcmp(value, "2160p")) preset = {3840, 2160};
    else if (strcmp(value, "desktop")) return 0;
    char hud[16]{};
    api->SettingString(mod, "HudScale", "auto", hud, sizeof(hud));
    char msaa[16]{};
    api->SettingString(mod, "Msaa", "off", msaa, sizeof(msaa));
    if (api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) || !api->HookSite) return 0;
    return native_display::InstallSprites(api, mod, hud) &&
        native_display::InstallLighting(api, mod, &menuCanvas, !strcmp(msaa, "off")) &&
        native_display::InstallOffscreenMsaa(api, mod, msaa) &&
        api->HookSite(mod, "native_display.video_config", reinterpret_cast<void*>(&ConfigSite), &configReturn) &&
        api->HookSite(mod, "native_display.mouse_client_point", reinterpret_cast<void*>(&MouseSite), &mouseReturn) &&
        api->HookCode(mod, "native_display.renderer_init", reinterpret_cast<void*>(&Init), reinterpret_cast<void**>(&originalInit)) &&
        api->HookCode(mod, "native_display.renderer_change", reinterpret_cast<void*>(&Change), reinterpret_cast<void**>(&originalChange)) &&
        api->HookImport(mod, "user32.dll", "SetWindowPos", reinterpret_cast<void*>(&Position), reinterpret_cast<void**>(&originalPosition));
}
