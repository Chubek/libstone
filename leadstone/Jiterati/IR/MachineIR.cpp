#include "Jiterati-MachineIR.hpp"

#include "IR.hpp"

#include <unordered_map>

namespace jiterati {
namespace {

Type lower_type(ir::Type type) {
    switch (type.scalar) {
        case ir::ScalarType::Void: return Type::void_ty();
        case ir::ScalarType::Bool: return Type::i1();
        case ir::ScalarType::I32: return Type::i32();
        case ir::ScalarType::I64: return Type::i64();
        case ir::ScalarType::F32: return Type::f32();
        case ir::ScalarType::F64: return Type::f64();
        case ir::ScalarType::Ptr: return Type::ptr();
    }
    return Type::void_ty();
}

std::optional<Opcode> lower_opcode(ir::TACOpcode op) {
    using TAC = ir::TACOpcode;
    switch (op) {
        case TAC::Nop: return std::nullopt;
        case TAC::Const: case TAC::Move: return Opcode::Copy;
        case TAC::Add: return Opcode::Add;
        case TAC::Sub: return Opcode::Sub;
        case TAC::Mul: return Opcode::Mul;
        case TAC::SDiv: return Opcode::SDiv;
        case TAC::UDiv: return Opcode::UDiv;
        case TAC::SRem: return Opcode::SRem;
        case TAC::URem: return Opcode::URem;
        case TAC::Neg: return Opcode::Neg;
        case TAC::And: return Opcode::And;
        case TAC::Or: return Opcode::Or;
        case TAC::Xor: return Opcode::Xor;
        case TAC::Shl: return Opcode::Shl;
        case TAC::LShr: return Opcode::LShr;
        case TAC::AShr: return Opcode::AShr;
        case TAC::Not: return Opcode::Not;
        case TAC::Eq: return Opcode::ICmpEq;
        case TAC::Ne: return Opcode::ICmpNe;
        case TAC::SLt: return Opcode::ICmpSLt;
        case TAC::SLe: return Opcode::ICmpSLe;
        case TAC::SGt: return Opcode::ICmpSGt;
        case TAC::SGe: return Opcode::ICmpSGe;
        case TAC::ULt: return Opcode::ICmpULt;
        case TAC::ULe: return Opcode::ICmpULe;
        case TAC::UGt: return Opcode::ICmpUGt;
        case TAC::UGe: return Opcode::ICmpUGe;
        case TAC::Select: return Opcode::Select;
        case TAC::Call: return Opcode::Call;
        case TAC::Return: return Opcode::Ret;
        case TAC::Branch: return Opcode::Br;
        case TAC::CondBranch: return Opcode::CondBr;
        case TAC::Phi: return Opcode::Phi;
    }
    return std::nullopt;
}

bool has_side_effects(Opcode op) {
    switch (op) {
        case Opcode::Call: case Opcode::Load: case Opcode::Store: case Opcode::Alloca:
        case Opcode::SDiv: case Opcode::UDiv: case Opcode::SRem: case Opcode::URem:
            return true;
        default:
            return opcode_is_terminator(op);
    }
}

MachineOperand lower_value(ir::TACValue const& value, bool definition = false) {
    using Kind = ir::TACValue::Kind;
    MachineOperand out;
    out.index = value.index;
    out.type = lower_type(value.type);
    out.text = value.str();
    out.is_def = definition;
    switch (value.kind) {
        case Kind::Invalid:
            break;
        case Kind::Temporary:
            out.kind = MachineOperandKind::VirtualRegister;
            break;
        case Kind::Parameter:
            out.kind = MachineOperandKind::Parameter;
            break;
        case Kind::Constant:
            out.kind = MachineOperandKind::Immediate;
            out.immediate = std::visit([](auto value) -> Constant { return value; }, value.constant);
            break;
    }
    return out;
}

MachineOperand block_operand(std::uint32_t id, std::string label) {
    return {MachineOperandKind::Block, id, Type::void_ty(), {}, std::move(label)};
}

MachineOperand symbol_operand(std::string name) {
    return {MachineOperandKind::Symbol, 0, Type::void_ty(), {}, std::move(name)};
}

} // namespace

MachineFunction lower_to_machine_ir(Function const& function) {
    MachineFunction out;
    out.name = function.name();
    out.return_type = function.ret_type();
    for (std::size_t i = 0; i < function.param_count(); ++i) {
        out.parameters.push_back({MachineOperandKind::Parameter, static_cast<std::uint32_t>(i),
                                  function.param_types()[i], {}, "%p" + std::to_string(i)});
    }
    std::unordered_map<Block const*, std::uint32_t> block_ids;
    for (auto const& block : function.blocks())
        block_ids.emplace(block.get(), static_cast<std::uint32_t>(block_ids.size()));

    std::unordered_map<std::uint32_t, Instruction const*> definitions;
    for (auto const& inst : function.instr_storage()) definitions.emplace(inst.id(), &inst);
    auto lower_value = [&](Value value) -> MachineOperand {
        if (value.is_const() && value.const_index() < function.const_count()) {
            Type type = function.const_type(value.const_index());
            Constant constant = function.const_value(value.const_index());
            return {MachineOperandKind::Immediate, 0, type, constant, constant_to_string(constant, type)};
        }
        if (!value.is_vreg())
            return {MachineOperandKind::Invalid, 0, Type::void_ty(), {}, value.to_string()};
        auto index = value.vreg_index();
        if (index < out.parameters.size()) return out.parameters[index];
        auto it = definitions.find(index);
        if (it == definitions.end()) return {};
        auto const& inst = *it->second;
        // Core IR constants are unattached Copy instructions. Rematerialize
        // them at their uses rather than inventing a MachineIR definition.
        if (!inst.parent() && inst.opcode() == Opcode::Copy && inst.operands().size() == 1 &&
            inst.operand(0).is_const() && inst.operand(0).const_index() < function.const_count()) {
            Constant constant = function.const_value(inst.operand(0).const_index());
            return {MachineOperandKind::Immediate, 0, inst.type(), constant,
                    constant_to_string(constant, inst.type())};
        }
        return {MachineOperandKind::VirtualRegister, index, inst.type(), {}, "%t" + std::to_string(index)};
    };

    for (auto const& block : function.blocks()) {
        MachineBlock lowered{block_ids.at(block.get()), block->name(), {}, {}};
        for (auto const* successor : block->successors()) lowered.successors.push_back(block_ids.at(successor));
        for (auto const* inst : block->instructions()) {
            Opcode op = inst->opcode();
            MachineInstruction machine;
            machine.opcode = opcode_name(op);
            machine.operation = op;
            machine.type = inst->type();
            machine.has_side_effects = has_side_effects(op);
            machine.is_terminator = inst->is_terminator() && op != Opcode::Call;
            machine.is_tail_call = inst->is_tail_call();
            machine.vector_width = inst->vector_width();
            if (!inst->type().is_void() && op != Opcode::Ret) {
                auto result = lower_value(Value::vreg(inst->id()));
                result.is_def = true;
                machine.operands.push_back(std::move(result));
            }
            if (op == Opcode::Phi) {
                for (std::size_t i = 0; i < inst->incoming_blocks().size(); ++i) {
                    auto const* pred = inst->incoming_blocks()[i];
                    machine.operands.push_back(block_operand(block_ids.at(pred), pred->name()));
                    machine.operands.push_back(lower_value(inst->operand(i * 2 + 1)));
                }
            } else if (op != Opcode::Br && op != Opcode::Alloca) {
                std::size_t first = op == Opcode::Call && !inst->operands().empty() ? 1 : 0;
                for (std::size_t i = first; i < inst->operands().size(); ++i)
                    machine.operands.push_back(lower_value(inst->operand(i)));
            }
            if (machine.is_terminator) {
                for (auto const* successor : block->successors())
                    machine.operands.push_back(block_operand(block_ids.at(successor), successor->name()));
            }
            if (op == Opcode::Call) machine.operands.push_back(symbol_operand(inst->name()));
            machine.comment = machine.opcode;
            for (auto const& operand : machine.operands) machine.comment += " " + operand.text;
            lowered.instructions.push_back(std::move(machine));
        }
        out.blocks.push_back(std::move(lowered));
    }
    return out;
}

MachineModule lower_to_machine_ir(Module const& module) {
    MachineModule out{module.name(), {}};
    for (auto const& function : module.functions()) out.functions.push_back(lower_to_machine_ir(*function));
    return out;
}

MachineFunction lower_to_machine_ir(ir::TACFunction const& function) {
    MachineFunction out;
    out.name = function.name;
    out.return_type = lower_type(function.return_type);
    for (std::size_t i = 0; i < function.parameters.size(); ++i) {
        auto const& param = function.parameters[i];
        out.parameters.push_back(lower_value(ir::TACValue::parameter(static_cast<std::uint32_t>(i), param.type, param.name)));
    }
    for (auto const& block : function.blocks) {
        MachineBlock lowered{block.id, block.label(), {}, {}};
        for (auto const& inst : block.instructions) {
            MachineInstruction machine;
            machine.operation = lower_opcode(inst.opcode);
            machine.opcode = machine.operation && inst.opcode != ir::TACOpcode::Const
                ? opcode_name(*machine.operation) : ir::tac_opcode_str(inst.opcode);
            machine.type = lower_type(inst.type);
            machine.comment = inst.str();
            machine.is_terminator = inst.is_terminator();
            machine.has_side_effects = machine.operation && has_side_effects(*machine.operation);
            if (inst.result) machine.operands.push_back(lower_value(*inst.result, true));
            auto lower_target = [&](ir::BlockId target) {
                auto const* destination = function.find_block(target);
                return block_operand(target, destination ? destination->label() : "bb" + std::to_string(target));
            };
            if (inst.opcode == ir::TACOpcode::Phi) {
                if (inst.targets.size() != inst.operands.size())
                    throw std::invalid_argument("TAC phi requires one predecessor block per operand");
                for (std::size_t i = 0; i < inst.targets.size(); ++i) {
                    auto target = inst.targets[i];
                    machine.operands.push_back(lower_target(target));
                    machine.operands.push_back(lower_value(inst.operands[i]));
                }
            } else {
                for (auto const& operand : inst.operands) machine.operands.push_back(lower_value(operand));
                for (auto target : inst.targets) {
                    machine.operands.push_back(lower_target(target));
                    if (machine.is_terminator) lowered.successors.push_back(target);
                }
            }
            if (!inst.symbol.empty()) machine.operands.push_back(symbol_operand(inst.symbol));
            lowered.instructions.push_back(std::move(machine));
        }
        out.blocks.push_back(std::move(lowered));
    }
    return out;
}

MachineModule lower_to_machine_ir(ir::TACModule const& module) {
    MachineModule out{module.name, {}};
    for (auto const& function : module.functions) out.functions.push_back(lower_to_machine_ir(function));
    return out;
}

} // namespace jiterati
