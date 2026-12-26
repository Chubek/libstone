#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

enum class Effect { Read, Write, Call };
using EffectSummaryMap = std::map<std::string, std::set<Effect>>;

struct EffectPolicy {
    bool allow_reads = true, allow_writes = true, allow_unknown_calls = true;
    EffectSummaryMap calls;
    static EffectPolicy pure() { EffectPolicy policy; policy.allow_reads = policy.allow_writes = policy.allow_unknown_calls = false; return policy; }
};

namespace detail {
inline std::set<Effect> instruction_effects(const ir::Instruction& instruction, const EffectSummaryMap& calls) {
    if (instruction.opcode == ir::Opcode::Load) return {Effect::Read};
    if (instruction.opcode == ir::Opcode::Store) return {Effect::Write};
    if (instruction.opcode != ir::Opcode::Call) return {};
    auto found = instruction.annotation.empty() ? calls.end() : calls.find(instruction.annotation);
    if (found != calls.end()) return found->second;
    return {Effect::Read, Effect::Write, Effect::Call};
}
} // namespace detail

inline std::set<Effect> effects(const ir::Instruction& instruction, const EffectPolicy& policy) {
    return detail::instruction_effects(instruction, policy.calls);
}

inline ir::Diagnostics check_effects(const ir::ControlFlowGraph& cfg, const EffectPolicy& policy) {
    ir::Diagnostics result;
    for (auto block : cfg.blocks()) {
        const auto& instructions = cfg.block(block).instructions;
        for (std::size_t n = 0; n < instructions.size(); ++n) {
            const auto& instruction = instructions[n];
            auto summary = effects(instruction, policy);
            if (summary.count(Effect::Read) && !policy.allow_reads) ir::diagnose(result, "effect.read", "memory read is forbidden", block, n);
            if (summary.count(Effect::Write) && !policy.allow_writes) ir::diagnose(result, "effect.write", "memory write is forbidden", block, n);
            if (summary.count(Effect::Call) && !policy.allow_unknown_calls) ir::diagnose(result, "effect.call", "unsummarized call is forbidden", block, n);
        }
    }
    return result;
}

} // namespace firestone::sema
