#pragma once
#include "pack.h"
#include "atmosphere.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <functional>

namespace sdgo::graphics {
template<class T> using Com = Microsoft::WRL::ComPtr<T>;
struct Target { Com<IDirect3DTexture9> texture; Com<IDirect3DSurface9> surface; UINT width = 0, height = 0; };
struct Options { bool sky = true, depth = true; float intensity = 1.f; Hour hour = Hour::Auto; Weather weather = Weather::Auto; };
class Pipeline {
public:
    using Logger = std::function<void(const std::string&)>;
    Pipeline() = default;
    ~Pipeline();
    bool Configure(Pack pack, Options options, Logger log);
    void Begin(IDirect3DDevice9* device);
    void BeforeDepthClear();
    bool MarkScene(bool sky = false);
    bool Sky();
    bool BeforeUI();
    void End();
    bool Rendered() const { return processedFrame_; }
    void Observe(bool space);
    void SetClimate(Hour time, Weather weather) { options_.hour = time; options_.weather = weather; }
    bool Readable() const { return depthValid_ && (padded_ ? paddedDepth_.Get() : depth_.Get()); }
    const Environment& Conditions() const { return conditions_; }
    void Lost();
    bool Capture(const std::filesystem::path& file);
    bool DepthAvailable() const { return depthAttached_; }
    unsigned long long Frames() const { return frames_; }
    unsigned long long Processed() const { return processed_; }
    unsigned long long Skies() const { return skies_; }
private:
    bool Initialize();
    bool AttachDepth();
    bool MakeTarget(Target& target, UINT width, UINT height, D3DFORMAT format = D3DFMT_UNKNOWN);
    bool Compile(const std::filesystem::path& file, const char* entry, Com<IDirect3DPixelShader9>& shader);
    void RestoreDepth();
    void Constants(UINT width, UINT height, UINT inputWidth, UINT inputHeight);
    HRESULT Quad(IDirect3DPixelShader9* shader, UINT width, UINT height, float z = 0.f);
    Target* Resolve(const std::string& reference, size_t before);
    Pack pack_;
    Options options_;
    Logger log_;
    IDirect3DDevice9* device_ = nullptr; // borrowed, cleared before engine Release/Reset
    Com<IDirect3DSurface9> originalDepth_;
    Com<IDirect3DTexture9> depth_, skyTexture_, black_;
    Com<IDirect3DSurface9> depthSurface_, paddedSurface_;
    Com<IDirect3DTexture9> paddedDepth_;
    bool padded_ = false;
    UINT paddedWidth_ = 0, paddedHeight_ = 0;
    Com<IDirect3DPixelShader9> sky_;
    Target scene_;
    std::vector<Target> targets_;
    std::vector<Com<IDirect3DPixelShader9>> shaders_;
    HMODULE compiler_ = nullptr;
    Environment conditions_;
    Com<IDirect3DTexture9> noise_;
    float sun_[3] = { .45f,.38f,.81f };
    D3DLIGHT9 lamps_[7]{};
    int lampCount_ = 0;
    bool configured_ = false, initialized_ = false, failed_ = false, depthAttached_ = false;
    bool opaqueSeen_ = false, sceneSeen_ = false, processedFrame_ = false, projectionValid_ = false, depthValid_ = false;
    D3DMATRIX projection_ = {}, view_ = {};
    UINT width_ = 0, height_ = 0;
    unsigned diagnostics_ = 0;
    unsigned long long frames_ = 0, processed_ = 0, skies_ = 0;
    ULONGLONG start_ = 0;
};
}
