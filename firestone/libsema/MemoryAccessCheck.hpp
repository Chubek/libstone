#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

// Frontends opt into typed-address checking by assigning pointer type names
// to pointee types. This does not prove bounds, lifetime, or aliasing.
struct MemoryAccessPolicy {
    std::map<std::string, ir::Type> pointees;
    bool require_known_pointee = true;
};
inline ir::Diagnostics check_memory_access(const ir::Instruction& i, const MemoryAccessPolicy& policy,
                                           const std::function<ir::Type(ir::ValueId)>& resolve) {
    ir::Diagnostics out;
    if (i.opcode != ir::Opcode::Load && i.opcode != ir::Opcode::Store) return out;
    if (i.operands.size() != (i.opcode == ir::Opcode::Load ? 1u : 2u)) {
        ir::diagnose(out, "memory.arity", "incorrect memory operand count"); return out;
    }
    const auto type_of = [&](const ir::Operand& operand) {
        return operand.kind == ir::OperandKind::Value && operand.value == ir::invalid_id
               ? ir::Type{} : ir::operand_type(operand, resolve);
    };
    const auto& operand = i.operands[0];
    const auto address = type_of(operand);
    if ((operand.kind != ir::OperandKind::Value && operand.kind != ir::OperandKind::Symbol) ||
        address.kind != ir::TypeKind::Pointer || !address.valid_value()) {
        ir::diagnose(out, "memory.address_type", "memory address must be a pointer"); return out;
    }
    const auto value = i.opcode == ir::Opcode::Load ? i.type : type_of(i.operands[1]);
    if (!value.valid_value())
        ir::diagnose(out, "memory.value_type", "access value has no valid type");

    auto pointee = policy.pointees.find(address.name);
    if (pointee == policy.pointees.end()) {
        if (policy.require_known_pointee) ir::diagnose(out, "memory.unknown_pointee", "pointer has no known pointee type");
        return out;
    }
    if (!pointee->second.valid_value()) {
        ir::diagnose(out, "memory.invalid_pointee", "invalid registered pointee type"); return out;
    }
    if (value.valid_value() && value != pointee->second)
        ir::diagnose(out, "memory.pointee_type", "access value type differs from pointer pointee");
    return out;
}
inline ir::Diagnostics check_memory_access(const ir::ControlFlowGraph& cfg, const MemoryAccessPolicy& policy,
                                           const std::function<ir::Type(ir::ValueId)>& resolve) {
    ir::Diagnostics out;
    for (auto b : cfg.blocks()) {
        const auto& ins = cfg.block(b).instructions;
        for (std::size_t n = 0; n < ins.size(); ++n)
            ir::append_diagnostics(out, check_memory_access(ins[n], policy, resolve), b, n);
    }
    return out;
}

} // namespace firestone::sema
