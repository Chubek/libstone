#ifndef DYNAMO_SSA_COMPARE_HPP
#define DYNAMO_SSA_COMPARE_HPP

#include <dynamo/facet.hpp>
#include <dynamo/ssa.hpp>

namespace dynamo {

struct SsaComparison {
    std::vector<SsaDiagnostic> source_diagnostics;
    std::vector<SsaDiagnostic> candidate_diagnostics;
    // Absent if either program failed SSA verification. Unsupported programs
    // or incompatible signatures yield an explicit unknown, never proved.
    std::optional<ProofResult> proof;
};

// Compare the returned bit-vector of two verified, supported SSA programs
// for all shared positional inputs. This does not run or adopt a rewrite.
SsaComparison compare_ssa_programs(const Model &model, const SsaProgram &source,
                                   const SsaProgram &candidate);

} // namespace dynamo

#endif
