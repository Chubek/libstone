#pragma once
#include "UseDefIndex.hpp"

namespace firestone::sema {

struct UnusedValuePolicy { bool report_parameters = false; bool report_effectful_results = false; };
// Reports zero syntactic uses, not dead-code elimination. A use in an
// unreachable block still counts, and effectful instructions are not removed.
inline ir::Diagnostics check_unused_values(const ir::ControlFlowGraph& cfg,
                                           const std::set<ir::ValueId>& parameters = {},
                                           UnusedValuePolicy policy = {}) {
    UseDefIndex index(cfg, parameters);
    ir::Diagnostics out;
    for (const auto& item : index.definitions()) {
        if (item.second.size() != 1 || item.first == ir::invalid_id || !index.uses(item.first).empty()) continue;
        const auto& d = item.second.front();
        if (d.parameter ? !policy.report_parameters :
            (!policy.report_effectful_results && ir::is_effectful(cfg.block(d.block).instructions[d.instruction].opcode))) continue;
        ir::diagnose(out, "value.unused", "value " + std::to_string(item.first) + " has no uses", d.block, d.instruction);
    }
    return out;
}

} // namespace firestone::sema
