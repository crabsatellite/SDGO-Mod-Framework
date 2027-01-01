#pragma once
#include "damage.h"
#include <d3d9.h>
#include <filesystem>
#include <functional>
#include <string>
#include <memory>
#include <vector>

namespace sdgo::graphics {
struct DrawCall;
struct Environment;
struct TerrainKey;
struct SceneLight {
    float xyz[3], radius, rgb[3], strength;
};
struct Water {
    float x, level, z, extentX, extentZ, dirX, dirZ;
};
struct WorldStats {
    unsigned submitted{}, meshes{}, actorShaders{}, skipped{}, effects{}, shadowDraws{}, materialDraws{};
    unsigned nearLights{}, waterPlanes{}, waterSamples{}, surfaceSamples{}, shadowSamples{}, mirrorSamples{}, mirrorDraws{};
    unsigned shelterDraws{}, shelterSamples{};
    unsigned refined{}, unitParts{}, wounded{}, materialsReady{}, materialMiB{};
    unsigned offscreen{}, faded{}, shadowSkips{}, veils{};
};
struct MaterialOptions {
    bool enabled=false, trace=false;
    std::filesystem::path root;
    size_t budget=384u<<20;
};
struct WorldFrame {
    D3DMATRIX view{}, projection{};
    float sun[3]{};
    float seconds{}, dt{}, rain{}, wetness{};
    bool space{}, night{}, snow{}, castShadows=true;
    const std::vector<Water>* water{};
    const std::vector<SceneLight>* lamps{};
    // Armour state of the unit part drawn with this world matrix, if any.
    std::function<const PartDamage*(const float*,bool visible)> part;
};

// Additional render passes operate on the exact geometry submitted this frame.
// Submission lists end at Present. A bounded cache keeps active resources
// alive across frames and is flushed before a reset or scene teardown.
class World {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    World();
    ~World();
    World(const World&)=delete;
    World& operator=(const World&)=delete;
    using Logger=std::function<void(const std::string&)>;
    bool Create(IDirect3DDevice9* dev, HMODULE compiler, const std::filesystem::path& folder, UINT w, UINT h, const Logger& log,
                const MaterialOptions& materials={});
    void Reset();
    void Begin();
    void Terrain(const TerrainKey& key);
    void Record(const DrawCall& draw);
    void Render(const WorldFrame& args);
    void Bind();
    // Original colour and metalness, for the relighting pass only.
    IDirect3DTexture9* Reference() const;
    void Finish();
    WorldStats Stats(bool readback=false) const;
};
}
