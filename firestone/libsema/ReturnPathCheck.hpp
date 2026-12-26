#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

struct ReturnPathPolicy {
    bool require_some_return = false;
    bool reject_reachable_cycles = false;
};

// Checks structural reachable exits. Optional cycle rejection is conservative:
// loops with an exit may still terminate in practice; no feasibility proof.
inline ir::Diagnostics check_return_paths(const ir::ControlFlowGraph& cfg, ReturnPathPolicy policy = {}) {
    ir::Diagnostics out;
    if (cfg.blocks().empty()) { ir::diagnose(out, "return.no_entry", "CFG has no entry"); return out; }
    auto reachable = cfg.graph().reachable(cfg.entry());
    bool saw_return = false;
    for (auto b : reachable) {
        const auto& ins = cfg.block(b).instructions;
        // Jumps and branches always have targets; an unterminated block is a fallthrough exit.
        if (ins.empty() || !ir::is_terminator(ins.back().opcode))
            ir::diagnose(out, "return.fallthrough", "reachable exit lacks a return", b);
        else if (ins.back().opcode == ir::Opcode::Return)
            saw_return = true;
    }
    if (policy.require_some_return && !saw_return)
        ir::diagnose(out, "return.none", "no return is reachable", cfg.entry());
    if (policy.reject_reachable_cycles) {
        std::set<ir::BlockId> self_loops;
        for (const auto& edge : cfg.graph().edges()) {
            if (edge.from == edge.to) self_loops.insert(edge.from);
        }
        for (const auto& component : cfg.graph().strongly_connected_components()) {
            if (component.empty() || !reachable.count(component.front())) continue;
            auto b = component.front();
            if (component.size() > 1 || self_loops.count(b))
                ir::diagnose(out, "return.cycle", "reachable cycle prevents a structural termination guarantee", b);
        }
    }
    return out;
}

} // namespace firestone::sema
