#pragma once
#include "EffectCheck.hpp"

namespace firestone::sema {

using EffectSummaryMap = std::map<std::string, std::set<Effect>>;
using FunctionBodies = std::map<std::string, std::reference_wrapper<const ir::ControlFlowGraph>>;

// Includes all blocks conservatively. Internal bodies take precedence over
// external declarations. Recursive components converge via finite set union.
inline EffectSummaryMap summarize_transitive_effects(const FunctionBodies& bodies,
                                                      const EffectSummaryMap& external = {}) {
    EffectSummaryMap summary = external;
    std::map<std::string, std::set<std::string>> edges;
    const std::set<Effect> unknown{Effect::Read, Effect::Write, Effect::Call};
    for (const auto& item : bodies) {
        auto& direct = summary[item.first];
        direct.clear();
        const auto& cfg = item.second.get();
        for (auto b : cfg.blocks()) for (const auto& i : cfg.block(b).instructions) {
            if (i.opcode == ir::Opcode::Load) direct.insert(Effect::Read);
            else if (i.opcode == ir::Opcode::Store) direct.insert(Effect::Write);
            else if (i.opcode == ir::Opcode::Call) {
                if (bodies.count(i.annotation)) edges[item.first].insert(i.annotation);
                else {
                    auto ext = external.find(i.annotation);
                    const auto& effects = ext == external.end() ? unknown : ext->second;
                    direct.insert(effects.begin(), effects.end());
                }
            }
        }
    }
    bool changed;
    do {
        changed = false;
        for (const auto& item : edges) {
            auto& target = summary.at(item.first);
            for (const auto& callee : item.second) {
                const auto& source = summary.at(callee);
                if (&target == &source) continue;
                auto size = target.size();
                target.insert(source.begin(), source.end());
                changed |= size != target.size();
            }
        }
    } while (changed);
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
