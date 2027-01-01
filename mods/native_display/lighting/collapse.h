#pragma once
#include "rubble.h"
#include "world_device.h"
#include "sdgo/sdgo_api.h"
#include <memory>

namespace sdgo::graphics { struct TerrainKey; }

namespace native_display {
// Buildings the game reports as destroyed come down in pieces of their own
// walls. The game still swaps in its ruin, its debris and its collision.
class Collapse {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    using DrawQueue=void(__thiscall*)(void*);
    struct Dust { sdgo::graphics::Point3 at; float size{}; };
    // A hit on a building that still stands, or its end.
    struct Strike { std::uint32_t object{}; void* model{}; sdgo::graphics::Point3 at, direction; int damage{}, health{}, maximum{}; unsigned weapon{}; bool destroyed{}; };
    Collapse();
    ~Collapse();
    bool Install(const SdgoApi* api, SdgoMod* mod, bool trace, sdgo::graphics::WorldDevice* facade, DrawQueue draw, BYTE** document, bool fall);
    // The renderer and device of the running battle; nothing is taken before.
    void Attach(void* renderer, IDirect3DDevice9* device, const sdgo::graphics::TerrainKey* terrain, bool weightless);
    // Once per frame, in the first pass: lets time pass.
    void Advance(float seconds);
    // In every pass that draws the solid scene.
    void Draw();
    std::vector<Dust> TakeDust();
    std::vector<Strike> TakeStrikes();
    void Lost();
    unsigned Falling() const;
};
}
