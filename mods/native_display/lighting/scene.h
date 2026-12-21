#pragma once
#include "sdgo/sdgo_api.h"

namespace native_display {
bool InstallLighting(const SdgoApi* api, SdgoMod* mod, const bool* menu, bool singleSample);
}
