#pragma once

#include <dynamo/ssa_compare.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {

enum class SsaRewriteStatus { invalid, unchanged, rejected, proved, certified };

// Evidence recomputed by the structural checker, separate from an SMT verdict.
struct SsaRewriteCertificate {
    std::string rule;
    std::size_t checked = 0;
};

// One pass in a pipeline and how many instructions it folded, propagated or
// removed. A pass that runs and changes nothing reports zero.
struct SsaRewriteStep {
    std::string pass;
    std::size_t changed = 0;

    bool operator==(const SsaRewriteStep &) const = default;
};

struct SsaRewriteResult {
    SsaRewriteStatus status = SsaRewriteStatus::invalid;
    std::string rule; // Pass names joined by commas, in application order.
    std::vector<SsaRewriteStep> steps;
    // Instructions dropped from the emitted candidate. Zero unless a changed
    // candidate was checked; a verdict without a candidate reports no removal.
    std::size_t removed = 0;
    SsaComparison comparison;
    std::optional<SsaProgram> candidate;
    std::optional<SsaRewriteCertificate> certificate;
};

// The pass names `rewrite_ssa_pipeline` accepts, in a stable order:
// rooted-dce, const-fold, copy-prop, const-prop, algebraic, cse, loop-algebraic,
// branch-constants.
std::span<const std::string_view> ssa_rewrite_pass_names();

bool is_ssa_rewrite_pass(std::string_view name);

// Apply the named passes in order to a verified program in the bounded integer
// subset, then verify the result and prove return-value equivalence with the
// source. The exclusive loop-algebraic pipeline instead requires a checked
// structural certificate and reports certified with no SMT proof. A changed
// candidate requires its check to succeed; unknown never releases one. Throws
// std::invalid_argument for an unknown pass.
SsaRewriteResult rewrite_ssa_pipeline(const Model &model, const SsaProgram &source,
                                      std::span<const std::string> passes);

// Drop unobserved, pure values in the bounded acyclic integer subset. A
// changed candidate is made available only after structural and semantic checks.
SsaRewriteResult rewrite_ssa_rooted_dce(const Model &model, const SsaProgram &source);

// Independently verify both endpoints and check only the loop-algebraic.v1
// replacements in reachable cyclic blocks. Every other record must be equal.
// Returns no certificate for invalid/unsupported endpoints or zero replacements.
// Uses the SSA verifier's bounds; does not execute programs or call an SMT solver.
std::optional<SsaRewriteCertificate> check_ssa_loop_algebraic(
    const Model &model, const SsaProgram &source, const SsaProgram &candidate);

inline constexpr std::size_t ssa_branch_sweep_cap = 256;

// Specialize branch operands to proven i1 constants without changing the CFG
// or instruction count. A fixed-point budget refusal reports unknown and
// releases no candidate. The named pipeline pass runs alone with this cap.
SsaRewriteResult rewrite_ssa_branch_constants(
    const Model &model, const SsaProgram &source,
    std::size_t max_sweeps = ssa_branch_sweep_cap);

// Recompute the invariant on the exact source and independently check the
// candidate. No certificate means no authorization (including exhausted budgets).
std::optional<SsaRewriteCertificate> check_ssa_branch_constants(
    const Model &model, const SsaProgram &source, const SsaProgram &candidate,
    std::size_t max_sweeps = ssa_branch_sweep_cap);

} // namespace dynamo
