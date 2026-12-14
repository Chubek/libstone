#include "pipeline.h"

#include <string.h>

#include "../runtime/xtlmt_heap.h"

/* Remove dead constants only. Other definitions can fail or execute Tcl
 * side effects even when their value is unused. Input is verified SSA. */
void Xtl_ILMinimize(Xtl_ILUnit *unit) {
    unsigned char *live;
    size_t i, first;
    int result;
    if (!unit->numTmps) return;
    live = dt_calloc((size_t)unit->numTmps, sizeof(*live));
    if (!live) return;
    result = Xtl_ILResultEscapes(unit);
    if (result >= 0) live[result] = 1;
    if (unit->resultTemp >= 0) live[unit->resultTemp] = 1;
    first = unit->count;
    for (i = unit->count; i > 0;) {
        Xtl_ILInsn *insn = &unit->insns[--i];
        Xtl_ILOperands operands = Xtl_ILBindOperands(insn->op);
        if (insn->op == XTL_IL_CONST && !live[insn->dst]) {
            Xtl_ILFreeInsn(insn);
            continue;
        }
        if (operands.hasSrc1) live[insn->src1] = 1;
        if (operands.hasSrc2) live[insn->src2] = 1;
        unit->insns[--first] = *insn;
    }
    unit->count -= first;
    memmove(unit->insns, unit->insns + first, unit->count * sizeof(*unit->insns));
    dt_free(live);
}
