#pragma once

#include <string_view>

#include "sdgo/sdgo_api.h"

namespace sdgo::ui_localization::network_error_text {

// Returns a localized message for verified capsule network error strings, or
// nullptr to preserve the native dialog text untouched.
const wchar_t* Translate(std::wstring_view source) noexcept;

// Installs optional CMessageDialog::Init translation gated on verified
// ShowNetworkErrorDialog return sites. Returns true even if the optional
// dialog symbols are not declared in a minimal test fixture.
bool Install(const SdgoApi* api, SdgoMod* mod);
void Activate() noexcept;
void Deactivate() noexcept;

} // namespace sdgo::ui_localization::network_error_text
