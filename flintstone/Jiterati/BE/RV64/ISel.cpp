#include "ISel.hpp"

namespace jiterati::be::rv64 {
namespace {

// Map a TAC opcode to an RV64 mnemonic.  Comparisons that RV64 lacks as single
// instructions (sle/sgt/sge and the unsigned variants, plus eq/ne between two
// values) are emitted as pseudo-ops here and expanded at emission.
// Neg/not/mv/li/j/bnez/ret are standard assembler
// pseudos.
char const* opcode(Opcode op) {
    switch (op) {
        // Integer arithmetic.
        case Opcode::Add:  return "add";
        case Opcode::Sub:  return "sub";
        case Opcode::Mul:  return "mul";
        case Opcode::SDiv: return "div";
        case Opcode::UDiv: return "divu";
        case Opcode::SRem: return "rem";
        case Opcode::URem: return "remu";
        // Bitwise / shifts.
        case Opcode::And:  return "and";
        case Opcode::Or:   return "or";
        case Opcode::Xor:  return "xor";
        case Opcode::Shl:  return "sll";
        case Opcode::LShr: return "srl";
        case Opcode::AShr: return "sra";
        // Unary (assembler pseudos: neg = sub x0; not = xori -1).
        case Opcode::Neg:  return "neg";
        case Opcode::Not:  return "not";
        // Comparisons.  slt/sltu are native; the rest are pseudos for rewrite().
        case Opcode::ICmpEq:   return "seq";
        case Opcode::ICmpNe:   return "sne";
        case Opcode::ICmpSLt:  return "slt";
        case Opcode::ICmpSLe:  return "sle";
        case Opcode::ICmpSGt:  return "sgt";
        case Opcode::ICmpSGe:  return "sge";
        case Opcode::ICmpULt:  return "sltu";
        case Opcode::ICmpULe:  return "ule";
        case Opcode::ICmpUGt:  return "ugt";
        case Opcode::ICmpUGe:  return "uge";
        // Data movement / control flow.
        case Opcode::Copy:   return "mv";
        case Opcode::Call:   return "call";
        case Opcode::Select: return "select";
        case Opcode::Br:     return "j";
        case Opcode::CondBr: return "bnez";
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
            if (!mnemonic) throw std::invalid_argument("RV64: unsupported opcode " + inst.opcode);
            inst.opcode = mnemonic;
        }
    }
}

} // namespace jiterati::be::rv64
