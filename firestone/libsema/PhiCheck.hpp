#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

// The predecessor set is by block, not by parallel CFG edge.
inline ir::Diagnostics check_phis(const ir::ControlFlowGraph& cfg) {
    ir::Diagnostics out;
    const auto blocks = cfg.blocks();
    if (blocks.empty()) return out;
    const auto entry = cfg.entry();
    for (auto b : blocks) {
        std::optional<std::set<ir::BlockId>> expected;
        bool past_phi = false;
        const auto& instructions = cfg.block(b).instructions;
        for (std::size_t n = 0; n < instructions.size(); ++n) {
            const auto& i = instructions[n];
            if (i.opcode != ir::Opcode::Phi) { past_phi = true; continue; }
            if (!expected) {
                auto predecessors = cfg.predecessors(b);
                expected.emplace(predecessors.begin(), predecessors.end());
            }
            if (b == entry) ir::diagnose(out, "phi.entry", "entry has no incoming edge on first execution", b, n);
            if (past_phi) ir::diagnose(out, "phi.position", "phi occurs after a non-phi instruction", b, n);
            if (!i.result || *i.result == ir::invalid_id || i.operands.empty() || i.incoming_blocks.size() != i.operands.size())
                ir::diagnose(out, "phi.shape", "phi requires a valid result identifier and matching nonempty labels and values", b, n);
            std::set<ir::BlockId> seen;
            for (auto p : i.incoming_blocks) {
                if (!expected->count(p)) ir::diagnose(out, "phi.predecessor", "phi label is not a predecessor", b, n);
                if (!seen.insert(p).second) ir::diagnose(out, "phi.duplicate", "phi repeats a predecessor", b, n);
            }
            for (auto p : *expected) if (!seen.count(p))
                ir::diagnose(out, "phi.missing", "phi does not cover predecessor " + std::to_string(p), b, n);
        }
    }
    return out;
}

} // namespace firestone::sema
