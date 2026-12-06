// Policy unit checks and actual x86 DLL verification (including GDI font
// measurement + rasterization and mock D3D9 texture/billboard contracts).
#include <windows.h>
#include <d3d9.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "../mods/nameplate_width_fix/nameplate_width_policy.h"
#include "sdgo/nameplate_width_observer.h"
#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "nameplate_width_fix_test requires x86");
static_assert(sizeof(std::wstring) == 24, "MSVC x86 std::wstring size changed");

using CreateDetourFn = std::uint8_t(__fastcall*)(void*, void*, HFONT, const void*);
using BillboardDetourFn = std::uint8_t(__fastcall*)(void*,
                                                    void*,
                                                    std::uint32_t,
                                                    float,
                                                    float,
                                                    float,
                                                    float,
                                                    float,
                                                    float,
                                                    std::uint32_t,
                                                    const void*);

unsigned g_checks = 0;

void Check(bool cond, const char* msg) {
    ++g_checks;
    if (!cond) {
        throw std::runtime_error(msg);
    }
    std::printf("PASS %s\n", msg);
}

#pragma pack(push, 1)
struct FakeTextTexture {
    void* vtable = nullptr;
    std::uint8_t pad04[0x10]{};
    IDirect3DTexture9* d3dTexture = nullptr; // +0x14
    std::uint8_t wstringStorage[0x1C]{};     // +0x18..+0x33
    std::uint32_t flagA = 0;                 // +0x34
    std::uint32_t flagB = 0;                 // +0x38
    std::uint32_t format = 0;                // +0x3C
    std::int32_t field40 = -1;               // +0x40
    std::int32_t field44 = -1;               // +0x44
    std::uint32_t field48 = 0;               // +0x48
    std::uint32_t width = 0;                 // +0x4C
    std::uint32_t height = 0;                // +0x50
};
#pragma pack(pop)
static_assert(sizeof(FakeTextTexture) == 0x54, "FakeTextTexture layout mismatch");

struct FakeSurface {
    void** table = nullptr;
    ULONG refs = 1;
    HDC memDc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    void* bits = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool dcOpen = false;
};

struct FakeTexture {
    void** table = nullptr;
    ULONG refs = 1;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    D3DFORMAT format = D3DFMT_UNKNOWN;
    std::uint32_t pitch = 0;
    std::vector<std::uint8_t> buffer;
    FakeSurface* surface = nullptr;
    bool locked = false;
    bool fromDib = false;
};

struct FakeDevice {
    void** table = nullptr;
    ULONG refs = 1;
};

struct FakeRenderer {
    std::uint8_t pad[8]{};
    IDirect3DDevice9* device = nullptr;
};

void* g_deviceVtable[119]{};
void* g_textureVtable[22]{};
void* g_surfaceVtable[17]{};
FakeDevice g_device{g_deviceVtable, 1};
FakeRenderer g_renderer{{}, reinterpret_cast<IDirect3DDevice9*>(&g_device)};
void* g_rendererPtr = &g_renderer;
std::uint8_t g_nativeTextTextureVtable[64]{};
std::uint8_t g_stubCreateBody[32]{0x55, 0x8B, 0xEC};
std::uint8_t g_stubBillboardBody[32]{0x55, 0x8B, 0xEC};
std::uint8_t g_stubLookupBody[32]{0x55, 0x8B, 0xEC};

D3DCAPS9 g_fakeCaps{};
bool g_failCreateTexture = false;
std::vector<FakeTexture*> g_allocatedTextures;
LONG g_liveTextureObjects = 0;
LONG g_liveSurfaceObjects = 0;

FakeTextTexture* g_lookupTextTexture = nullptr;
const std::uint32_t kLookupTexId = 42u;

CreateDetourFn g_createDetour = nullptr;
BillboardDetourFn g_billboardDetour = nullptr;
unsigned g_originalCreateCalls = 0;
unsigned g_originalBillboardCalls = 0;
struct ObservedBillboardCall {
    void* self = nullptr;
    std::uint32_t texId = 0;
    float width = 0.0f;
    float height = 0.0f;
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    std::uint32_t mode = 0;
    const void* anchor = nullptr;
} g_lastBillboardCall{};

ULONG STDMETHODCALLTYPE FakeSurfaceRelease(IDirect3DSurface9* raw) {
    auto* s = reinterpret_cast<FakeSurface*>(raw);
    const ULONG next = --s->refs;
    if (next == 0) {
        if (s->memDc) {
            if (s->oldBitmap) SelectObject(s->memDc, s->oldBitmap);
            DeleteDC(s->memDc);
        }
        if (s->bitmap) DeleteObject(s->bitmap);
        delete s;
        InterlockedDecrement(&g_liveSurfaceObjects);
    }
    return next;
}

HRESULT STDMETHODCALLTYPE FakeSurfaceGetDC(IDirect3DSurface9* raw, HDC* phdc) {
    auto* s = reinterpret_cast<FakeSurface*>(raw);
    if (!phdc || s->dcOpen || !s->bitmap) return E_FAIL;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return E_FAIL;
    s->oldBitmap = SelectObject(dc, s->bitmap);
    s->memDc = dc;
    s->dcOpen = true;
    *phdc = dc;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE FakeSurfaceReleaseDC(IDirect3DSurface9* raw, HDC hdc) {
    auto* s = reinterpret_cast<FakeSurface*>(raw);
    if (!s->dcOpen || hdc != s->memDc) return E_FAIL;
    GdiFlush();
    if (s->oldBitmap) {
        SelectObject(s->memDc, s->oldBitmap);
        s->oldBitmap = nullptr;
    }
    DeleteDC(s->memDc);
    s->memDc = nullptr;
    s->dcOpen = false;
    return S_OK;
}

ULONG STDMETHODCALLTYPE FakeTextureRelease(IDirect3DTexture9* raw) {
    auto* t = reinterpret_cast<FakeTexture*>(raw);
    const ULONG next = --t->refs;
    if (next == 0) {
        if (t->surface) {
            FakeSurfaceRelease(reinterpret_cast<IDirect3DSurface9*>(t->surface));
            t->surface = nullptr;
        }
        delete t;
        InterlockedDecrement(&g_liveTextureObjects);
    }
    return next;
}

HRESULT STDMETHODCALLTYPE FakeTextureGetLevelDesc(IDirect3DTexture9* raw,
                                                 UINT level,
                                                 D3DSURFACE_DESC* pDesc) {
    auto* t = reinterpret_cast<FakeTexture*>(raw);
    if (level != 0 || !pDesc) return D3DERR_INVALIDCALL;
    std::memset(pDesc, 0, sizeof(*pDesc));
    pDesc->Format = t->format;
    pDesc->Type = D3DRTYPE_TEXTURE;
    pDesc->Pool = D3DPOOL_MANAGED;
    pDesc->Width = t->width;
    pDesc->Height = t->height;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE FakeTextureGetSurfaceLevel(IDirect3DTexture9* raw,
                                                     UINT level,
                                                     IDirect3DSurface9** ppSurface) {
    auto* t = reinterpret_cast<FakeTexture*>(raw);
    if (level != 0 || !ppSurface || !t->surface) return D3DERR_INVALIDCALL;
    ++t->surface->refs;
    *ppSurface = reinterpret_cast<IDirect3DSurface9*>(t->surface);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE FakeTextureLockRect(IDirect3DTexture9* raw,
                                              UINT level,
                                              D3DLOCKED_RECT* pLockedRect,
                                              CONST RECT*,
                                              DWORD) {
    auto* t = reinterpret_cast<FakeTexture*>(raw);
    if (level != 0 || !pLockedRect || t->locked) return D3DERR_INVALIDCALL;
    t->locked = true;
    pLockedRect->Pitch = static_cast<INT>(t->pitch);
    pLockedRect->pBits = t->fromDib ? t->surface->bits : t->buffer.data();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE FakeTextureUnlockRect(IDirect3DTexture9* raw, UINT level) {
    auto* t = reinterpret_cast<FakeTexture*>(raw);
    if (level != 0 || !t->locked) return D3DERR_INVALIDCALL;
    t->locked = false;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE FakeDeviceGetDeviceCaps(IDirect3DDevice9*, D3DCAPS9* pCaps) {
    if (!pCaps) return D3DERR_INVALIDCALL;
    *pCaps = g_fakeCaps;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE FakeDeviceCreateTexture(IDirect3DDevice9*,
                                                  UINT width,
                                                  UINT height,
                                                  UINT,
                                                  DWORD,
                                                  D3DFORMAT format,
                                                  D3DPOOL,
                                                  IDirect3DTexture9** ppTexture,
                                                  HANDLE*) {
    if (!ppTexture || g_failCreateTexture) return E_OUTOFMEMORY;
    auto* tex = new FakeTexture();
    tex->table = g_textureVtable;
    tex->width = width;
    tex->height = height;
    tex->format = format;
    // Deliberately include stride padding (+32 bytes) to verify Pitch handling.
    tex->pitch = width * 4u + 32u;
    if (format == D3DFMT_X8R8G8B8) {
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = static_cast<LONG>(width);
        bmi.bmiHeader.biHeight = -static_cast<LONG>(height); // top-down DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* dibBits = nullptr;
        HBITMAP bmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
        if (!bmp || !dibBits) {
            delete tex;
            return E_FAIL;
        }
        auto* surf = new FakeSurface();
        surf->table = g_surfaceVtable;
        surf->bitmap = bmp;
        surf->bits = dibBits;
        surf->width = width;
        surf->height = height;
        InterlockedIncrement(&g_liveSurfaceObjects);
        tex->surface = surf;
        tex->pitch = width * 4u;
        tex->fromDib = true;
    } else {
        tex->buffer.assign(static_cast<std::size_t>(tex->pitch) * height, 0u);
    }
    InterlockedIncrement(&g_liveTextureObjects);
    g_allocatedTextures.push_back(tex);
    *ppTexture = reinterpret_cast<IDirect3DTexture9*>(tex);
    return S_OK;
}

void SetupMockComVtables() {
    g_deviceVtable[7] = reinterpret_cast<void*>(&FakeDeviceGetDeviceCaps);
    g_deviceVtable[23] = reinterpret_cast<void*>(&FakeDeviceCreateTexture);

    g_textureVtable[2] = reinterpret_cast<void*>(&FakeTextureRelease);
    g_textureVtable[17] = reinterpret_cast<void*>(&FakeTextureGetLevelDesc);
    g_textureVtable[18] = reinterpret_cast<void*>(&FakeTextureGetSurfaceLevel);
    g_textureVtable[19] = reinterpret_cast<void*>(&FakeTextureLockRect);
    g_textureVtable[20] = reinterpret_cast<void*>(&FakeTextureUnlockRect);

    g_surfaceVtable[2] = reinterpret_cast<void*>(&FakeSurfaceRelease);
    g_surfaceVtable[15] = reinterpret_cast<void*>(&FakeSurfaceGetDC);
    g_surfaceVtable[16] = reinterpret_cast<void*>(&FakeSurfaceReleaseDC);
}

std::uint8_t __fastcall OriginalCreate(void* self, void*, HFONT, const void*) {
    ++g_originalCreateCalls;
    auto* tex = static_cast<FakeTextTexture*>(self);
    tex->flagA = 1;
    tex->flagB = 1;
    tex->format = D3DFMT_A8R8G8B8;
    tex->width = 256;
    tex->height = 32;
    SetLastError(0x11223344u);
    return 1;
}

std::uint8_t __fastcall OriginalBillboard(void* self,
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
    ++g_originalBillboardCalls;
    g_lastBillboardCall = {self, texId, width, height, u0, v0, u1, v1, mode, anchor};
    return 1;
}

const std::uint8_t* __cdecl FakeTextureLookup(std::uint32_t texId) {
    if (texId == kLookupTexId) {
        return reinterpret_cast<const std::uint8_t*>(g_lookupTextTexture);
    }
    return nullptr;
}

void __cdecl FakeLog(SdgoMod*, int, const char*, ...) {}

void* __cdecl FakeSymbol(SdgoMod*, const char* name) {
    if (!std::strcmp(name, "nameplate_width.text_texture_create")) return g_stubCreateBody;
    if (!std::strcmp(name, "nameplate_width.billboard_init")) return g_stubBillboardBody;
    if (!std::strcmp(name, "nameplate_width.texture_lookup")) {
        return reinterpret_cast<void*>(&FakeTextureLookup);
    }
    if (!std::strcmp(name, "nameplate_width.text_texture_vtable")) {
        return g_nativeTextTextureVtable;
    }
    if (!std::strcmp(name, "nameplate_width.renderer_singleton")) {
        return &g_rendererPtr;
    }
    return nullptr;
}

int __cdecl FakeHookCode(SdgoMod*, const char* name, void* replacement, void** original) {
    if (!std::strcmp(name, "nameplate_width.text_texture_create")) {
        g_createDetour = reinterpret_cast<CreateDetourFn>(replacement);
        *original = reinterpret_cast<void*>(&OriginalCreate);
        return 1;
    }
    if (!std::strcmp(name, "nameplate_width.billboard_init")) {
        g_billboardDetour = reinterpret_cast<BillboardDetourFn>(replacement);
        *original = reinterpret_cast<void*>(&OriginalBillboard);
        return 1;
    }
    return 0;
}

void RunPolicyUnitTests() {
    using namespace sdgo::nameplate_width;
    Check(SelectTextureWidth(0, 2048) == 256, "zero width stays native 256");
    Check(SelectTextureWidth(248, 2048) == 256, "248+8 fits inside 256");
    Check(SelectTextureWidth(249, 2048) == 512, "249+8 promotes to 512");
    Check(SelectTextureWidth(504, 2048) == 512, "504+8 fits inside 512");
    Check(SelectTextureWidth(505, 2048) == 1024, "505+8 promotes to 1024");
    Check(SelectTextureWidth(1017, 2048) == 2048, "1017+8 promotes to 2048");
    Check(SelectTextureWidth(3000, 1024) == 1024, "caps to MaxTextureWidth=1024");
    Check(SelectTextureWidth(400, 256) == 256, "caps to native 256 if device max=256");

    Check(ConvertStagingPixel(0xFF000000u) == 0x00FFFFFFu,
          "untouched background converts to alpha=0 white");
    Check(ConvertStagingPixel(0x00808080u) == 0x80FFFFFFu &&
              ConvertStagingPixel(0xFF808080u) == 0x80FFFFFFu,
          "antialiased luminance promotes to alpha channel with white RGB");
    Check(ConvertStagingPixel(0xFFFFFFFFu) == 0xFFFFFFFFu,
          "full white stays opaque white");

    Check(SelectBillboardWidth(128.0f, 16.0f, nullptr, 512, 32) == 256.0f,
          "512x32 nameplate scales billboard width 128->256");
    Check(SelectBillboardWidth(128.0f, 16.0f, nullptr, 1024, 32) == 512.0f,
          "1024x32 nameplate scales billboard width 128->512");
    Check(SelectBillboardWidth(128.0f, 16.0f, nullptr, 256, 32) == 256.0f * 0.5f,
          "256x32 nameplate keeps width 128");
    int dummyAnchor = 1;
    Check(SelectBillboardWidth(128.0f, 16.0f, &dummyAnchor, 512, 32) == 128.0f,
          "non-null anchor leaves billboard width unchanged");
    Check(SelectBillboardWidth(64.0f, 16.0f, nullptr, 512, 32) == 64.0f,
          "non-default billboard width is left unchanged");
}

bool HasVisibleGlyphInColumns(const FakeTexture* tex, std::uint32_t xStart, std::uint32_t xEnd) {
    for (std::uint32_t y = 0; y < tex->height; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(
            tex->buffer.data() + static_cast<std::size_t>(y) * tex->pitch);
        for (std::uint32_t x = xStart; x < xEnd && x < tex->width; ++x) {
            const std::uint32_t px = row[x];
            if ((px & 0x00FFFFFFu) != 0x00FFFFFFu) {
                throw std::runtime_error("converted pixel RGB != 0x00FFFFFF");
            }
            if ((px >> 24) >= 0x40u) {
                return true;
            }
        }
    }
    return false;
}

void RunActualDllTests(const char* dllPath) {
    SetupMockComVtables();
    g_fakeCaps.MaxTextureWidth = 2048;

    HMODULE module = LoadLibraryA(dllPath);
    Check(module != nullptr, "loaded nameplate_width_fix.dll");

    auto* entry = reinterpret_cast<SdgoModLoadFn>(GetProcAddress(module, "SdgoModLoad"));
    auto* getStatus = reinterpret_cast<SdgoNameplateWidthGetStatusV1Fn>(
        GetProcAddress(module, SDGO_NAMEPLATE_WIDTH_STATUS_EXPORT));
    Check(entry != nullptr && getStatus != nullptr,
          "resolved SdgoModLoad and SdgoNameplateWidthGetStatusV1 exports");

    SdgoApi api{};
    api.size = sizeof(api);
    api.version = SDGO_API_VERSION;
    api.Log = &FakeLog;
    api.Symbol = &FakeSymbol;
    api.HookCode = &FakeHookCode;
    Check(entry(&api, reinterpret_cast<SdgoMod*>(1)) == 1,
          "SdgoModLoad attached both hooks cleanly");
    Check(g_createDetour != nullptr && g_billboardDetour != nullptr,
          "CreateTextTexture and InitBillboard detours captured");

    HFONT font = CreateFontW(
        -20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        GB2312_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"SimSun");
    Check(font != nullptr, "created SimSun GDI font for measurement and draw");

    // Case 1: Long unit name from issue #47 ("大魔骑兵（巨型火箭炮DR1复合式）")
    {
        std::wstring longName = L"大魔骑兵（巨型火箭炮DR1复合式）";
        FakeTextTexture nativeObj{};
        nativeObj.vtable = g_nativeTextTextureVtable;
        SetLastError(0x76543210u);
        const std::uint8_t ok = g_createDetour(&nativeObj, nullptr, font, &longName);
        Check(ok == 1, "long unit name returned success");
        Check(GetLastError() == 0x76543210u, "long unit name preserved caller last-error");
        Check(g_originalCreateCalls == 0, "widened long name bypassed fixed 256 original create");
        Check(nativeObj.d3dTexture != nullptr && nativeObj.width >= 512 && nativeObj.height == 32,
              "widened texture created with width >= 512 and height == 32");
        auto* fakeTex = reinterpret_cast<FakeTexture*>(nativeObj.d3dTexture);
        // Centered text wider than 256 px inside 512 px texture spans ~90..420,
        // meaning both < 128 (outside old 256 center left) and > 384 (outside
        // old 256 center right) MUST contain real rasterized glyph pixels!
        const std::uint32_t quarter = fakeTex->width / 4u;
        Check(HasVisibleGlyphInColumns(fakeTex, 0u, quarter),
              "left prefix glyphs beyond original 256px left crop are rendered cleanly");
        Check(HasVisibleGlyphInColumns(fakeTex, quarter * 3u, fakeTex->width),
              "right suffix glyphs beyond original 256px right crop are rendered cleanly");

        // Now initialize matching overhead billboard
        g_lookupTextTexture = &nativeObj;
        std::uint8_t billboardStub[0x160]{};
        const std::uint8_t bOk = g_billboardDetour(
            billboardStub, nullptr, kLookupTexId, 128.0f, 16.0f,
            0.0f, 0.0f, 1.0f, 1.0f, 2u, nullptr);
        Check(bOk == 1 && g_lastBillboardCall.width == static_cast<float>(nativeObj.width) * 0.5f,
              "billboard width scaled proportionally to widened texture width * 0.5f");

        // Non-matching anchor keeps 128.0f untouched
        int anchorVal = 0;
        g_billboardDetour(billboardStub, nullptr, kLookupTexId, 128.0f, 16.0f,
                          0.0f, 0.0f, 1.0f, 1.0f, 2u, &anchorVal);
        Check(g_lastBillboardCall.width == 128.0f,
              "billboard with non-null anchor preserves original width");

        nativeObj.d3dTexture->Release();
        nativeObj.d3dTexture = nullptr;
        Check(g_liveTextureObjects == 0 && g_liveSurfaceObjects == 0,
              "all staging and destination COM textures/surfaces released cleanly");
    }

    // Case 2: Short unit name delegates directly to OriginalCreate
    {
        std::wstring shortName = L"扎古II";
        FakeTextTexture nativeObj{};
        nativeObj.vtable = g_nativeTextTextureVtable;
        const std::uint8_t ok = g_createDetour(&nativeObj, nullptr, font, &shortName);
        Check(ok == 1 && g_originalCreateCalls == 1 && nativeObj.width == 256,
              "short unit name delegates to original 256 create");
        g_lookupTextTexture = &nativeObj;
        std::uint8_t billboardStub[0x160]{};
        g_billboardDetour(billboardStub, nullptr, kLookupTexId, 128.0f, 16.0f,
                          0.0f, 0.0f, 1.0f, 1.0f, 2u, nullptr);
        Check(g_lastBillboardCall.width == 128.0f,
              "256px texture keeps 128.0f billboard width");
    }

    // Case 3: Forced CreateTexture failure falls back cleanly with zero COM leak
    {
        g_failCreateTexture = true;
        std::wstring longName = L"大魔骑兵（巨型火箭炮DR1复合式）";
        FakeTextTexture nativeObj{};
        nativeObj.vtable = g_nativeTextTextureVtable;
        const std::uint8_t ok = g_createDetour(&nativeObj, nullptr, font, &longName);
        g_failCreateTexture = false;
        Check(ok == 1 && g_originalCreateCalls == 2 && nativeObj.width == 256 &&
                  g_liveTextureObjects == 0 && g_liveSurfaceObjects == 0,
              "CreateTexture failure falls back safely to original 256 with zero leaks");
    }

    SdgoNameplateWidthStatusV1 status{};
    status.size = sizeof(status);
    status.version = SDGO_NAMEPLATE_WIDTH_STATUS_VERSION;
    Check(getStatus(&status) == 1 &&
              status.total_calls == 3 &&
              status.widened_count == 1 &&
              status.native_256_count == 1 &&
              status.fallback_count == 1 &&
              status.billboard_scaled_count == 1,
          "observer status counters match all 3 create calls and 1 billboard scale");

    DeleteObject(font);
    FreeLibrary(module);
}

} // namespace

int main(int argc, char** argv) {
    try {
        RunPolicyUnitTests();
        if (argc < 2) {
            throw std::runtime_error("usage: nameplate_width_fix_test <path-to-dll>");
        }
        RunActualDllTests(argv[1]);
        std::printf("ALL PASSED (%u checks)\n", g_checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
