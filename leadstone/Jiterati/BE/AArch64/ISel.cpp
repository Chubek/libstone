#include "ISel.hpp"

namespace jiterati::be::aarch64 {
namespace {

// Select instruction families; emission materializes flags, frame operands,
// branch edges and whole-instruction sequences where the target requires them.
char const* opcode(Opcode op) {
    switch (op) {
        // Integer arithmetic.
        case Opcode::Add:  return "add";
        case Opcode::Sub:  return "sub";
        case Opcode::Mul:  return "mul";
        case Opcode::SDiv: return "sdiv";
        case Opcode::UDiv: return "udiv";
        case Opcode::SRem: return "srem";
        case Opcode::URem: return "urem";
        // Bitwise / shifts.
        case Opcode::And:  return "and";
        case Opcode::Or:   return "orr";
        case Opcode::Xor:  return "eor";
        case Opcode::Shl:  return "lsl";
        case Opcode::LShr: return "lsr";
        case Opcode::AShr: return "asr";
        // Unary.
        case Opcode::Neg:  return "neg";
        case Opcode::Not:  return "mvn";
        // Comparisons (condition appended after the dot).
        case Opcode::ICmpEq:   return "cset.eq";
        case Opcode::ICmpNe:   return "cset.ne";
        case Opcode::ICmpSLt:  return "cset.lt";
        case Opcode::ICmpSLe:  return "cset.le";
        case Opcode::ICmpSGt:  return "cset.gt";
        case Opcode::ICmpSGe:  return "cset.ge";
        case Opcode::ICmpULt:  return "cset.lo";
        case Opcode::ICmpULe:  return "cset.ls";
        case Opcode::ICmpUGt:  return "cset.hi";
        case Opcode::ICmpUGe:  return "cset.hs";
        // Data movement / control flow.
        case Opcode::Copy:   return "mov";
        case Opcode::Select: return "csel";
        case Opcode::Call:   return "call";
        case Opcode::Br:     return "b";
        case Opcode::CondBr: return "cbnz";
        case Opcode::Phi:    return "phi";
        case Opcode::Ret:    return "ret";
        case Opcode::Unreachable: return "unreachable";
        case Opcode::Load:  return "load";
        case Opcode::Store: return "store";
        case Opcode::ZExt: case Opcode::IntToPtr: return "zext";
        case Opcode::SExt:  return "sext";
        case Opcode::Trunc: case Opcode::PtrToInt: return "trunc";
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
            if (!inst.operation && inst.opcode == "nop") continue;
            auto mnemonic = inst.operation ? opcode(*inst.operation) : nullptr;
            if (!mnemonic) throw std::invalid_argument("AArch64: unsupported opcode " + inst.opcode);
            inst.opcode = mnemonic;
        }
    }
}

} // namespace jiterati::be::aarch64
