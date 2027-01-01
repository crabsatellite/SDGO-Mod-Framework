#pragma once
#include "sdgo/sdgo_api.h"
#include <d3d9.h>

namespace native_display {
// The game only submits what the camera sees. Objects behind or beside the
// camera still shade the visible ground, so their shadows used to come and go
// while the camera turned. This asks the map's own index for them and submits
// them once more, for the shadow map alone.
class OffscreenCasters {
public:
    using DrawQueue=void(__thiscall*)(void*);
    bool Install(const SdgoApi* api, SdgoMod* mod);
    // Returns how many objects were submitted. The sun points at the light.
    unsigned Submit(void* document, const D3DMATRIX& view, const float sun[3], DrawQueue draw);
};
}
