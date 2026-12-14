#include "pipeline.h"

#include <stdio.h>

#include "../runtime/xtlmt_heap.h"
#include "cfg_verify.h"

static int fail(char *error, size_t size, size_t index, const char *message) {
    if (error && size) snprintf(error, size, "IL instruction %zu: %s", index,
                                message);
    return -1;
}

static int is_defined(int temp, int count, const unsigned char *defined) {
    return temp >= 0 && temp < count && defined[temp];
}

int Xtl_ILVerify(const Xtl_ILUnit *unit, char *error, size_t errorSize) {
    unsigned char *defined = NULL;
    const char *message = NULL;
    size_t i;
    if (error && errorSize) error[0] = '\0';
    if (!unit || !unit->insns || !unit->count || unit->count > unit->cap ||
        unit->numTmps < 0 || unit->resultTemp < -1) {
        return fail(error, errorSize, 0, "invalid unit storage");
    }
    if (unit->insns[unit->count - 1].op != XTL_IL_DONE) {
        return fail(error, errorSize, unit->count, "missing done terminator");
    }
    if (unit->numTmps) {
        defined = dt_calloc((size_t)unit->numTmps, sizeof(*defined));
        if (!defined) return fail(error, errorSize, 0, "out of memory");
    }
    for (i = 0; i < unit->count; i++) {
        const Xtl_ILInsn *insn = &unit->insns[i];
        Xtl_ILOperands operands = Xtl_ILBindOperands(insn->op);
        if (insn->op < XTL_IL_CONST || insn->op > XTL_IL_DONE) {
            message = "invalid opcode";
        } else if (insn->op == XTL_IL_DONE && i != unit->count - 1) {
            message = "early done terminator";
        } else if (insn->op == XTL_IL_RETURN && i != unit->count - 2) {
            message = "instructions after return";
        } else if ((insn->op == XTL_IL_CONST || insn->op == XTL_IL_LOADVAR ||
                    insn->op == XTL_IL_STOREVAR) && !insn->text) {
            message = "missing text operand";
        } else if (insn->op == XTL_IL_CALL && !Xtl_ILCheckCall(insn)) {
            message = "invalid captured call";
        } else if (Xtl_ILIsBranch(insn->op) && insn->target >= unit->count) {
            message = "branch target out of range";
        } else if ((operands.hasSrc1 &&
                    !is_defined(insn->src1, unit->numTmps, defined)) ||
                   (operands.hasSrc2 &&
                    !is_defined(insn->src2, unit->numTmps, defined))) {
            message = "use of undefined temp";
        } else if (operands.hasDst) {
            if (insn->dst < 0 || insn->dst >= unit->numTmps) {
                message = "destination temp out of range";
            } else if (defined[insn->dst]) {
                message = "temp redefined";
            } else {
                defined[insn->dst] = 1;
            }
        }
        if (message) break;
    }
    if (!message && unit->resultTemp != -1 &&
        !is_defined(unit->resultTemp, unit->numTmps, defined)) {
        message = "undefined result temp";
    }
    dt_free(defined);
    if (message) return fail(error, errorSize, i, message);
    if (Xtl_ILHasBranches(unit)) {
        size_t bad = 0;
        int status = cfg_verify_uses(unit, &bad);
        if (status != 1) return fail(error, errorSize, bad,
            status == 0 ? "temporary definition does not dominate use" : "CFG verification allocation failure");
    }
    return 0;
}
