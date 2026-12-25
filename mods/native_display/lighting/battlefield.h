#pragma once
#include "damage.h"
#include "sdgo/sdgo_api.h"
#include <d3d9.h>
#include <memory>

namespace native_display {
// Reads the units of the running battle: which draw belongs to which armour
// part, how much health is left, and where a confirmed hit landed.
class Battlefield {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    Battlefield();
    ~Battlefield();
    bool Install(const SdgoApi* api, SdgoMod* mod, bool trace, bool wounds);
    // Call once per rendered frame, before the surface pass.
    void Frame(void* document);
    void Reset();
    const sdgo::graphics::PartDamage* Find(const float* world) const;
    unsigned Parts() const;
    unsigned Wounds() const;
};
}
