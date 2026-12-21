#include "offscreen_msaa.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace native_display {
namespace {

bool EqualIgnoreCaseAscii(const char* a, const char* b) noexcept {
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

D3DMULTISAMPLE_TYPE ToD3DMultiSample(MsaaMode mode) noexcept {
    switch (mode) {
    case MsaaMode::X2: return D3DMULTISAMPLE_2_SAMPLES;
    case MsaaMode::X4: return D3DMULTISAMPLE_4_SAMPLES;
    case MsaaMode::Off:
    default:
        return D3DMULTISAMPLE_NONE;
    }
}

bool SupportsMultiSample(IDirect3DDevice9* device,
                         D3DFORMAT colorFmt,
                         D3DFORMAT depthFmt,
                         D3DMULTISAMPLE_TYPE sampleType) noexcept {
    if (!device) return false;
    IDirect3D9* d3d = nullptr;
    if (FAILED(device->GetDirect3D(&d3d)) || !d3d) return false;
    DWORD colorQual = 0;
    DWORD depthQual = 0;
    const HRESULT hrColor = d3d->CheckDeviceMultiSampleType(
        D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, colorFmt, TRUE, sampleType, &colorQual);
    HRESULT hrDepth = D3D_OK;
    if (depthFmt != D3DFMT_UNKNOWN) {
        hrDepth = d3d->CheckDeviceMultiSampleType(
            D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, depthFmt, TRUE, sampleType, &depthQual);
    }
    d3d->Release();
    return SUCCEEDED(hrColor) && SUCCEEDED(hrDepth);
}

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

void ModLogBridge(int level, const char* fmt, ...) noexcept {
    if (!g_api || !g_api->Log || !fmt) return;
    char buffer[512]{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    g_api->Log(g_mod, level, "%s", buffer);
}

OffscreenMsaaController& Msaa() noexcept {
    // Intentionally immortal: COM surface Release() must never execute during DLL_PROCESS_DETACH.
    static auto* instance = new OffscreenMsaaController(MsaaMode::Off, &ModLogBridge);
    return *instance;
}
constexpr DWORD kDefaultMxcsr = 0x1F80u;

using ClearFn = void(__thiscall*)(void*, char, uint32_t, char);
using ResetFn = uint32_t(__thiscall*)(void*);
using ReleaseFn = void(__thiscall*)(void*);
using PostProcessBeginFn = void(__thiscall*)(void*);

ClearFn g_origClear = nullptr;
ResetFn g_origReset = nullptr;
ReleaseFn g_origRelease = nullptr;
PostProcessBeginFn g_origPostProcessBegin = nullptr;
void* g_origPresentSite = nullptr;

IDirect3DDevice9* ReadDeviceFromRenderer(void* renderer) noexcept {
    if (!renderer) return nullptr;
    return *reinterpret_cast<IDirect3DDevice9**>(static_cast<uint8_t*>(renderer) + 0x08);
}

IDirect3DSurface9* ReadBackBufferFromRenderer(void* renderer) noexcept {
    if (!renderer) return nullptr;
    return *reinterpret_cast<IDirect3DSurface9**>(static_cast<uint8_t*>(renderer) + 0x5C);
}

void __fastcall HookClear(void* renderer, void*, char clearColor, uint32_t colorValue, char clearDepth) {
    if (clearColor != 0 || clearDepth != 0) {
        if (auto* device = ReadDeviceFromRenderer(renderer)) {
            Msaa().OnBeforeClear(device, ReadBackBufferFromRenderer(renderer));
        }
    }
    if (clearDepth && frameEvents.clearDepth) frameEvents.clearDepth();
    g_origClear(renderer, clearColor, colorValue, clearDepth);
}

void __fastcall HookPostProcessBegin(void* postProcess, void*) {
    if (auto* device = Msaa().Device()) {
        Msaa().ResolveAndRestore(device);
    }
    g_origPostProcessBegin(postProcess);
}

RECT menuViewport{};
// Clip inactive controls outside the native 4:3 logical page only after
// resolving MSAA. No low-resolution intermediate texture is needed.
void MaskOutsidePage(IDirect3DDevice9* device, IDirect3DSurface9* frame) noexcept {
    if (!frame || IsRectEmpty(&menuViewport)) return;
    D3DSURFACE_DESC desc{};
    if (FAILED(frame->GetDesc(&desc))) return;
    const LONG w = static_cast<LONG>(desc.Width), h = static_cast<LONG>(desc.Height);
    const RECT bars[] = {{0, 0, menuViewport.left, h}, {menuViewport.right, 0, w, h},
        {0, 0, w, menuViewport.top}, {0, menuViewport.bottom, w, h}};
    for (const auto& bar : bars)
        if (!IsRectEmpty(&bar)) device->ColorFill(frame, &bar, D3DCOLOR_XRGB(0,0,0));
}

uint32_t __fastcall HookReset(void* renderer, void*) {
    if (frameEvents.lost) frameEvents.lost();
    Msaa().ReleaseForResetOrDestroy(ReadDeviceFromRenderer(renderer));
    return g_origReset(renderer);
}

void __fastcall HookRelease(void* renderer, void*) {
    if (frameEvents.lost) frameEvents.lost();
    Msaa().ReleaseForResetOrDestroy(ReadDeviceFromRenderer(renderer));
    g_origRelease(renderer);
}

void __stdcall HandlePresentSite(void* renderer) {
    const DWORD lastError = GetLastError();
    if (auto* device = ReadDeviceFromRenderer(renderer)) {
        Msaa().ResolveAndRestore(device);
        if (frameEvents.finish) frameEvents.finish();
        MaskOutsidePage(device, ReadBackBufferFromRenderer(renderer));
    }
    SetLastError(lastError);
}

__declspec(naked) void PresentSite() {
    __asm {
        pushfd
        pushad
        mov eax, esp
        sub esp, 0x210
        and esp, 0xFFFFFFF0
        mov [esp + 0x200], eax
        fxsave [esp]
        fninit
        ldmxcsr dword ptr [kDefaultMxcsr]
        cld
        push esi
        call HandlePresentSite
        fxrstor [esp]
        mov esp, [esp + 0x200]
        popad
        popfd
        jmp dword ptr [g_origPresentSite]
    }
}

} // namespace

bool ParseMsaaMode(const char* text, MsaaMode& out) noexcept {
    if (!text || text[0] == '\0' || EqualIgnoreCaseAscii(text, "off")) {
        out = MsaaMode::Off;
        return true;
    }
    if (EqualIgnoreCaseAscii(text, "2x")) {
        out = MsaaMode::X2;
        return true;
    }
    if (EqualIgnoreCaseAscii(text, "4x")) {
        out = MsaaMode::X4;
        return true;
    }
    return false;
}

void OffscreenMsaaController::Configure(MsaaMode mode, LogFn logFn) noexcept {
    ReleaseSurfacesOnly();
    mode_ = mode;
    log_ = logFn;
    unsupported_ = false;
    failedLogged_ = false;
    resolveCount_ = 0;
}

void OffscreenMsaaController::ReleaseSurfacesOnly() noexcept {
    if (msaaColor_) {
        msaaColor_->Release();
        msaaColor_ = nullptr;
    }
    if (msaaDepth_) {
        msaaDepth_->Release();
        msaaDepth_ = nullptr;
    }
    if (nativeColor_) {
        nativeColor_->Release();
        nativeColor_ = nullptr;
    }
    if (nativeDepth_) {
        nativeDepth_->Release();
        nativeDepth_ = nullptr;
    }
    device_ = nullptr;
    width_ = 0;
    height_ = 0;
    colorFormat_ = D3DFMT_UNKNOWN;
    depthFormat_ = D3DFMT_UNKNOWN;
    bound_ = false;
    dirty_ = false;
    unsupported_ = false;
    failedLogged_ = false;
    resolveFailedLogged_ = false;
}

bool OffscreenMsaaController::EnsureSurfaces(IDirect3DDevice9* device,
                                             IDirect3DSurface9* nativeColor,
                                             const D3DSURFACE_DESC& colorDesc,
                                             IDirect3DSurface9* nativeDepth,
                                             D3DFORMAT depthFormat) noexcept {
    ReleaseSurfacesOnly();
    const D3DMULTISAMPLE_TYPE sampleType = ToD3DMultiSample(mode_);
    if (!SupportsMultiSample(device, colorDesc.Format, depthFormat, sampleType)) {
        unsupported_ = true;
        if (log_) {
            log_(SDGO_LOG_WARN,
                "native display MSAA %ux unsupported by adapter for color=%u depth=%u; leaving MSAA inactive",
                static_cast<unsigned>(mode_),
                static_cast<unsigned>(colorDesc.Format),
                static_cast<unsigned>(depthFormat));
        }
        return false;
    }

    IDirect3DSurface9* newColor = nullptr;
    const HRESULT hrColor = device->CreateRenderTarget(
        colorDesc.Width, colorDesc.Height, colorDesc.Format,
        sampleType, 0, FALSE, &newColor, nullptr);
    if (FAILED(hrColor) || !newColor) {
        if (!failedLogged_ && log_) {
            failedLogged_ = true;
            log_(SDGO_LOG_ERROR,
                "native display MSAA %ux CreateRenderTarget(%ux%u) failed hr=0x%08X",
                static_cast<unsigned>(mode_), colorDesc.Width, colorDesc.Height,
                static_cast<unsigned>(hrColor));
        }
        return false;
    }

    IDirect3DSurface9* newDepth = nullptr;
    if (nativeDepth && depthFormat != D3DFMT_UNKNOWN) {
        const HRESULT hrDepth = device->CreateDepthStencilSurface(
            colorDesc.Width, colorDesc.Height, depthFormat,
            sampleType, 0, TRUE, &newDepth, nullptr);
        if (FAILED(hrDepth) || !newDepth) {
            newColor->Release();
            if (!failedLogged_ && log_) {
                failedLogged_ = true;
                log_(SDGO_LOG_ERROR,
                    "native display MSAA %ux CreateDepthStencilSurface(%ux%u) failed hr=0x%08X",
                    static_cast<unsigned>(mode_), colorDesc.Width, colorDesc.Height,
                    static_cast<unsigned>(hrDepth));
            }
            return false;
        }
    }

    nativeColor->AddRef();
    if (nativeDepth) nativeDepth->AddRef();

    device_ = device;
    nativeColor_ = nativeColor;
    nativeDepth_ = nativeDepth;
    msaaColor_ = newColor;
    msaaDepth_ = newDepth;
    width_ = colorDesc.Width;
    height_ = colorDesc.Height;
    colorFormat_ = colorDesc.Format;
    depthFormat_ = depthFormat;
    if (log_) {
        log_(SDGO_LOG_INFO, "native display offscreen MSAA %ux active %ux%u",
            static_cast<unsigned>(mode_), width_, height_);
    }
    return true;
}

void OffscreenMsaaController::OnBeforeClear(IDirect3DDevice9* device,
                                            IDirect3DSurface9* expectedBackBuffer) noexcept {
    if (mode_ == MsaaMode::Off || !device || unsupported_) return;

    IDirect3DSurface9* curRt = nullptr;
    if (FAILED(device->GetRenderTarget(0, &curRt)) || !curRt) return;

    if (device == device_ && curRt == msaaColor_) {
        if (msaaDepth_) {
            device->SetDepthStencilSurface(msaaDepth_);
        }
        device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
        bound_ = true;
        dirty_ = true;
        curRt->Release();
        return;
    }

    // Ignore non-backbuffer offscreen passes (e.g. bloom blur/glow render targets).
    const bool matchesBackBuffer =
        (expectedBackBuffer != nullptr && curRt == expectedBackBuffer) ||
        (expectedBackBuffer == nullptr && (nativeColor_ == nullptr || curRt == nativeColor_));
    if (!matchesBackBuffer) {
        curRt->Release();
        return;
    }

    D3DSURFACE_DESC colorDesc{};
    if (FAILED(curRt->GetDesc(&colorDesc)) || colorDesc.Width == 0 || colorDesc.Height == 0 ||
        colorDesc.MultiSampleType != D3DMULTISAMPLE_NONE) {
        curRt->Release();
        return;
    }

    IDirect3DSurface9* curDs = nullptr;
    D3DFORMAT curDepthFmt = D3DFMT_UNKNOWN;
    if (SUCCEEDED(device->GetDepthStencilSurface(&curDs)) && curDs) {
        D3DSURFACE_DESC dsDesc{};
        if (SUCCEEDED(curDs->GetDesc(&dsDesc))) {
            curDepthFmt = dsDesc.Format;
        }
    }

    const bool needAlloc =
        (device != device_) || !msaaColor_ || !nativeColor_ ||
        nativeColor_ != curRt ||
        colorDesc.Width != width_ || colorDesc.Height != height_ ||
        colorDesc.Format != colorFormat_ || curDepthFmt != depthFormat_;
    if (needAlloc) {
        if (!EnsureSurfaces(device, curRt, colorDesc, curDs, curDepthFmt)) {
            if (curDs) curDs->Release();
            curRt->Release();
            return;
        }
    }
    if (curDs) curDs->Release();
    curRt->Release();

    D3DVIEWPORT9 vp{};
    const bool hasVp = SUCCEEDED(device->GetViewport(&vp));
    if (FAILED(device->SetRenderTarget(0, msaaColor_))) return;
    if (msaaDepth_) {
        device->SetDepthStencilSurface(msaaDepth_);
    }
    if (hasVp) {
        device->SetViewport(&vp);
    }
    device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
    bound_ = true;
    dirty_ = true;
}

void OffscreenMsaaController::ResolveAndRestore(IDirect3DDevice9* device) noexcept {
    if (!device || device != device_ || !msaaColor_ || !nativeColor_) return;
    if (!bound_ && !dirty_) return;

    IDirect3DSurface9* curRt = nullptr;
    const bool gotRt = SUCCEEDED(device->GetRenderTarget(0, &curRt)) && curRt != nullptr;
    const bool currentlyMsaa = gotRt && curRt == msaaColor_;
    if (curRt) curRt->Release();

    if (dirty_ && (currentlyMsaa || bound_)) {
        D3DVIEWPORT9 vp{};
        const bool hasVp = SUCCEEDED(device->GetViewport(&vp));
        const HRESULT hr = device->StretchRect(
            msaaColor_, nullptr, nativeColor_, nullptr, D3DTEXF_NONE);
        if (SUCCEEDED(hr)) {
            ++resolveCount_;
        } else if (!resolveFailedLogged_ && log_) {
            resolveFailedLogged_ = true;
            log_(SDGO_LOG_ERROR, "native display MSAA StretchRect resolve failed hr=0x%08X",
                 static_cast<unsigned>(hr));
        }
        device->SetRenderTarget(0, nativeColor_);
        if (nativeDepth_) {
            device->SetDepthStencilSurface(nativeDepth_);
        }
        if (hasVp) {
            device->SetViewport(&vp);
        }
        device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
    } else if (currentlyMsaa) {
        device->SetRenderTarget(0, nativeColor_);
        if (nativeDepth_) {
            device->SetDepthStencilSurface(nativeDepth_);
        }
        device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
    }
    bound_ = false;
    dirty_ = false;
}

void OffscreenMsaaController::ReleaseForResetOrDestroy(IDirect3DDevice9* device) noexcept {
    if (device && device == device_ && bound_ && nativeColor_) {
        device->SetRenderTarget(0, nativeColor_);
        if (nativeDepth_) {
            device->SetDepthStencilSurface(nativeDepth_);
        }
        device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
    }
    ReleaseSurfacesOnly();
}

void SetMenuViewport(const RECT* viewport) noexcept {
    menuViewport = viewport ? *viewport : RECT{};
}

bool InstallOffscreenMsaa(const SdgoApi* api, SdgoMod* mod, const char* msaaValue) noexcept {
    if (!api) return false;
    MsaaMode mode = MsaaMode::Off;
    if (!ParseMsaaMode(msaaValue, mode)) {
        if (api->Log) {
            api->Log(mod, SDGO_LOG_ERROR, "native display invalid Msaa='%s' (expected off, 2x, 4x)",
                msaaValue ? msaaValue : "");
        }
        return false;
    }
    if (api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) ||
        !api->Symbol || !api->HookSite || !api->HookCode) {
        return false;
    }
    static constexpr const char* kRequiredSymbols[] = {
        "native_display.device_clear",
        "native_display.device_present_site",
        "native_display.device_release",
        "native_display.device_reset",
        "native_display.postprocess_begin",
    };
    for (const char* sym : kRequiredSymbols) {
        if (!api->Symbol(mod, sym)) {
            if (api->Log) {
                api->Log(mod, SDGO_LOG_ERROR,
                         "native display offscreen MSAA missing required symbol '%s'", sym);
            }
            return false;
        }
    }
    g_api = api;
    g_mod = mod;
    Msaa().Configure(mode, &ModLogBridge);

    if (!api->HookSite(mod, "native_display.device_present_site",
                       reinterpret_cast<void*>(&PresentSite), &g_origPresentSite) ||
        !api->HookCode(mod, "native_display.device_release",
                       reinterpret_cast<void*>(&HookRelease),
                       reinterpret_cast<void**>(&g_origRelease)) ||
        !api->HookCode(mod, "native_display.device_reset",
                       reinterpret_cast<void*>(&HookReset),
                       reinterpret_cast<void**>(&g_origReset))) return false;
    if (mode == MsaaMode::Off && !frameEvents.clearDepth) return true;
    if (!api->HookCode(mod, "native_display.device_clear",
                       reinterpret_cast<void*>(&HookClear),
                       reinterpret_cast<void**>(&g_origClear))) return false;
    if (mode == MsaaMode::Off) return true;
    if (!api->HookCode(mod, "native_display.postprocess_begin",
                       reinterpret_cast<void*>(&HookPostProcessBegin),
                       reinterpret_cast<void**>(&g_origPostProcessBegin))) {
        return false;
    }
    if (api->Log) {
        api->Log(mod, SDGO_LOG_INFO, "native display offscreen MSAA configured (%s)", msaaValue);
    }
    return true;
}

} // namespace native_display
