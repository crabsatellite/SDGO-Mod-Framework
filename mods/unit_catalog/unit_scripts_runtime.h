#pragma once

#include <cstdint>
#include <string>

#include "sdgo/sdgo_api.h"
#include "sdgo/unit_script_vm.h"

namespace sdgo::unit_scripts_client {

bool Attach(const SdgoApi* api, SdgoMod* mod,
            const std::wstring& primaryDir, std::uint32_t primaryCatalogHash,
            const std::wstring& presetDir, std::uint32_t presetCatalogHash);

bool Enabled() noexcept;

void ObserveUnit(std::uint8_t* unit);
void Tick(std::uint8_t* localUnit);
void Forget(std::uint8_t* unit);

bool CanTransform(std::uint8_t* unit, std::uint32_t fromUnitId,
                  std::uint32_t toUnitId, bool isManual);
bool IsSlotBlocked(std::uint8_t* unit, std::uint32_t slotIndexZeroBased);
bool HasUnitScript(std::uint32_t rootUnitId, std::uint32_t currentUnitId) noexcept;

SdgoUnitScriptsStateV1 ReadState() noexcept;

} // namespace sdgo::unit_scripts_client
