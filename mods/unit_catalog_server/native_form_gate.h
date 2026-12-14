#pragma once
#include "human_build_capture.h"
#include "sdgo/unit_form_preflight.h"
#include "sdgo/unit_form_gate_state.h"
#include "sdgo/skill_identity.h"

namespace unit_catalog_server {
bool InstallFormGate(const SdgoApi*,SdgoMod*,std::shared_ptr<const sdgo::unit_forms::GraphBindings>,
                     const std::map<std::uint32_t,sdgo::unit_forms::BattleDefinition>*,
                     const HumanBuildCapture*,const sdgo::skill_identity::Lookup&,std::string&);
bool ForceServerFormSwap(void* room, std::uint32_t humanIndex, void* pilot, void* unitSlot,
                         std::uint32_t targetUnitId,
                         int(__thiscall* broadcast)(std::uint8_t*, std::uint8_t*, std::uint32_t, std::uint32_t*));
SdgoUnitFormGateStateV1 ReadFormGateState();
SdgoUnitFormRebindStateV1 ReadFormRebindState();
} // namespace unit_catalog_server
