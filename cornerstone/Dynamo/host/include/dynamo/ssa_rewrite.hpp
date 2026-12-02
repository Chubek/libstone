#pragma once

#include <dynamo/ssa_compare.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {

enum class SsaRewriteStatus { invalid, unchanged, rejected, proved };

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
    // candidate was proved; a verdict without a candidate reports no removal.
    std::size_t removed = 0;
    SsaComparison comparison;
    std::optional<SsaProgram> candidate;
};

// The pass names `rewrite_ssa_pipeline` accepts, in a stable order:
// rooted-dce, const-fold, copy-prop, const-prop, algebraic, cse.
std::span<const std::string_view> ssa_rewrite_pass_names();

bool is_ssa_rewrite_pass(std::string_view name);

// Apply the named passes in order to a verified program in the bounded integer
// subset, then verify the result and prove return-value equivalence with the
// source. A changed candidate is available only after both checks; an unknown
// proof never releases one. Throws std::invalid_argument for an unknown pass.
SsaRewriteResult rewrite_ssa_pipeline(const Model &model, const SsaProgram &source,
                                      std::span<const std::string> passes);

// Drop unobserved, pure values in the bounded acyclic integer subset. A
// changed candidate is made available only after structural and semantic checks.
SsaRewriteResult rewrite_ssa_rooted_dce(const Model &model, const SsaProgram &source);

} // namespace dynamo
