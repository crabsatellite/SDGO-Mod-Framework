#include "display_layout.h"
#include "display_choice.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <string>
#include "sdgo/sdgo_api.h"
#include "offscreen_msaa.h"
#include "lighting/scene.h"
#include "sprite_presentation.h"

namespace {

using RendererInit = bool(__thiscall*)(void*, HWND, int, int, bool, DWORD);
using RendererChange = bool(__thiscall*)(void*, bool, int, int, bool, bool);
using WindowPosition = decltype(&SetWindowPos);
using LoadOptions = void*(__thiscall*)(void*, uint8_t*);
using ApplyOptions = int(__thiscall*)(uint8_t*, uint8_t*);
using Singleton = void*(__cdecl*)();
using SetFullScreen = void(__thiscall*)(void*, bool);
using CameraProjection = void(__thiscall*)(void*, float, float, float, float);
using SelectResolution = void(__thiscall*)(void*, int);

const SdgoApi* hostApi;
SdgoMod* ownerMod;
void* configReturn;
void* mouseReturn;
RendererInit originalInit;
RendererChange originalChange;
WindowPosition originalPosition;
LoadOptions originalLoadOptions;
ApplyOptions originalApplyOptions;
Singleton nativeDocument;
Singleton nativeResources;
SetFullScreen nativeSetFullScreen;
SelectResolution nativeSelectResolution;
CameraProjection originalCameraProjection;
native_display::DisplayChoice choice;
std::wstring choiceFile;
std::wstring managerResolution;
uint8_t* application;
void* renderer;
HWND gameWindow;
bool placing;
bool menuCanvas = true;
constexpr int menuWidth = 1024;
constexpr int menuHeight = 768;

constexpr LONG framedStyle = 0x2c00000;  // The native window: caption, border, clipped children.

using Size = native_display::Extent;
Size preset{};
Size battleRender{};
RECT bounds{};
RECT displayBounds{};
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
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
    const RECT area = info.rcMonitor;
    const Size desktop{Width(area), Height(area)};
    if (desktop.width <= 0 || desktop.height <= 0) return false;
    if (choice.Framed()) {
        // An ordinary window with the size selected in the game. A larger
        // size keeps its proportions inside the usable part of the monitor.
        battleRender = {choice.width, choice.height};
        RECT frame{};
        AdjustWindowRect(&frame, framedStyle, FALSE);
        RECT work = info.rcWork;
        work.right -= Width(frame);
        work.bottom -= Height(frame);
        const bool fits = choice.width <= Width(work) && choice.height <= Height(work);
        displayBounds = Centered(work, fits ? battleRender : Fit(work, battleRender));
        OffsetRect(&displayBounds, -frame.left, -frame.top);
    } else if (choice.active && choice.fullscreen) {
        battleRender = {choice.width, choice.height};
        displayBounds = area;
    } else if (preset.width && !choice.active) {
        battleRender = preset;
        const bool fits = preset.width <= desktop.width && preset.height <= desktop.height;
        displayBounds = Centered(area, fits ? preset : Fit(area, preset));
    } else {
        // Keep the whole monitor even when the render target must be capped.
        displayBounds = area;
        // A DPI-virtualized window can report logical desktop dimensions.
        // The renderer uses display pixels. Window placement and input keep
        // using the coordinates Windows returned for this client.
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        const bool havePixels = EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)
            && mode.dmPelsWidth && mode.dmPelsHeight;
        battleRender = havePixels
            ? native_display::DesktopTarget(static_cast<int>(mode.dmPelsWidth), static_cast<int>(mode.dmPelsHeight))
            : native_display::DesktopTarget(desktop.width, desktop.height);
    }
    return !IsRectEmpty(&displayBounds);
}

void SelectCanvas(bool menu) {
    menuCanvas = menu;
    // Keep one physical target. Only the layout and its pointer mapping change.
    bounds = displayBounds;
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
        point->x = CanvasCoordinate(point->x, width, client.right);
        point->y = CanvasCoordinate(point->y, height, client.bottom);
        if (!menuCanvas) {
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

RECT WindowBounds() {
    RECT window = bounds;
    if (choice.Framed()) AdjustWindowRect(&window, framedStyle, FALSE);
    return window;
}

LONG WindowStyle(LONG old) {
    const LONG plain = old & ~static_cast<LONG>(WS_OVERLAPPEDWINDOW | WS_POPUP);
    return choice.Framed() ? plain | framedStyle : plain | static_cast<LONG>(WS_POPUP);
}

// A framed window stays where the player moved it as long as its size matches.
bool Placed(HWND window) {
    RECT current{};
    const RECT wanted = WindowBounds();
    if (!GetWindowRect(window, &current)) return false;
    if (choice.Framed())
        return Width(current) == Width(wanted) && Height(current) == Height(wanted);
    return EqualRect(&current, &wanted) != FALSE;
}

BOOL FillBounds(HWND window, HWND after, UINT flags) {
    placing = true;
    const LONG old = GetWindowLongW(window, GWL_STYLE);
    const LONG style = WindowStyle(old);
    const DWORD error = GetLastError();
    bool styled = true;
    if (style != old) {
        SetLastError(ERROR_SUCCESS);
        styled = SetWindowLongW(window, GWL_STYLE, style) || GetLastError() == ERROR_SUCCESS;
        if (styled) flags |= SWP_FRAMECHANGED;
    }
    SetLastError(error);
    flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
    if (choice.Framed() && Placed(window)) flags |= SWP_NOMOVE | SWP_NOSIZE;
    const RECT target = WindowBounds();
    const BOOL positioned = styled && originalPosition(window, after, target.left, target.top, Width(target), Height(target), flags);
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
        hostApi->Log(ownerMod, SDGO_LOG_INFO, "native display menu %dx%d in %s %dx%d; battle preset %dx%d",
            RenderWidth(), RenderHeight(), choice.Framed() ? "window" : "borderless", Width(bounds), Height(bounds), battleRender.width, battleRender.height);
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
    const LONG style = GetWindowLongW(gameWindow, GWL_STYLE);
    if (!IsIconic(gameWindow) && (!Placed(gameWindow) || WindowStyle(style) != style) &&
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
    hostApi->Log(ownerMod, SDGO_LOG_INFO, "native display %s %dx%d in %s %dx%d, force=%u result=%u state=%d request=%dx%d",
        menuCanvas ? "menu" : "battle", RenderWidth(), RenderHeight(), choice.Framed() ? "window" : "borderless", Width(bounds), Height(bounds),
        static_cast<unsigned>(force), static_cast<unsigned>(result), state, w, h);
    return result;
}

void __fastcall SetCameraProjection(void* camera, void*, float fov, float aspect, float nearPlane, float farPlane) {
    constexpr int loginState = 4;
    if (application && menuCanvas && Field<int>(0x4a0) == loginState) {
        const float wide = native_display::LoginFieldOfView(fov, aspect);
        static float reported = 0;
        if (wide != fov && reported != aspect) {
            reported = aspect;
            hostApi->Log(ownerMod, SDGO_LOG_INFO, "native display login camera %.4f to %.4f, aspect %.3f", fov, wide, aspect);
        }
        fov = wide;
    }
    originalCameraProjection(camera, fov, aspect, nearPlane, farPlane);
}

// The native fields always describe a borderless window. Show the options
// dialog what the player really has, then restore the fields.
void* __fastcall LoadGameOptions(void* self, void*, uint8_t* values) {
    if (!renderer || !application || values != application + 0x7c) return originalLoadOptions(self, values);
    const uint8_t fullscreen = Field<uint8_t>(0xa4), borderless = Field<uint8_t>(0x458);
    Field<uint8_t>(0xa4) = choice.active && choice.fullscreen;
    Field<uint8_t>(0x458) = !choice.active || choice.borderless;
    void* const result = originalLoadOptions(self, values);
    Field<uint8_t>(0xa4) = fullscreen;
    Field<uint8_t>(0x458) = borderless;
    return result;
}

int __fastcall ApplyGameOptions(uint8_t* dialog, void*, uint8_t* values) {
    if (!renderer || !application || values != application + 0x7c || !IsWindow(gameWindow))
        return originalApplyOptions(dialog, values);
    const bool fullscreen = dialog[0x94] != 0;
    const bool borderless = !fullscreen && dialog[0x448] != 0;
    const int level = *reinterpret_cast<const int*>(dialog + 0x84);
    const bool changed = level != Field<int>(0x94) ||
        fullscreen != (choice.active && choice.fullscreen) || borderless != (!choice.active || choice.borderless);
    // The original compares this field and would switch to exclusive mode.
    Field<uint8_t>(0xa4) = dialog[0x94];
    const int result = originalApplyOptions(dialog, values);
    if (!changed) {
        ApplyNativeLayout();
        return result;
    }
    // The original lookup writes the size of the selected entry here.
    nativeSelectResolution(nativeResources(), level);
    const native_display::DisplayChoice next{true, fullscreen, borderless, Field<int>(0x134), Field<int>(0x138)};
    const native_display::DisplayChoice previous = choice;
    const bool valid = native_display::ValidSize(next.width, next.height);
    if (valid) choice = next;
    if (!valid || !SelectBounds(gameWindow)) {
        choice = previous;
        SelectBounds(gameWindow);
        ApplyNativeLayout();
        hostApi->Log(ownerMod, SDGO_LOG_WARN, "native display kept its previous size; the selected entry %d is unavailable", level);
        return result;
    }
    ApplyNativeLayout();
    // Reuse the original interface rebuild around a renderer change.
    nativeSetFullScreen(nativeDocument(), false);
    const bool saved = native_display::SaveChoice(choiceFile, managerResolution.c_str(), choice);
    hostApi->Log(ownerMod, saved ? SDGO_LOG_INFO : SDGO_LOG_WARN,
        "native display option %s %dx%d in %dx%d, entry=%d saved=%d",
        choice.fullscreen ? "fullscreen" : choice.borderless ? "borderless" : "window",
        battleRender.width, battleRender.height, Width(bounds), Height(bounds), level, saved);
    return result;
}

} // namespace

namespace native_display {
IDirect3DDevice9* NativeDevice() {
    return renderer ? *reinterpret_cast<IDirect3DDevice9**>(static_cast<uint8_t*>(renderer) + 8) : nullptr;
}
}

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
    managerResolution.assign(value, value + strlen(value));
    choiceFile = std::wstring(api->ModDirectory(mod)) + L"\\..\\..\\local-state";
    CreateDirectoryW(choiceFile.c_str(), nullptr);
    choiceFile += L"\\native-display";
    CreateDirectoryW(choiceFile.c_str(), nullptr);
    choiceFile += L"\\game-options.ini";
    choice = native_display::LoadChoice(choiceFile, managerResolution.c_str());
    nativeDocument = reinterpret_cast<Singleton>(api->Symbol(mod, "native_display.game_document"));
    nativeResources = reinterpret_cast<Singleton>(api->Symbol(mod, "native_display.game_resources"));
    nativeSetFullScreen = reinterpret_cast<SetFullScreen>(api->Symbol(mod, "native_display.set_fullscreen"));
    nativeSelectResolution = reinterpret_cast<SelectResolution>(api->Symbol(mod, "native_display.select_resolution"));
    if (!nativeDocument || !nativeResources || !nativeSetFullScreen || !nativeSelectResolution) return 0;
    return native_display::InstallSprites(api, mod, hud) &&
        native_display::InstallLighting(api, mod, &menuCanvas, !strcmp(msaa, "off")) &&
        native_display::InstallOffscreenMsaa(api, mod, msaa) &&
        api->HookSite(mod, "native_display.video_config", reinterpret_cast<void*>(&ConfigSite), &configReturn) &&
        api->HookSite(mod, "native_display.mouse_client_point", reinterpret_cast<void*>(&MouseSite), &mouseReturn) &&
        api->HookCode(mod, "native_display.renderer_init", reinterpret_cast<void*>(&Init), reinterpret_cast<void**>(&originalInit)) &&
        api->HookCode(mod, "native_display.renderer_change", reinterpret_cast<void*>(&Change), reinterpret_cast<void**>(&originalChange)) &&
        api->HookCode(mod, "native_display.options_load", reinterpret_cast<void*>(&LoadGameOptions), reinterpret_cast<void**>(&originalLoadOptions)) &&
        api->HookCode(mod, "native_display.options_apply", reinterpret_cast<void*>(&ApplyGameOptions), reinterpret_cast<void**>(&originalApplyOptions)) &&
        api->HookCode(mod, "native_display.camera_projection", reinterpret_cast<void*>(&SetCameraProjection), reinterpret_cast<void**>(&originalCameraProjection)) &&
        api->HookImport(mod, "user32.dll", "SetWindowPos", reinterpret_cast<void*>(&Position), reinterpret_cast<void**>(&originalPosition));
}
