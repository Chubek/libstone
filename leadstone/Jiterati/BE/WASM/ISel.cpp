#include "ISel.hpp"

#include <stdexcept>

namespace jiterati::be::wasm {
namespace {

char const* binary_suffix(Opcode op, bool fp) {
    switch (op) {
    case Opcode::Add: return "add";
    case Opcode::Sub: return "sub";
    case Opcode::Mul: return "mul";
    case Opcode::SDiv: return fp ? "div" : "div_s";
    case Opcode::UDiv: return "div_u";
    case Opcode::SRem: return "rem_s";
    case Opcode::URem: return "rem_u";
    case Opcode::And: return "and";
    case Opcode::Or: return "or";
    case Opcode::Xor: return "xor";
    case Opcode::Shl: return "shl";
    case Opcode::LShr: return "shr_u";
    case Opcode::AShr: return "shr_s";
    case Opcode::ICmpEq: return "eq";
    case Opcode::ICmpNe: return "ne";
    case Opcode::ICmpSLt: return fp ? "lt" : "lt_s";
    case Opcode::ICmpSLe: return fp ? "le" : "le_s";
    case Opcode::ICmpSGt: return fp ? "gt" : "gt_s";
    case Opcode::ICmpSGe: return fp ? "ge" : "ge_s";
    case Opcode::ICmpULt: return "lt_u";
    case Opcode::ICmpULe: return "le_u";
    case Opcode::ICmpUGt: return "gt_u";
    case Opcode::ICmpUGe: return "ge_u";
    default: return nullptr;
    }
}

bool supported_scalar(Type type) {
    return type.prim() != PrimType::I8 && type.prim() != PrimType::I16;
}

std::string select_opcode(MachineInstruction const& inst) {
    if (!inst.operation) {
        if (inst.opcode == "nop") return inst.opcode;
        throw std::invalid_argument("WebAssembly: missing semantic opcode for " + inst.opcode);
    }
    for (auto const& op : inst.operands) {
        if (!supported_scalar(op.type)) throw std::invalid_argument("WebAssembly: narrow integer legalization required");
    }
    auto op = *inst.operation;
    switch (op) {
    case Opcode::Copy: return "local.set";
    case Opcode::Select: return "select";
    case Opcode::Phi: return "phi";
    case Opcode::Call: return "call";
    case Opcode::Br: return "br";
    case Opcode::CondBr: return "br_if";
    case Opcode::Ret: return "return";
    case Opcode::Unreachable: return "unreachable";
    case Opcode::Neg: return inst.type.is_float()
        ? std::string(value_class_name(value_class(inst.type))) + ".neg" : "integer.neg";
    case Opcode::Not: return "integer.not";
    case Opcode::Trunc: return "integer.trunc";
    case Opcode::ZExt: return "integer.zext";
    case Opcode::SExt: return "integer.sext";
    case Opcode::IntToPtr: return "integer.zext";
    case Opcode::PtrToInt: return "integer.trunc";
    default: break;
    }
    if (inst.operands.size() == 3 && inst.operands[0].is_def) {
        auto const type = inst.operands[1].type;
        if (type == Type::i1() && (op == Opcode::SDiv || op == Opcode::SRem || op == Opcode::AShr ||
            (op >= Opcode::ICmpSLt && op <= Opcode::ICmpSGe))) {
            throw std::invalid_argument("WebAssembly: signed arithmetic on i1 requires legalization");
        }
        if (auto suffix = binary_suffix(op, type.is_float())) {
            std::string_view name(suffix);
            bool fp_only = name == "lt" || name == "le" || name == "gt" || name == "ge" || name == "div";
            bool shared = name == "add" || name == "sub" || name == "mul" || name == "eq" || name == "ne";
            if (!type.is_float() || fp_only || shared) {
                return std::string(value_class_name(value_class(type))) + "." + suffix;
            }
        }
    }
    throw std::invalid_argument("WebAssembly: unsupported opcode " + inst.opcode);
}

} // namespace

WasmFunction select(ir::TACFunction const& function) {
    auto out = lower_to_machine_ir(function);
    select_instructions(out);
    return out;
}

void select_instructions(MachineFunction& function) {
    if (!supported_scalar(function.return_type)) {
        throw std::invalid_argument("WebAssembly: narrow integer return type requires legalization");
    }
    for (auto const& parameter : function.parameters) {
        if (!supported_scalar(parameter.type)) {
            throw std::invalid_argument("WebAssembly: narrow integer parameter requires legalization");
        }
    }
    for (auto& block : function.blocks) {
        for (auto& inst : block.instructions) inst.opcode = select_opcode(inst);
    }
}

} // namespace jiterati::be::wasm
