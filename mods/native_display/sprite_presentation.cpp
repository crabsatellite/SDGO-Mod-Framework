#include "sprite_presentation.h"
#include "artwork.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>
#include "display_layout.h"

namespace native_display {
namespace {
using SpriteDraw = HRESULT (WINAPI*)(void*, IDirect3DTexture9*, const RECT*, const D3DVECTOR*, const D3DVECTOR*, D3DCOLOR);
using GetTransform = HRESULT (WINAPI*)(void*, D3DMATRIX*);
using SetTransform = HRESULT (WINAPI*)(void*, const D3DMATRIX*);
using HudRender = void (__thiscall*)(void*);

SpriteDraw nativeDraw;
GetTransform getTransform;
SetTransform setTransform;
HudRender nativeSpriteRender;
void* spriteBindReturn;
std::array<HudRender, 8> nativeHud{};
thread_local unsigned hudDepth = 0;
bool hasArtwork = false;
float configuredScale = 0;
float hudScale = 1;
float promptScale = 1;
int width = 0, height = 0;
bool inBattle = false, showingResults = false;
float scaleX = 1, scaleY = 1, shiftX = 0, shiftY = 0;
bool TransformCanvas() { return scaleX != 1 || scaleY != 1 || shiftX != 0 || shiftY != 0; }
void SetComposition(bool menu) {
    if (menu) {
        // The menu has a fixed design grid. Map both edges on each axis,
        // including sprite atlases, text and model preview viewports.
        scaleX = width / 1024.f;
        scaleY = height / 768.f;
        shiftX = shiftY = 0;
    } else {
        scaleX = scaleY = std::min(width / 1024.f, height / 768.f);
        shiftX = width * .5f * (1 - scaleX);
        shiftY = height * .5f * (1 - scaleY);
    }
}
void* originalResultUpdate;
using Viewport = int(__thiscall*)(void*, int, int, int, int);
Viewport originalViewport;
const SdgoApi* displayApi;
SdgoMod* displayMod;

using Bytes = const unsigned char*;
HudRender nativeDialog;
std::wstring_view ControlName(Bytes control) {
    const auto* name = control + 0x118;
    const auto length = *reinterpret_cast<const unsigned*>(name + 16);
    const auto capacity = *reinterpret_cast<const unsigned*>(name + 20);
    const auto* chars = capacity < 8 ? reinterpret_cast<const wchar_t*>(name)
                                     : *reinterpret_cast<const wchar_t* const*>(name);
    return chars && length && length <= capacity && length <= 64
        ? std::wstring_view(chars, length) : std::wstring_view{};
}

void __fastcall RenderDialog(void* self, void*) {
    const auto* fields = static_cast<Bytes>(self);
    if (!inBattle || showingResults || !fields[0x162] || TransformCanvas() || promptScale <= 1) {
        nativeDialog(self);
        return;
    }
    // Several different resources use "Dlg" as the root name. Match
    // their native child controls, never a screen position or a caption.
    const auto head = *reinterpret_cast<const Bytes*>(fields + 0x23C);
    bool tip = false, gauge = false, countdown = false, keyC = false, keyV = false;
    if (head) {
        auto node = *reinterpret_cast<const Bytes*>(head);
        for (int i = 0; node && node != head && i < 48; ++i) {
            const auto child = *reinterpret_cast<const Bytes*>(node + 8);
            node = *reinterpret_cast<const Bytes*>(node);
            if (!child) continue;
            const auto name = ControlName(child);
            if (name == L"TipStatic") tip = true;
            else if (name == L"RespawnGageIcon0") gauge = true;
            else if (name == L"RespawnStatic") countdown = true;
            else if (name == L"CIcon") keyC = true;
            else if (name == L"VIcon") keyV = true;
            if (tip || (gauge && countdown) || (keyC && keyV)) break;
        }
    }
    float ax = 0, ay = 0;
    if (tip) ay = static_cast<float>(height);
    else if (gauge && countdown) ax = width * .5f;
    else if (keyC && keyV) ay = height * .5f;
    else {
        nativeDialog(self);
        return;
    }
    scaleX = scaleY = promptScale;
    shiftX = ax * (1 - promptScale);
    shiftY = ay * (1 - promptScale);
    nativeDialog(self);
    scaleX = scaleY = 1;
    shiftX = shiftY = 0;
}

void __stdcall EnterResult() {
    if (inBattle && !showingResults) {
        showingResults = true;
        SetComposition(false);
        displayApi->Log(displayMod, SDGO_LOG_INFO, "native display results scale %.3f", scaleX);
    }
}

// The native update is also scheduled before the battle ends. Only the
// active result path after both visibility checks owns the scene.
__declspec(naked) void UpdateResult() {
    __asm { pushfd }
    __asm { pushad }
    __asm { mov ebx, esp }
    __asm { sub esp, 0x210 }
    __asm { and esp, 0xfffffff0 }
    __asm { fxsave [esp] }
    __asm { call EnterResult }
    __asm { fxrstor [esp] }
    __asm { mov esp, ebx }
    __asm { popad }
    __asm { popfd }
    __asm { jmp dword ptr [originalResultUpdate] }
}

int __fastcall PreviewViewport(void* self, void*, int x, int y, int w, int h) {
    if (TransformCanvas() && w > 0 && h > 0) {
        const int nx = static_cast<int>(std::round(x * scaleX + shiftX));
        const int ny = static_cast<int>(std::round(y * scaleY + shiftY));
        const int nw = static_cast<int>(std::round(w * scaleX));
        const int nh = static_cast<int>(std::round(h * scaleY));
        if (nx >= 0 && ny >= 0 && nx + nw <= width && ny + nh <= height)
            return originalViewport(self, nx, ny, nw, nh);
    }
    return originalViewport(self, x, y, w, h);
}

struct SpriteBinding {
    IDirect3DDevice9* device = nullptr;
    IDirect3DTexture9* original = nullptr;
    D3DMATRIX projection{};
    bool scaled = false;
};
thread_local SpriteBinding* currentBinding;

void ScaleProjection(D3DMATRIX& projection) {
    for (auto& row : projection.m) {
        row[0] = row[0] * scaleX + row[3] * (scaleX - 1 + 2 * shiftX / width);
        row[1] = row[1] * scaleY + row[3] * (1 - scaleY - 2 * shiftY / height);
    }
}

// Plain rectangles, such as the caret of an edit box and a control's own
// frame, bypass both sprite paths and use the current projection directly.
class RectangleScale {
public:
    RectangleScale() {
        auto* device = TransformCanvas() ? NativeDevice() : nullptr;
        if (!device || FAILED(device->GetTransform(D3DTS_PROJECTION, &projection_))) return;
        auto scaled = projection_;
        ScaleProjection(scaled);
        if (SUCCEEDED(device->SetTransform(D3DTS_PROJECTION, &scaled))) device_ = device;
    }
    ~RectangleScale() { if (device_) device_->SetTransform(D3DTS_PROJECTION, &projection_); }
    RectangleScale(const RectangleScale&) = delete;
    RectangleScale& operator=(const RectangleScale&) = delete;
private:
    IDirect3DDevice9* device_ = nullptr;
    D3DMATRIX projection_{};
};
using ControlRectangle = void(__thiscall*)(void*, const RECT*, float, float, float, DWORD, int);
using CaretRectangle = void(__thiscall*)(void*, const RECT*, float, float, float, DWORD);
ControlRectangle nativeRectangle;
CaretRectangle nativeCaret;
void __fastcall DrawRectangle(void* self, void*, const RECT* rect, float x, float y, float z, DWORD color, int alpha) {
    RectangleScale scale;
    nativeRectangle(self, rect, x, y, z, color, alpha);
}
void __fastcall DrawCaret(void* self, void*, const RECT* rect, float x, float y, float z, DWORD color) {
    RectangleScale scale;
    nativeCaret(self, rect, x, y, z, color);
}

Replacement LookupArtwork(IDirect3DTexture9* texture, const D3DSURFACE_DESC& description) {
    try {
        return FindArtwork(texture, description);
    } catch (const std::bad_alloc&) {
        return {};
    }
}

void __stdcall ReplaceNativeBinding(void** args) {
    if (!currentBinding) return;
    auto* device = static_cast<IDirect3DDevice9*>(args[0]);
    if (TransformCanvas() && SUCCEEDED(device->GetTransform(D3DTS_PROJECTION, &currentBinding->projection))) {
        // Native result panels use a world-space sprite, whereas text uses
        // D3DXSprite. Scale its clip-space coordinates about screen centre.
        auto scaled = currentBinding->projection;
        ScaleProjection(scaled);
        if (SUCCEEDED(device->SetTransform(D3DTS_PROJECTION, &scaled))) {
            currentBinding->device = device;
            currentBinding->scaled = true;
        }
    }
    if (!hasArtwork || !args[2]) return;
    auto* texture = static_cast<IDirect3DTexture9*>(args[2]);
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->GetLevelDesc(0, &desc))) return;
    const auto replacement = LookupArtwork(texture, desc);
    if (!replacement.texture) return;
    currentBinding->device = static_cast<IDirect3DDevice9*>(args[0]);
    currentBinding->original = texture;
    args[2] = replacement.texture;
}

__declspec(naked) void SpriteBind() {
    __asm { pushfd }
    __asm { pushad }
    __asm { mov ebx, esp }
    __asm { sub esp, 0x210 }
    __asm { and esp, 0xfffffff0 }
    __asm { fxsave [esp] }
    __asm { lea eax, [ebx+36] }
    __asm { push eax }
    __asm { call ReplaceNativeBinding }
    __asm { fxrstor [esp] }
    __asm { mov esp, ebx }
    __asm { popad }
    __asm { popfd }
    __asm { jmp dword ptr [spriteBindReturn] }
}

void __fastcall RenderNativeSprite(void* self, void*) {
    if (!TransformCanvas() && !hasArtwork) { nativeSpriteRender(self); return; }
    SpriteBinding binding;
    SpriteBinding* previous = currentBinding;
    currentBinding = &binding;
    nativeSpriteRender(self);
    currentBinding = previous;
    if (binding.scaled) binding.device->SetTransform(D3DTS_PROJECTION, &binding.projection);
    if (binding.original) binding.device->SetTexture(0, binding.original);
}

template<size_t Mode> void __fastcall RenderHud(void* self, void*) {
    struct Scope {
        Scope() { ++hudDepth; }
        ~Scope() { --hudDepth; }
    } scope;
    nativeHud[Mode](self);
}

struct HudHook {
    const char* symbol;
    void* detour;
};
const HudHook hudHooks[] = {
    {"native_display.hud_team", reinterpret_cast<void*>(&RenderHud<0>)},
    {"native_display.hud_deathmatch", reinterpret_cast<void*>(&RenderHud<1>)},
    {"native_display.hud_mission", reinterpret_cast<void*>(&RenderHud<2>)},
    {"native_display.hud_grid", reinterpret_cast<void*>(&RenderHud<3>)},
    {"native_display.hud_leader", reinterpret_cast<void*>(&RenderHud<4>)},
    {"native_display.hud_base", reinterpret_cast<void*>(&RenderHud<5>)},
    {"native_display.hud_observer", reinterpret_cast<void*>(&RenderHud<6>)},
    {"native_display.hud_deathmatch_observer", reinterpret_cast<void*>(&RenderHud<7>)},
};
static_assert(std::size(hudHooks) == nativeHud.size());

bool ApplyHud(D3DMATRIX& transform, const RECT& source, const D3DVECTOR& center, const D3DVECTOR& position) {
    // The original sprite render roots contain both HUD and transient overlays.
    // Only the fixed HUD screen bands use the larger scale.
    if (transform._14 != 0 || transform._24 != 0 || transform._34 != 0 || transform._44 != 1)
        return false;
    const float w = static_cast<float>(source.right) - source.left;
    const float h = static_cast<float>(source.bottom) - source.top;
    if (w <= 0 || h <= 0) return false;
    const float x = position.x - center.x + w * .5f;
    const float y = position.y - center.y + h * .5f;
    const float z = position.z - center.z;
    const float cx = x * transform._11 + y * transform._21 + z * transform._31 + transform._41;
    const float cy = x * transform._12 + y * transform._22 + z * transform._32 + transform._42;
    const float spanX = std::abs(w * transform._11) + std::abs(h * transform._21);
    const float spanY = std::abs(w * transform._12) + std::abs(h * transform._22);
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(spanX) || !std::isfinite(spanY) ||
        spanX > width * .48f || spanY > height * .46f) return false;
    const float u = cx / width, v = cy / height;
    float ax = width * .5f, ay = height * .5f;
    if (v >= -.02f && v < .64f && u >= -.02f && u < .28f) {
        // A full player list extends below the top status band.
        ax = 0;
        ay = 0;
    } else if (v >= -.02f && v < .34f && u >= .28f && u <= 1.02f) {
        ax = u > .72f ? static_cast<float>(width) : ax;
        ay = 0;
    } else if (v > .72f && v <= 1.02f && u > .24f && u < .76f) {
        ay = static_cast<float>(height);
    } else if (std::abs(u - .5f) > .04f || std::abs(v - .5f) > .07f) {
        return false;
    }
    for (auto& row : transform.m) {
        row[0] *= hudScale;
        row[1] *= hudScale;
    }
    transform._41 += ax * (1 - hudScale);
    transform._42 += ay * (1 - hudScale);
    return true;
}

HRESULT WINAPI Draw(void* sprite, IDirect3DTexture9* texture, const RECT* source,
                    const D3DVECTOR* center, const D3DVECTOR* position, D3DCOLOR color) {
    const bool scaleHud = hudDepth && hudScale > 1;
    if ((!scaleHud && !hasArtwork && !TransformCanvas()) || !texture)
        return nativeDraw(sprite, texture, source, center, position, color);
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->GetLevelDesc(0, &desc)))
        return nativeDraw(sprite, texture, source, center, position, color);
    const RECT full{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
    const RECT rect = source ? *source : full;
    const D3DVECTOR pivot = center ? *center : D3DVECTOR{};
    const D3DVECTOR location = position ? *position : D3DVECTOR{};
    Replacement artwork{};
    if (hasArtwork && rect.left >= 0 && rect.top >= 0 && rect.right <= full.right &&
        rect.bottom <= full.bottom && rect.right > rect.left && rect.bottom > rect.top) {
        artwork = LookupArtwork(texture, desc);
    }
    if (!scaleHud && !artwork.texture && !TransformCanvas())
        return nativeDraw(sprite, texture, source, center, position, color);
    D3DMATRIX current{};
    if (FAILED(getTransform(sprite, &current)))
        return nativeDraw(sprite, texture, source, center, position, color);
    D3DMATRIX hud = current;
    bool enlarged = false;
    if (TransformCanvas()) {
        for (auto& row : hud.m) { row[0] *= scaleX; row[1] *= scaleY; }
        hud._41 += shiftX;
        hud._42 += shiftY;
        enlarged = true;
    } else if (scaleHud) enlarged = ApplyHud(hud, rect, pivot, location);
    if (!enlarged && !artwork.texture)
        return nativeDraw(sprite, texture, source, center, position, color);

    HRESULT result = E_FAIL;
    if (artwork.texture) {
        D3DMATRIX replaced = hud;
        const LONG factor = static_cast<LONG>(artwork.factor);
        for (size_t j = 0; j < 4; ++j) {
            replaced.m[0][j] /= factor;
            replaced.m[1][j] /= factor;
        }
        const RECT crop{rect.left * factor, rect.top * factor, rect.right * factor, rect.bottom * factor};
        const D3DVECTOR highPivot{pivot.x * factor, pivot.y * factor, pivot.z};
        const D3DVECTOR highPosition{location.x * factor, location.y * factor, location.z};
        if (SUCCEEDED(setTransform(sprite, &replaced))) {
            result = nativeDraw(sprite, artwork.texture, &crop, &highPivot, &highPosition, color);
        }
    }
    if (FAILED(result)) {
        setTransform(sprite, &hud);
        result = nativeDraw(sprite, texture, source, center, position, color);
    }
    setTransform(sprite, &current);
    return result;
}
} // namespace

float ResultScale() { return scaleX; }

void SetSpriteCanvas(int w, int h, bool battle) {
    inBattle = battle;
    showingResults = false;
    scaleX = scaleY = 1;
    shiftX = shiftY = 0;
    width = w;
    height = h;
    if (!battle) SetComposition(true);
    // Native HUD art already grows with the game. Dialog text stays at
    // its original pixel size and needs a separate automatic multiplier.
    hudScale = battle ? (configuredScale > 0 ? configuredScale : std::max(1.f, h / 1440.f)) : 1;
    promptScale = battle ? (configuredScale > 0 ? configuredScale : AutoHud(w, h)) : 1;
}

bool InstallSprites(const SdgoApi* api, SdgoMod* mod, const char* setting) {
    if (!strcmp(setting, "off")) configuredScale = 1;
    else if (!strcmp(setting, "125%")) configuredScale = 1.25f;
    else if (!strcmp(setting, "150%")) configuredScale = 1.5f;
    else if (strcmp(setting, "auto")) return false;
    hasArtwork = ScanArtwork(api, mod);
    displayApi = api;
    displayMod = mod;
    if (!api->HookSite(mod, "native_display.result_unit_update", reinterpret_cast<void*>(&UpdateResult),
                       reinterpret_cast<void**>(&originalResultUpdate)) ||
        !api->HookCode(mod, "native_display.preview_viewport", reinterpret_cast<void*>(&PreviewViewport),
                       reinterpret_cast<void**>(&originalViewport))) return false;

    if (!api->HookCode(mod, "native_display.control_rectangle", reinterpret_cast<void*>(&DrawRectangle),
                       reinterpret_cast<void**>(&nativeRectangle)) ||
        !api->HookCode(mod, "native_display.caret_rectangle", reinterpret_cast<void*>(&DrawCaret),
                       reinterpret_cast<void**>(&nativeCaret))) return false;

    getTransform = reinterpret_cast<GetTransform>(api->Symbol(mod, "native_display.sprite_get_transform"));
    setTransform = reinterpret_cast<SetTransform>(api->Symbol(mod, "native_display.sprite_set_transform"));
    if (!getTransform || !setTransform ||
        !api->HookCode(mod, "native_display.sprite_draw", reinterpret_cast<void*>(&Draw),
                       reinterpret_cast<void**>(&nativeDraw))) return false;
    // CSprite uses normalized UV coordinates in its vertex buffer. Swap only
    // the stage-0 texture in this draw and restore the original after it.
    if (!api->HookCode(mod, "native_display.atlas_render", reinterpret_cast<void*>(&RenderNativeSprite),
                        reinterpret_cast<void**>(&nativeSpriteRender)) ||
         !api->HookSite(mod, "native_display.atlas_bind", reinterpret_cast<void*>(&SpriteBind), &spriteBindReturn))
        return false;
    if (configuredScale != 1 && !api->HookCode(mod, "native_display.dialog_render",
            reinterpret_cast<void*>(&RenderDialog), reinterpret_cast<void**>(&nativeDialog))) return false;
    if (configuredScale != 1)
        for (size_t i = 0; i < nativeHud.size(); ++i)
            if (!api->HookCode(mod, hudHooks[i].symbol, hudHooks[i].detour,
                               reinterpret_cast<void**>(&nativeHud[i]))) return false;
    return true;
}
} // namespace native_display
