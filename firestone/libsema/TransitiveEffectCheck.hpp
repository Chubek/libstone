#pragma once
#include "EffectCheck.hpp"

namespace firestone::sema {

using FunctionBodies = std::map<std::string, std::reference_wrapper<const ir::ControlFlowGraph>>;

// Includes all blocks conservatively. Internal bodies take precedence over
// external declarations. Recursive components converge via finite set union.
inline EffectSummaryMap summarize_transitive_effects(const FunctionBodies& bodies,
                                                      const EffectSummaryMap& external = {}) {
    EffectSummaryMap summary = external;
    std::map<std::string, std::set<std::string>> callers;
    std::set<std::string> pending;
    for (const auto& item : bodies) {
        const auto& [name, body] = item;
        auto& direct = summary[name];
        direct.clear();
        const auto& cfg = body.get();
        for (auto block : cfg.blocks()) {
            for (const auto& instruction : cfg.block(block).instructions) {
                const auto& callee = instruction.annotation;
                if (instruction.opcode == ir::Opcode::Call && !callee.empty() && bodies.count(callee)) {
                    if (callee != name) callers[callee].insert(name);
                } else {
                    auto effects = detail::instruction_effects(instruction, external);
                    direct.insert(effects.begin(), effects.end());
                }
            }
        }
        if (!direct.empty()) pending.insert(name);
    }

    // Visit callers only when a callee has acquired effects to propagate.
    while (!pending.empty()) {
        const auto callee = *pending.begin();
        pending.erase(pending.begin());
        auto dependents = callers.find(callee);
        if (dependents == callers.end()) continue;
        const auto& source = summary.at(callee);
        for (const auto& caller : dependents->second) {
            auto& target = summary.at(caller);
            auto size = target.size();
            target.insert(source.begin(), source.end());
            if (size != target.size()) pending.insert(caller);
        }
    }
    return summary;
}

inline ir::Diagnostics check_transitive_effects(const FunctionBodies& bodies,
                                                EffectPolicy policy) {
    policy.calls = summarize_transitive_effects(bodies, policy.calls);
    ir::Diagnostics out;
    for (const auto& item : bodies) {
        auto errors = check_effects(item.second.get(), policy);
        for (auto& d : errors) { d.message = item.first + ": " + d.message; out.push_back(std::move(d)); }
    }
    return out;
}

} // namespace firestone::sema
