#include "ISel.hpp"

namespace jiterati::be::amd64 {
namespace {

char const* opcode(Opcode op) {
    switch (op) {
        case Opcode::Mul: return "imul";
        case Opcode::SDiv: return "idiv";
        case Opcode::UDiv: return "div";
        case Opcode::SRem: return "idiv.rem";
        case Opcode::URem: return "div.rem";
        case Opcode::LShr: return "shr";
        case Opcode::AShr: return "sar";
        case Opcode::ICmpEq: return "sete";
        case Opcode::ICmpNe: return "setne";
        case Opcode::ICmpSLt: return "setl";
        case Opcode::ICmpSLe: return "setle";
        case Opcode::ICmpSGt: return "setg";
        case Opcode::ICmpSGe: return "setge";
        case Opcode::ICmpULt: return "setb";
        case Opcode::ICmpULe: return "setbe";
        case Opcode::ICmpUGt: return "seta";
        case Opcode::ICmpUGe: return "setae";
        case Opcode::Copy: return "mov";
        case Opcode::Br: return "jmp";
        case Opcode::Unreachable: return "ud2";
        default: return nullptr;
    }
}

} // namespace

MachineFunction select(ir::TACFunction const& function) {
    auto out = lower_to_machine_ir(function);
    select_instructions(out);
    return out;
}

void select_instructions(MachineFunction& function) {
    for (auto& block : function.blocks) {
        for (auto& inst : block.instructions) {
            if (inst.operation)
                if (auto mnemonic = opcode(*inst.operation)) inst.opcode = mnemonic;
        }
    }
}

} // namespace jiterati::be::amd64
