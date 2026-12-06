#pragma once

#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/Analysis.hpp>
#include <cephyr/hir/Catalog.hpp>
#include <cephyr/hir/HIR.hpp>

#include <string>

namespace cephyr::hir {

struct LowerResult {
    bool ok = false;
    std::string mir;
    unsigned mir_bytes = 0;
    unsigned functions = 0;
    unsigned imports = 0;
    unsigned values = 0;
    unsigned blocks = 0;
    unsigned instructions = 0;
};

// Lower a verified, scheduled HIR module to bounded Archon MachineIR v1 text.
// The module must be acyclic in its block reachability (unreachable blocks are
// rejected here; the pipeline removes them before calling).
[[nodiscard]] bool lower_to_mir(const Module &module, LowerResult &result,
                                cephyr::Diagnostics &diagnostics, const std::string &file);

} // namespace cephyr::hir
