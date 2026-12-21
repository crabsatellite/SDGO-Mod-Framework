#pragma once

#include <d3d9.h>
#include <cstdint>

#include "sdgo/sdgo_api.h"

namespace native_display {

enum class MsaaMode : uint8_t {
    Off = 0,
    X2 = 2,
    X4 = 4,
};

bool ParseMsaaMode(const char* text, MsaaMode& out) noexcept;

class OffscreenMsaaController {
public:
    using LogFn = void(*)(int level, const char* fmt, ...);

    explicit OffscreenMsaaController(MsaaMode mode = MsaaMode::Off, LogFn logFn = nullptr) noexcept
        : mode_(mode), log_(logFn) {}
    ~OffscreenMsaaController() noexcept { ReleaseSurfacesOnly(); }

    OffscreenMsaaController(const OffscreenMsaaController&) = delete;
    OffscreenMsaaController& operator=(const OffscreenMsaaController&) = delete;

    void Configure(MsaaMode mode, LogFn logFn) noexcept;

    void OnBeforeClear(IDirect3DDevice9* device, IDirect3DSurface9* expectedBackBuffer) noexcept;
    void ResolveAndRestore(IDirect3DDevice9* device) noexcept;
    void ReleaseForResetOrDestroy(IDirect3DDevice9* device) noexcept;

    MsaaMode Mode() const noexcept { return mode_; }
    IDirect3DDevice9* Device() const noexcept { return device_; }
    bool IsBound() const noexcept { return bound_; }
    bool IsDirty() const noexcept { return dirty_; }
    bool IsUnsupported() const noexcept { return unsupported_; }
    uint64_t ResolveCount() const noexcept { return resolveCount_; }
    UINT Width() const noexcept { return width_; }
    UINT Height() const noexcept { return height_; }

private:
    void ReleaseSurfacesOnly() noexcept;
    bool EnsureSurfaces(IDirect3DDevice9* device,
                        IDirect3DSurface9* nativeColor,
                        const D3DSURFACE_DESC& colorDesc,
                        IDirect3DSurface9* nativeDepth,
                        D3DFORMAT depthFormat) noexcept;

    MsaaMode mode_ = MsaaMode::Off;
    LogFn log_ = nullptr;
    IDirect3DDevice9* device_ = nullptr;
    IDirect3DSurface9* nativeColor_ = nullptr;
    IDirect3DSurface9* nativeDepth_ = nullptr;
    IDirect3DSurface9* msaaColor_ = nullptr;
    IDirect3DSurface9* msaaDepth_ = nullptr;
    UINT width_ = 0;
    UINT height_ = 0;
    D3DFORMAT colorFormat_ = D3DFMT_UNKNOWN;
    D3DFORMAT depthFormat_ = D3DFMT_UNKNOWN;
    bool bound_ = false;
    bool dirty_ = false;
    bool unsupported_ = false;
    bool failedLogged_ = false;
    bool resolveFailedLogged_ = false;
    uint64_t resolveCount_ = 0;
};

void SetMenuViewport(const RECT* viewport) noexcept;
// One owner for the renderer lifetime hooks. Optional lighting must release
// its default-pool resources before the native device and every Reset.
struct FrameEvents {
    void (*clearDepth)() = nullptr;
    void (*finish)() = nullptr;
    void (*lost)() = nullptr;
};
inline FrameEvents frameEvents{};

bool InstallOffscreenMsaa(const SdgoApi* api, SdgoMod* mod, const char* msaaValue) noexcept;

} // namespace native_display
