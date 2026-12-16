#pragma once

#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/Analysis.hpp>
#include <cephyr/hir/Catalog.hpp>
#include <cephyr/hir/HIR.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace cephyr::hir {

struct RewriteStats {
    unsigned rewrites = 0;
    unsigned rule_matches = 0;
    unsigned iterations = 0;
    unsigned memo_hits = 0;
    unsigned memo_misses = 0;
    unsigned cse_eliminated = 0;
    unsigned dce_removed = 0;
    unsigned block_params_folded = 0;
    unsigned branches_simplified = 0;
};

struct RewriteOptions {
    unsigned max_iterations = 32;
    bool enable_cse = true;
    bool enable_dce = true;
    bool enable_block_params = true;
    bool enable_branches = true;
};

// Apply the selected rewrite passes to one function in fixpoint order. The
// function is left unchanged when a structural problem is detected; callers
// should run verify_function afterwards. Facts must match the input function.
[[nodiscard]] bool rewrite_function(Function &function, const std::vector<const RewritePass *> &passes,
                                    const AnalysisOptions &analysis_options,
                                    RewriteOptions options, RewriteStats &stats,
                                    cephyr::Diagnostics &diagnostics, const std::string &file,
                                    const Module *module = nullptr);

// Exposed for the scheduler and tests. A structural key ignores value IDs and
// names, so two equal pure expressions share a key.
[[nodiscard]] std::uint64_t structural_key(const Function &function, unsigned value);

} // namespace cephyr::hir
