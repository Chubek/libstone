#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

struct OpcodePolicy {
    std::optional<std::set<ir::Opcode>> allowed;
    std::set<ir::Opcode> forbidden;
    bool permits(ir::Opcode opcode) const {
        return !forbidden.count(opcode) && (!allowed || allowed->count(opcode));
    }
};

// Applies to every emitted instruction, including unreachable code.
inline ir::Diagnostics check_opcodes(const ir::ControlFlowGraph& cfg, const OpcodePolicy& policy) {
    ir::Diagnostics out;
    for (auto b : cfg.blocks()) {
        const auto& ins = cfg.block(b).instructions;
        for (std::size_t n = 0; n < ins.size(); ++n) if (!policy.permits(ins[n].opcode))
            ir::diagnose(out, "opcode.forbidden", "instruction is forbidden by opcode policy", b, n);
    }
    return out;
}

} // namespace firestone::sema
