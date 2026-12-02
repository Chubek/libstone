#ifndef DYNAMO_INVARIANTS_HPP
#define DYNAMO_INVARIANTS_HPP

#include <dynamo/ssa.hpp>

namespace dynamo {

struct Invariant {
    std::string name; // Project label, distinct from the predicate kind.
    std::string kind;
    std::optional<std::int64_t> value; // params.value; only size predicates require it.
};

struct InvariantsContract {
    std::string ir;
    std::vector<Invariant> invariants;
};

enum class InvariantStatus { satisfied, violated, unknown };

struct InvariantResult {
    std::string name;
    std::string kind;
    InvariantStatus status;
    std::string detail;
};

// Parses dynamo.invariants.v1; malformed JSON/shape/parameters or duplicate
// labels throw std::invalid_argument. Caller validates the project JSON Schema.
InvariantsContract parse_invariants_contract(std::string_view json);

// Checks IR identity, parameters and profile name coverage. The four baseline
// names are reserved for verify_ssa_program; every other declared name needs
// an exact contract label. Throws std::invalid_argument on invalid input.
void validate_invariants_contract(const Model &model, const InvariantsContract &contract);

// Re-verifies SSA before evaluating any predicates. Invalid input throws
// std::invalid_argument; unsupported kinds return unknown, never satisfied.
// Results retain contract order. Truth conditions: docs/12-project-invariants.md.
std::vector<InvariantResult> evaluate_invariants(const Model &model, const SsaProgram &program,
                                                const InvariantsContract &contract);

} // namespace dynamo

#endif
