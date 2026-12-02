#pragma once

#include <dynamo/ssa_compare.hpp>

namespace dynamo {

enum class SsaRewriteStatus { invalid, unchanged, rejected, proved };

struct SsaRewriteResult {
    SsaRewriteStatus status = SsaRewriteStatus::invalid;
    std::size_t removed = 0; // Zero unless a changed candidate was proved.
    SsaComparison comparison;
    std::optional<SsaProgram> candidate;
};

// Drop unobserved, pure values in the bounded acyclic integer subset. A
// changed candidate is made available only after structural and semantic checks.
SsaRewriteResult rewrite_ssa_rooted_dce(const Model &model, const SsaProgram &source);

} // namespace dynamo
