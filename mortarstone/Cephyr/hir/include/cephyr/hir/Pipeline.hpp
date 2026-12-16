#pragma once

#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/Analysis.hpp>
#include <cephyr/hir/Catalog.hpp>
#include <cephyr/hir/HIR.hpp>
#include <cephyr/hir/Lower.hpp>
#include <cephyr/hir/Rewrite.hpp>
#include <cephyr/hir/Schedule.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace cephyr::hir {

struct PipelineOptions {
    std::string catalog_directory;
    unsigned optimization = 2;
    std::vector<std::string> passes;
    std::vector<std::string> analyses;
    std::vector<std::string> lowerings;
    ScheduleConfig schedule;
    bool schedule_enabled = true;
    bool enable_cse = true;
    bool enable_dce = true;
    bool enable_block_params = true;
    bool enable_branches = true;
    unsigned max_iterations = 32;
    bool use_cache = true;
    std::string cache_directory;
    bool verify_mir = true;
};

struct PipelineStats {
    unsigned function_count = 0;
    unsigned block_count = 0;
    unsigned instruction_count = 0;
    unsigned rewrites = 0;
    unsigned rule_matches = 0;
    unsigned iterations = 0;
    unsigned memo_hits = 0;
    unsigned memo_misses = 0;
    unsigned analysis_hits = 0;
    unsigned analysis_misses = 0;
    unsigned cache_hits = 0;
    unsigned cache_misses = 0;
    unsigned cse_eliminated = 0;
    unsigned dce_removed = 0;
    unsigned block_params_folded = 0;
    unsigned branches_simplified = 0;
    unsigned scheduled_cycles = 0;
    unsigned critical_path = 0;
    unsigned peak_live = 0;
    unsigned mir_bytes = 0;
    unsigned hir_bytes = 0;
    unsigned analysis_count = 0;
    unsigned long long wall_ns = 0;
    std::string catalog_fingerprint;
};

struct PipelineResult {
    bool ok = false;
    bool cache_hit = false;
    std::string mir;
    std::string canonical_hir;
    std::string analysis_json;
    PipelineStats stats;
};

// Run parse -> verify -> analyse -> rewrite -> schedule -> lower -> verify MIR.
// All failures are reported through Cephyr's Diagnostics collector. The
// returned MIR is published only when every stage succeeds.
[[nodiscard]] PipelineResult run_pipeline(std::string_view source, std::string_view filename,
                                          const PipelineOptions &options,
                                          cephyr::Diagnostics &diagnostics);

[[nodiscard]] std::string default_cache_directory();

} // namespace cephyr::hir
