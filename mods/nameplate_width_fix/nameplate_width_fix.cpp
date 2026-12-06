#include <windows.h>
#include <d3d9.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "nameplate_width_policy.h"
#include "sdgo/nameplate_width_observer.h"
#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "nameplate_width_fix requires x86 host");
static_assert(sizeof(std::wstring) == 24, "native MSVC x86 std::wstring size changed");

constexpr std::size_t kTextTextureDeviceTexOffset = 0x14;
constexpr std::size_t kTextTextureFlagAOffset = 0x34;
constexpr std::size_t kTextTextureFlagBOffset = 0x38;
constexpr std::size_t kTextTextureFormatOffset = 0x3C;
constexpr std::size_t kTextTextureWidthOffset = 0x4C;
constexpr std::size_t kTextTextureHeightOffset = 0x50;
constexpr std::size_t kRendererDeviceOffset = 0x08;
constexpr std::uint32_t kMaxMeasuredChars = 512u;

using TextTextureCreateFn = std::uint8_t(__thiscall*)(void*, HFONT, const void*);
using BillboardInitFn = std::uint8_t(__thiscall*)(void*,
                                                  std::uint32_t,
                                                  float,
                                                  float,
                                                  float,
                                                  float,
                                                  float,
                                                  float,
                                                  std::uint32_t,
                                                  const void*);
using TextureLookupFn = const std::uint8_t*(__cdecl*)(std::uint32_t);

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
TextTextureCreateFn g_originalCreate = nullptr;
BillboardInitFn g_originalInitBillboard = nullptr;
TextureLookupFn g_textureLookup = nullptr;
const void* g_textTextureVtable = nullptr;
void** g_rendererSingleton = nullptr;

SRWLOCK g_statusLock = SRWLOCK_INIT;
SdgoNameplateWidthStatusV1 g_status{
    sizeof(SdgoNameplateWidthStatusV1),
    SDGO_NAMEPLATE_WIDTH_STATUS_VERSION,
    0, 0, 0, 0, 0, 0, 0, 0};

struct NativeWStringView {
    const wchar_t* data = nullptr;
    std::uint32_t length = 0;
};

template <class T>
T ReadField(const void* base, std::size_t offset) noexcept {
    T value{};
    std::memcpy(&value, static_cast<const std::uint8_t*>(base) + offset, sizeof(value));
    return value;
}

template <class T>
void WriteField(void* base, std::size_t offset, T value) noexcept {
    std::memcpy(static_cast<std::uint8_t*>(base) + offset, &value, sizeof(value));
}

bool TryReadWString(const void* textObj, NativeWStringView* output) noexcept {
    if (!textObj || !output) return false;
    __try {
        const auto size = ReadField<std::uint32_t>(textObj, 0x10);
        const auto capacity = ReadField<std::uint32_t>(textObj, 0x14);
        if (size == 0 || size > capacity || size > kMaxMeasuredChars) return false;
        const wchar_t* ptr = capacity < 8u
            ? reinterpret_cast<const wchar_t*>(textObj)
            : ReadField<const wchar_t*>(textObj, 0x00);
        if (!ptr) return false;
        // Touch the last code unit to ensure the caller buffer is readable before GDI uses it.
        volatile wchar_t probe = ptr[size - 1];
        (void)probe;
        output->data = ptr;
        output->length = size;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

IDirect3DDevice9* TryReadDevice() noexcept {
    if (!g_rendererSingleton) return nullptr;
    __try {
        auto* renderer = static_cast<const std::uint8_t*>(*g_rendererSingleton);
        if (!renderer) return nullptr;
        return ReadField<IDirect3DDevice9*>(renderer, kRendererDeviceOffset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool TryReadTextTextureInfo(std::uint32_t texId,
                            std::uint32_t* outWidth,
                            std::uint32_t* outHeight) noexcept {
    if (!g_textureLookup || !g_textTextureVtable || !outWidth || !outHeight) return false;
    __try {
        const std::uint8_t* tex = g_textureLookup(texId);
        if (!tex) return false;
        const void* vtable = ReadField<const void*>(tex, 0x00);
        if (vtable != g_textTextureVtable) return false;
        *outWidth = ReadField<std::uint32_t>(tex, kTextTextureWidthOffset);
        *outHeight = ReadField<std::uint32_t>(tex, kTextTextureHeightOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int MeasureSingleLineWidth(HFONT font, const NativeWStringView& view) noexcept {
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return 0;
    HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    RECT rc{0, 0, 0, 0};
    const int drawn = DrawTextW(
        dc,
        view.data,
        static_cast<int>(view.length),
        &rc,
        DT_CALCRECT | DT_SINGLELINE);
    if (oldFont) SelectObject(dc, oldFont);
    DeleteDC(dc);
    return drawn > 0 ? static_cast<int>(rc.right - rc.left) : 0;
}

bool CommitWidenedTexture(void* textTextureObj,
                          IDirect3DTexture9* dstTex,
                          std::uint32_t texWidth) noexcept {
    D3DSURFACE_DESC desc{};
    if (FAILED(dstTex->GetLevelDesc(0, &desc))) {
        desc.Format = D3DFMT_A8R8G8B8;
        desc.Width = texWidth;
        desc.Height = sdgo::nameplate_width::kNativeTextureHeight;
    }
    __try {
        auto* existing = ReadField<IDirect3DTexture9*>(
            textTextureObj, kTextTextureDeviceTexOffset);
        if (existing) existing->Release();
        WriteField(textTextureObj, kTextTextureDeviceTexOffset, dstTex);
        WriteField<std::uint32_t>(textTextureObj, kTextTextureFlagAOffset, 1u);
        WriteField<std::uint32_t>(textTextureObj, kTextTextureFlagBOffset, 1u);
        WriteField<std::uint32_t>(
            textTextureObj, kTextTextureFormatOffset, static_cast<std::uint32_t>(desc.Format));
        WriteField<std::uint32_t>(textTextureObj, kTextTextureWidthOffset, desc.Width);
        WriteField<std::uint32_t>(textTextureObj, kTextTextureHeightOffset, desc.Height);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool BuildWidenedTexture(void* textTextureObj,
                         HFONT font,
                         const NativeWStringView& view,
                         int measuredPx,
                         std::uint32_t* outFinalWidth) noexcept {
    IDirect3DDevice9* device = TryReadDevice();
    if (!device) return false;

    D3DCAPS9 caps{};
    std::uint32_t maxWidth = sdgo::nameplate_width::kMaxWidenedTextureWidth;
    if (SUCCEEDED(device->GetDeviceCaps(&caps)) && caps.MaxTextureWidth > 0u) {
        maxWidth = caps.MaxTextureWidth;
    }
    const std::uint32_t texWidth =
        sdgo::nameplate_width::SelectTextureWidth(measuredPx, maxWidth);
    if (outFinalWidth) *outFinalWidth = texWidth;
    if (texWidth <= sdgo::nameplate_width::kNativeTextureWidth) {
        return false;
    }

    IDirect3DTexture9* dstTex = nullptr;
    IDirect3DTexture9* stageTex = nullptr;
    IDirect3DSurface9* surface = nullptr;
    HDC surfaceDc = nullptr;
    HGDIOBJ oldFont = nullptr;
    bool stageLocked = false;
    bool dstLocked = false;
    bool committed = false;

    auto cleanup = [&]() noexcept {
        if (dstLocked && dstTex) dstTex->UnlockRect(0);
        if (stageLocked && stageTex) stageTex->UnlockRect(0);
        if (surfaceDc && surface) {
            if (oldFont) SelectObject(surfaceDc, oldFont);
            surface->ReleaseDC(surfaceDc);
        }
        if (surface) surface->Release();
        if (stageTex) stageTex->Release();
        if (dstTex) dstTex->Release();
    };

    if (FAILED(device->CreateTexture(
            texWidth,
            sdgo::nameplate_width::kNativeTextureHeight,
            1,
            0,
            D3DFMT_A8R8G8B8,
            D3DPOOL_MANAGED,
            &dstTex,
            nullptr)) || !dstTex) {
        cleanup();
        return false;
    }
    if (FAILED(device->CreateTexture(
            texWidth,
            sdgo::nameplate_width::kNativeTextureHeight,
            1,
            0,
            D3DFMT_X8R8G8B8,
            D3DPOOL_MANAGED,
            &stageTex,
            nullptr)) || !stageTex) {
        cleanup();
        return false;
    }

    D3DLOCKED_RECT stageRect{};
    if (FAILED(stageTex->LockRect(0, &stageRect, nullptr, 0)) ||
        !stageRect.pBits ||
        stageRect.Pitch < static_cast<INT>(texWidth * sizeof(std::uint32_t))) {
        cleanup();
        return false;
    }
    stageLocked = true;
    for (std::uint32_t y = 0; y < sdgo::nameplate_width::kNativeTextureHeight; ++y) {
        auto* row = reinterpret_cast<std::uint32_t*>(
            static_cast<std::uint8_t*>(stageRect.pBits) + y * stageRect.Pitch);
        for (std::uint32_t x = 0; x < texWidth; ++x) {
            row[x] = 0xFF000000u;
        }
    }
    stageTex->UnlockRect(0);
    stageLocked = false;

    if (FAILED(stageTex->GetSurfaceLevel(0, &surface)) || !surface) {
        cleanup();
        return false;
    }
    if (FAILED(surface->GetDC(&surfaceDc)) || !surfaceDc) {
        cleanup();
        return false;
    }
    if (font) oldFont = SelectObject(surfaceDc, font);
    SetBkMode(surfaceDc, TRANSPARENT);
    SetTextColor(surfaceDc, RGB(255, 255, 255));
    RECT drawRc{0, 0, static_cast<LONG>(texWidth),
                static_cast<LONG>(sdgo::nameplate_width::kNativeTextureHeight)};
    const int drawn = DrawTextW(
        surfaceDc,
        view.data,
        static_cast<int>(view.length),
        &drawRc,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (oldFont) {
        SelectObject(surfaceDc, oldFont);
        oldFont = nullptr;
    }
    surface->ReleaseDC(surfaceDc);
    surfaceDc = nullptr;
    surface->Release();
    surface = nullptr;
    if (drawn <= 0) {
        cleanup();
        return false;
    }

    D3DLOCKED_RECT dstRect{};
    if (FAILED(stageTex->LockRect(0, &stageRect, nullptr, 0)) ||
        !stageRect.pBits ||
        stageRect.Pitch < static_cast<INT>(texWidth * sizeof(std::uint32_t))) {
        cleanup();
        return false;
    }
    stageLocked = true;
    if (FAILED(dstTex->LockRect(0, &dstRect, nullptr, 0)) ||
        !dstRect.pBits ||
        dstRect.Pitch < static_cast<INT>(texWidth * sizeof(std::uint32_t))) {
        cleanup();
        return false;
    }
    dstLocked = true;

    for (std::uint32_t y = 0; y < sdgo::nameplate_width::kNativeTextureHeight; ++y) {
        const auto* srcRow = reinterpret_cast<const std::uint32_t*>(
            static_cast<const std::uint8_t*>(stageRect.pBits) + y * stageRect.Pitch);
        auto* dstRow = reinterpret_cast<std::uint32_t*>(
            static_cast<std::uint8_t*>(dstRect.pBits) + y * dstRect.Pitch);
        for (std::uint32_t x = 0; x < texWidth; ++x) {
            dstRow[x] = sdgo::nameplate_width::ConvertStagingPixel(srcRow[x]);
        }
    }
    dstTex->UnlockRect(0);
    dstLocked = false;
    stageTex->UnlockRect(0);
    stageLocked = false;
    stageTex->Release();
    stageTex = nullptr;

    if (CommitWidenedTexture(textTextureObj, dstTex, texWidth)) {
        dstTex = nullptr; // Ownership transferred into textTextureObj+0x14.
        committed = true;
    }
    cleanup();
    return committed;
}

void RecordCreateMetric(bool widened,
                        bool fallback,
                        int measuredPx,
                        std::uint32_t texWidth) noexcept {
    AcquireSRWLockExclusive(&g_statusLock);
    ++g_status.total_calls;
    if (widened) {
        ++g_status.widened_count;
    } else if (fallback) {
        ++g_status.fallback_count;
    } else {
        ++g_status.native_256_count;
    }
    g_status.last_measured_px = measuredPx > 0 ? static_cast<std::uint32_t>(measuredPx) : 0u;
    g_status.last_texture_width = texWidth;
    ReleaseSRWLockExclusive(&g_statusLock);
}

void RecordBillboardScaled(float finalWidth) noexcept {
    AcquireSRWLockExclusive(&g_statusLock);
    ++g_status.billboard_scaled_count;
    g_status.last_billboard_width_x2 = static_cast<std::uint32_t>(finalWidth * 2.0f + 0.5f);
    ReleaseSRWLockExclusive(&g_statusLock);
}

std::uint8_t __fastcall CreateTextTexture(void* self,
                                           void*,
                                           HFONT font,
                                           const void* textObj) {
    const DWORD callerError = GetLastError();
    NativeWStringView view{};
    if (!self || !TryReadWString(textObj, &view)) {
        RecordCreateMetric(false, false, 0, sdgo::nameplate_width::kNativeTextureWidth);
        SetLastError(callerError);
        return g_originalCreate(self, font, textObj);
    }

    const int measuredPx = MeasureSingleLineWidth(font, view);
    const std::uint32_t tentativeWidth = sdgo::nameplate_width::SelectTextureWidth(
        measuredPx, sdgo::nameplate_width::kMaxWidenedTextureWidth);
    if (tentativeWidth <= sdgo::nameplate_width::kNativeTextureWidth) {
        RecordCreateMetric(false, false, measuredPx, sdgo::nameplate_width::kNativeTextureWidth);
        SetLastError(callerError);
        return g_originalCreate(self, font, textObj);
    }

    std::uint32_t finalWidth = sdgo::nameplate_width::kNativeTextureWidth;
    if (BuildWidenedTexture(self, font, view, measuredPx, &finalWidth)) {
        RecordCreateMetric(true, false, measuredPx, finalWidth);
        SetLastError(callerError);
        return 1u;
    }

    RecordCreateMetric(false, finalWidth > sdgo::nameplate_width::kNativeTextureWidth,
                       measuredPx, sdgo::nameplate_width::kNativeTextureWidth);
    SetLastError(callerError);
    return g_originalCreate(self, font, textObj);
}

std::uint8_t __fastcall InitBillboard(void* self,
                                     void*,
                                     std::uint32_t texId,
                                     float width,
                                     float height,
                                     float u0,
                                     float v0,
                                     float u1,
                                     float v1,
                                     std::uint32_t mode,
                                     const void* anchor) {
    const DWORD callerError = GetLastError();
    float adjustedWidth = width;
    if (anchor == nullptr &&
        width == sdgo::nameplate_width::kNativeBillboardWidth &&
        height == sdgo::nameplate_width::kNativeBillboardHeight) {
        std::uint32_t texW = 0;
        std::uint32_t texH = 0;
        if (TryReadTextTextureInfo(texId, &texW, &texH)) {
            adjustedWidth = sdgo::nameplate_width::SelectBillboardWidth(
                width, height, anchor, texW, texH);
            if (adjustedWidth != width) {
                RecordBillboardScaled(adjustedWidth);
            }
        }
    }
    SetLastError(callerError);
    return g_originalInitBillboard(
        self, texId, adjustedWidth, height, u0, v0, u1, v1, mode, anchor);
}

template <class T>
bool Bind(T& output, const char* name) {
    output = reinterpret_cast<T>(g_api->Symbol(g_mod, name));
    return output != nullptr;
}

} // namespace

extern "C" __declspec(dllexport) int __cdecl SdgoNameplateWidthGetStatusV1(
    SdgoNameplateWidthStatusV1* output) {
    if (!output || output->size < sizeof(*output) ||
        output->version != SDGO_NAMEPLATE_WIDTH_STATUS_VERSION) {
        return 0;
    }
    AcquireSRWLockShared(&g_statusLock);
    *output = g_status;
    ReleaseSRWLockShared(&g_statusLock);
    return 1;
}

SDGO_MOD_ENTRY {
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookCode) + sizeof(api->HookCode) ||
        !api->Symbol || !api->HookCode) {
        return 0;
    }

    g_api = api;
    g_mod = mod;

    if (!Bind(g_textureLookup, "nameplate_width.texture_lookup") ||
        !Bind(g_textTextureVtable, "nameplate_width.text_texture_vtable") ||
        !Bind(g_rendererSingleton, "nameplate_width.renderer_singleton")) {
        return 0;
    }

    return api->HookCode(
               mod,
               "nameplate_width.text_texture_create",
               reinterpret_cast<void*>(&CreateTextTexture),
               reinterpret_cast<void**>(&g_originalCreate)) &&
           api->HookCode(
               mod,
               "nameplate_width.billboard_init",
               reinterpret_cast<void*>(&InitBillboard),
               reinterpret_cast<void**>(&g_originalInitBillboard));
}
