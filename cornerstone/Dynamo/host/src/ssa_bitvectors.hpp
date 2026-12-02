#ifndef DYNAMO_SSA_BITVECTORS_HPP
#define DYNAMO_SSA_BITVECTORS_HPP

#include <dynamo/facet.hpp>
#include <dynamo/ssa.hpp>

namespace dynamo::detail {

struct SsaBvFunction {
    std::vector<unsigned> parameter_widths;
    unsigned result_width;
    std::string result;       // SMT-LIB2 bit-vector expression with scoped temporaries.
};

// The caller must first verify the input. Parameters are shared positional
// symbols arg0, arg1, ...; temporary symbols are distinct between the sides.
// Throws std::invalid_argument for a verified input outside the proof subset.
SsaBvFunction lower_ssa_bitvectors(const SsaProgram &program, bool candidate);

ProofResult unsupported_ssa_comparison(std::string reason);
ProofResult compare_ssa_bitvectors(const SsaBvFunction &source, const SsaBvFunction &candidate);

} // namespace dynamo::detail

#endif
