#pragma once

#include "form_chain_runtime.h"
#include "sdgo/unit_form_graph.h"

namespace sdgo::conditional_forms {

enum class Admission { unmanaged, refused, queued };

bool Attach(const SdgoApi*, SdgoMod*, const unit_forms::GraphBindings&,
            unit_form_chain::GridData, unit_form_chain::GridFind);
bool Enabled();
Admission Queue(void* controller, bool automatic);
bool QueueScriptedTarget(void* controller, std::uint32_t targetUnitId);
void Cancel(void* controller);
std::uint32_t AcknowledgedTarget(std::uint8_t* unit);
bool HasDeclaredRoute(const std::uint8_t* unit, std::uint32_t from, std::uint32_t to);
void Commit(std::uint8_t* unit, std::uint32_t target);
void Forget(std::uint8_t* unit);
}
