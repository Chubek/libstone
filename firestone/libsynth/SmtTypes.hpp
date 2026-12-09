#ifndef FIRESTONE_LIBSYNTH_SMT_TYPES_HPP
#define FIRESTONE_LIBSYNTH_SMT_TYPES_HPP

#include "Common.hpp"
#include <optional>
#include <string>

namespace libstone::firestone::synth {

enum class SmtStatus { Sat, Unsat, Unknown };

struct SymbolicQueries {
    std::string violations;
    std::string undefined_predicates; // Empty if neither predicate is present.
};

// Solver adapters must return input values in requested symbol order, decoding
// signed bit-vectors and Booleans. Sat without a requested model is not a witness.
struct SmtModelAnswer {
    SmtStatus status = SmtStatus::Unknown;
    std::optional<Inputs> inputs = std::nullopt;
};

} // namespace libstone::firestone::synth
#endif
