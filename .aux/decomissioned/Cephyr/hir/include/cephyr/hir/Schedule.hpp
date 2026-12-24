#pragma once

#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/Analysis.hpp>
#include <cephyr/hir/Catalog.hpp>
#include <cephyr/hir/HIR.hpp>

#include <string>
#include <vector>

namespace cephyr::hir {

struct ScheduleResult {
    bool ok = false;
    std::vector<std::vector<unsigned>> order; // Per block, instruction indices.
    unsigned critical_path = 0;
    unsigned estimated_cycles = 0;
    unsigned scheduled_instructions = 0;
    unsigned resource_stalls = 0;
};

[[nodiscard]] unsigned op_latency(Op op, const ScheduleConfig &config);

// Deterministic, dependency-preserving list scheduling. Pure operations may be
// reordered; loads, stores and calls keep their relative order. The function's
// instruction order is rewritten to the schedule only on success.
[[nodiscard]] bool schedule_function(Function &function, const Facts &facts,
                                     const ScheduleConfig &config, ScheduleResult &result,
                                     cephyr::Diagnostics &diagnostics, const std::string &file);

} // namespace cephyr::hir
