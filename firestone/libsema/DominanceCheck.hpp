#pragma once
#include "UseDefIndex.hpp"

namespace firestone::sema {

// Checks raw SSA-form CFGs, including edge uses of phi operands. Malformed
// phi labels are reported by check_phis; they cannot establish dominance.
inline ir::Diagnostics check_value_dominance(const ir::ControlFlowGraph& cfg,
                                             const std::set<ir::ValueId>& parameters = {}) {
    UseDefIndex index(cfg, parameters);
    auto out = index.check_unique_definitions();
    if (index.uses().empty()) return out;
    const auto dom = cfg.dominators();
    std::set<std::pair<ir::BlockId, ir::BlockId>> edges;
    for (const auto& edge : cfg.graph().edges()) {
        if (edge.kind == ir::EdgeKind::Control) edges.emplace(edge.from, edge.to);
    }
    for (const auto& item : index.uses()) {
        const auto& defs = index.definitions(item.first);
        for (const auto& use : item.second) {
            if (item.first == ir::invalid_id || defs.empty()) {
                ir::diagnose(out, "ssa.undefined_use", "value " + std::to_string(item.first) + " has no definition",
                             use.block, use.instruction);
                continue;
            }
            if (defs.size() != 1 || defs.front().parameter) continue;
            auto at = use.block;
            auto position = use.instruction;
            if (cfg.block(at).instructions[position].opcode == ir::Opcode::Phi) {
                if (!use.incoming || !edges.count({*use.incoming, at})) continue;
                at = *use.incoming;
                position = cfg.block(at).instructions.size();
                if (position && ir::is_terminator(cfg.block(at).instructions.back().opcode)) --position;
            }
            const auto& d = defs.front();
            if (!dom.at(at).count(d.block) || (d.block == at && d.instruction >= position))
                ir::diagnose(out, "ssa.use_dominance", "definition of value " + std::to_string(item.first) + " does not dominate use",
                             use.block, use.instruction);
        }
    }
    return out;
}

} // namespace firestone::sema
