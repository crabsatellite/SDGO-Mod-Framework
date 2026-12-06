#pragma once

#include "form_chain_runtime.h"
#include "sdgo/unit_form_graph.h"

namespace sdgo::conditional_forms {

enum class Admission { unmanaged, refused, queued };

bool Attach(const SdgoApi*, SdgoMod*, const unit_forms::GraphBindings&,
            unit_form_chain::GridData, unit_form_chain::GridFind);
bool Enabled();
Admission Queue(void* controller, bool automatic);
void Cancel(void* controller);
std::uint32_t Acknowledged(std::uint8_t* unit, std::uint32_t controllerTarget);
void Commit(std::uint8_t* unit, std::uint32_t target);
void Forget(std::uint8_t* unit);
}
