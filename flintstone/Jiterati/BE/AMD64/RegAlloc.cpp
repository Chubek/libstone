#include "RegAlloc.hpp"

#include <limits>

namespace jiterati::be::amd64 {
namespace {

bool can_use_parameter_registers(MachineFunction const& function) {
    if (function.blocks.size() != 1) return false;
    auto const& insts = function.blocks.front().instructions;
    if (insts.size() != 2 || insts[1].opcode != "ret") return false;
    auto const& arithmetic = insts[0];
    auto const& ops = arithmetic.operands;
    auto const& ret = insts[1].operands;
    return (arithmetic.opcode == "add" || arithmetic.opcode == "sub" ||
            arithmetic.opcode == "imul" || arithmetic.opcode == "and" ||
            arithmetic.opcode == "or" || arithmetic.opcode == "xor") &&
           (arithmetic.type == Type::i32() || arithmetic.type == Type::i64()) &&
           ops.size() == 3 && ops[1].kind == MachineOperandKind::Parameter &&
           ops[2].kind == MachineOperandKind::Parameter && ret.size() == 1 &&
           ret[0].key() == ops[0].key();
}

} // namespace

void allocate_registers(MachineFunction& function) {
    auto args = native_integer_args();
    if (function.parameters.size() > args.size())
        throw std::runtime_error("amd64: stack arguments are unsupported");
    if (can_use_parameter_registers(function)) {
        for (auto const& param : function.parameters)
            function.allocations[param.key()] = {MachineLocation::Kind::Register, reg_name(args.at(param.index)), 0, param.type};
        auto const& result = function.blocks[0].instructions[0].operands[0];
        function.allocations[result.key()] = {MachineLocation::Kind::Register, "rax", 0, result.type};
        return;
    }

    // Stable stack homes across CFG edges leave volatile scratch registers free.
    auto reserve = [&](MachineOperand const& operand) {
        if (function.location(operand)) return;
        if (function.stack_size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 24)
            throw std::runtime_error("amd64: stack frame is too large");
        function.stack_size += 8;
        auto offset = static_cast<std::int32_t>(function.stack_size);
        function.allocations[operand.key()] = {MachineLocation::Kind::Stack, {}, -offset, operand.type};
    };
    for (auto const& param : function.parameters) reserve(param);
    bool has_calls = false;
    std::size_t phi_slots = 0;
    for (auto const& block : function.blocks) {
        std::size_t phis = 0;
        for (auto const& inst : block.instructions) {
            has_calls |= inst.opcode == "call";
            if (inst.opcode == "phi") ++phis;
            for (auto const& operand : inst.operands) {
                if (operand.kind == MachineOperandKind::VirtualRegister) reserve(operand);
            }
        }
        phi_slots = std::max(phi_slots, phis);
    }
    if (phi_slots > (std::numeric_limits<std::int32_t>::max() - function.stack_size - 24) / 8)
        throw std::runtime_error("amd64: phi temporaries exceed the frame size limit");
    function.stack_size += phi_slots * 8;
    if (has_calls) {
        if (function.stack_size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 48)
            throw std::runtime_error("amd64: stack frame is too large");
#if defined(_WIN32)
        function.stack_size += 32; // Microsoft x64 shadow space for the callee.
#endif
        if (!function.stack_size) function.stack_size = 16;
    }
    function.stack_size = (function.stack_size + 15) & ~std::size_t{15};
}

} // namespace jiterati::be::amd64
