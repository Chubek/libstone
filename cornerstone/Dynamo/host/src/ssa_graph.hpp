#pragma once

#include <dynamo/ssa.hpp>

#include <libir/SimpleSSAGraph.hpp>

namespace dynamo::detail {

// Populates the Firestone graph only if verification succeeds.
std::vector<SsaDiagnostic> verify_ssa_with_graph(const Model &model, const SsaProgram &program,
                                                 firestone::ir::SimpleSSAGraph &graph);

} // namespace dynamo::detail
