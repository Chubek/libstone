#pragma once

#include "frontend.hpp"
#include "../trace_ir.hpp"

namespace limestone::traceml::ltrace {

const char* opcode_name(cesk_theta::Opcode) noexcept;

struct Analysis {
  size_t constants = 0, loads = 0, stores = 0, branches = 0, backward_edges = 0;
};

Result<Analysis> analyze(std::span<const cesk_theta::Instruction>);
Result<int> validate(const ccamr_frontend::Module&);
struct Rewrite {
  trace_ir::Trace trace;
  trace_ir::OptimizationReport report;
};
// Structural verification before and after the existing trace optimizer.
// Not a proof that arbitrary code is equivalent to its source.
Result<Rewrite> rewrite(const trace_ir::Trace&);
Result<trace_ir::Trace> structured(const ccamr_frontend::Module&,
                                 const cesk_theta::LoopTrace&, uint32_t id);
Result<cesk_theta::ExecutionResult> resume(const ccamr_frontend::Module&,
                                         const cesk_theta::ExecutionResult&,
                                         cesk_theta::ExecutionOptions = {});

} // namespace limestone::traceml::ltrace
