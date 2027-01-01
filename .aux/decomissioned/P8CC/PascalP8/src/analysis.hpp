#pragma once

#include "lowering.hpp"

namespace pascalp8::detail {

void register_diagnostics(sh_context*);

// Precondition: verify(module) has succeeded. Findings are advisory.
void analyze(sh_context*, const p8code::Module&, const InstructionLocations&);

} // namespace pascalp8::detail
