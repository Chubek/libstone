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
        if (!ins.empty() && ins.back().opcode == ir::Opcode::Return) saw_return = true;
        else if (cfg.successors(b).empty())
            ir::diagnose(out, "return.fallthrough", "reachable exit lacks a return", b);
    }
    if (policy.require_some_return && !saw_return)
        ir::diagnose(out, "return.none", "no return is reachable", cfg.entry());
    if (policy.reject_reachable_cycles) {
        for (const auto& component : cfg.graph().strongly_connected_components()) {
            if (component.empty() || !reachable.count(component.front())) continue;
            auto b = component.front();
            auto successors = cfg.successors(b);
            if (component.size() > 1 || std::find(successors.begin(), successors.end(), b) != successors.end())
                ir::diagnose(out, "return.cycle", "reachable cycle prevents a structural termination guarantee", b);
        }
    }
    return out;
}

} // namespace firestone::sema
