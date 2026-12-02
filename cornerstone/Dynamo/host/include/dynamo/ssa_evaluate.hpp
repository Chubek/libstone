#ifndef DYNAMO_SSA_EVALUATE_HPP
#define DYNAMO_SSA_EVALUATE_HPP

#include <dynamo/ssa.hpp>

#include <span>

namespace dynamo {

enum class SsaEvaluationStatus { returned, budget_exhausted, invalid_program, invalid_inputs };

struct SsaEvaluationValue {
    unsigned width;
    std::uint64_t bits;
};

struct SsaEvaluation {
    SsaEvaluationStatus status;
    // Present only when a value was returned (a void return has no value).
    std::optional<SsaEvaluationValue> result;
    std::vector<SsaDiagnostic> diagnostics; // Verification or input errors only.
    std::size_t steps;
};

inline constexpr std::size_t ssa_evaluation_step_cap = 100'000;

// Verify the whole program before validating inputs or executing. Inputs are
// positional unsigned bit patterns: provide exactly one per parameter, with
// all bits above the declared width zero. Validation failures take zero steps.
//
// Each executed instruction, including each phi and each terminator, costs
// one step. The allowance is min(step_limit, ssa_evaluation_step_cap); a zero
// limit executes nothing. Reaching a return on the last allowed step succeeds;
// needing any further step yields budget_exhausted with no result.
//
// Arithmetic wraps at the declared width, literals use two's complement,
// and eq yields an i1. Branches take their first target for true. All phis
// read the selected predecessor's values before any phi result is assigned.
// This evaluates one concrete run, with no effects, Lua execution or proof.
[[nodiscard]] SsaEvaluation evaluate_ssa_program(const Model &model, const SsaProgram &program,
                                                 std::span<const std::uint64_t> inputs,
                                                 std::size_t step_limit);

} // namespace dynamo

#endif
