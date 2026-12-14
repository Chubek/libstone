#include "pipeline.h"

/* The VM currently exposes its last producing operation at DONE, including
 * hand-built units that do not supply explicit resultTemp metadata. */
int Xtl_ILResultEscapes(const Xtl_ILUnit *unit) {
    size_t i = unit->count;
    while (i > 0) {
        const Xtl_ILInsn *insn = &unit->insns[--i];
        if (insn->op == XTL_IL_RETURN) return insn->src1;
        if (insn->op == XTL_IL_STOREVAR) return insn->src1;
        if (Xtl_ILBindOperands(insn->op).hasDst) return insn->dst;
    }
    return -1;
}
