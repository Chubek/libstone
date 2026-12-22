#include "pipeline.h"

Xtl_ILOperands Xtl_ILBindOperands(Xtl_ILOp op) {
    switch (op) {
        case XTL_IL_CONST:
        case XTL_IL_LOADVAR:
        case XTL_IL_CALL:
            return (Xtl_ILOperands){ 1, 0, 0 };
        case XTL_IL_STOREVAR:
        case XTL_IL_RETURN:
        case XTL_IL_JUMP_IF_FALSE:
            return (Xtl_ILOperands){ 0, 1, 0 };
        case XTL_IL_ADD:
        case XTL_IL_SUB:
        case XTL_IL_MUL:
        case XTL_IL_DIV:
        case XTL_IL_MOD:
        case XTL_IL_AND:
        case XTL_IL_OR:
        case XTL_IL_XOR:
            return (Xtl_ILOperands){ 1, 1, 1 };
        default:
            return (Xtl_ILOperands){ 0, 0, 0 };
    }
}

int Xtl_ILIsArithmetic(Xtl_ILOp op) {
    return Xtl_ILArithmeticChar(op) != 0;
}

char Xtl_ILArithmeticChar(Xtl_ILOp op) {
    switch (op) {
    case XTL_IL_ADD: return '+';
    case XTL_IL_SUB: return '-';
    case XTL_IL_MUL: return '*';
    case XTL_IL_DIV: return '/';
    case XTL_IL_MOD: return '%';
    case XTL_IL_AND: return '&';
    case XTL_IL_OR: return '|';
    case XTL_IL_XOR: return '^';
    default: return 0;
    }
}

const char *Xtl_ILArithmeticName(Xtl_ILOp op) {
    switch (op) {
    case XTL_IL_ADD: return "add";
    case XTL_IL_SUB: return "sub";
    case XTL_IL_MUL: return "mul";
    case XTL_IL_DIV: return "div";
    case XTL_IL_MOD: return "mod";
    case XTL_IL_AND: return "and";
    case XTL_IL_OR: return "or";
    case XTL_IL_XOR: return "xor";
    default: return NULL;
    }
}

int Xtl_ILIsBranch(Xtl_ILOp op) {
    return op == XTL_IL_JUMP || op == XTL_IL_JUMP_IF_FALSE;
}

int Xtl_ILHasBranches(const Xtl_ILUnit *unit) {
    for (size_t pc = 0; pc < unit->count; pc++) {
        if (Xtl_ILIsBranch(unit->insns[pc].op)) return 1;
    }
    return 0;
}
