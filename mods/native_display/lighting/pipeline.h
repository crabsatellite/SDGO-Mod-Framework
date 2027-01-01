#pragma once
#include "pack.h"
#include "terrain.h"
#include "ambience.h"
#include "atmosphere.h"
#include "lights.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <functional>

namespace sdgo::graphics {
template<class T> using Com = Microsoft::WRL::ComPtr<T>;
struct Target { Com<IDirect3DTexture9> texture; Com<IDirect3DSurface9> surface; UINT width = 0, height = 0; };
struct Options { bool sky = true, depth = true; float intensity = 1.f; Hour hour = Hour::Auto; Weather weather = Weather::Auto; MaterialOptions materials{}; };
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
    void Background();
    bool BeforeUI();
    void End();
    bool Rendered() const { return processedFrame_; }
    void Observe(bool space,const TerrainKey* terrain=nullptr);
    void Record(const DrawCall& call) { if (!processedFrame_ && initialized_) world_.Record(call); }
    WorldStats Survey() const { return world_.Stats(true); }
    using PartLookup=std::function<const PartDamage*(const float*,bool)>;
    void SetParts(PartLookup lookup) { parts_=std::move(lookup); }
    void SetClimate(Hour time, Weather weather) { options_.hour=time;options_.weather=weather;diagnostic_=true; }
    bool Readable() const { return depthValid_ && (padded_ ? paddedDepth_.Get() : depth_.Get()); }
    // The sun of a scene that casts shadows, or null before one was drawn.
    const float* Caster() const { return opaqueSeen_ && !processedFrame_ && initialized_ && profile_.shadows ? sun_ : nullptr; }
    // The battle scene, rather than a hangar preview or a menu, is being drawn.
    bool Playable() const { return opaqueSeen_ && initialized_; }
    const Environment& Conditions() const { return conditions_; }
    const native_display::SoundScene& Sound() const { return sound_; }
    void Lost();
    bool Capture(const std::filesystem::path& file, bool beforeLighting = false);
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
    bool EffectsTargets(UINT width,UINT height);
    void Constants(UINT width, UINT height, UINT inputWidth, UINT inputHeight);
    HRESULT Quad(IDirect3DPixelShader9* shader, UINT width, UINT height, float z = 0.f);
    Target* Resolve(const std::string& reference, size_t before);
    native_display::SoundScene sound_{};
    float lastCamera_[3]{};
    bool hasCamera_=false;
    struct Climate { DWORD fog; bool space; };
    Steady<Climate> climate_;
    Steady<D3DVECTOR> key_;
    TerrainKey ground_{};
    ULONGLONG observed_{};
    LightTracker steadyLamps_{{80.f,.12f,.25f,.45f}};
    std::vector<SceneLight> seenLamps_;
    World world_;
    PartLookup parts_;
    Profile profile_{};
    WeatherSample current_{};
    bool diagnostic_{}, skyAttempted_{};
    unsigned seed_{};
    float elapsed_{};
    UINT customImage_{};
    void SelectPanorama();
    std::filesystem::path state_;
    TerrainIndex index_;
    const TerrainLighting* terrain_=nullptr;
    std::vector<SceneLight> lights_;
    ULONGLONG lastTick_{};
    float dt_=0.f;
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
    Com<IDirect3DPixelShader9> sky_, compositeSky_;
    Target skyFront_,skyBack_,hemisphere_;
    unsigned long long probeFrame_{};
    Hour probeHour_{};
    Weather probeWeather_{};
    unsigned long long skyFrame_{};
    D3DMATRIX skyView_{}, skyProjection_{};
    Hour skyHour_{};
    Weather skyWeather_{};
    Target scene_, history_, meter_;
    bool temporalReady_=false;
    D3DMATRIX lastView_{}, lastProjection_{};
    float wetness_=0.f;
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
