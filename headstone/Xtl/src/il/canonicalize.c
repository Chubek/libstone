#include "pipeline.h"

#include <stdint.h>

#include "../runtime/xtlmt_heap.h"

/* Give surviving definitions dense, order-stable temp numbers. Input uses
 * verified SSA, so every source already has a mapping at its first use. */
void Xtl_ILCanonicalize(Xtl_ILUnit *unit) {
    int *mapping;
    int next = 0;
    size_t i;
    if (!unit->numTmps || (size_t)unit->numTmps > SIZE_MAX / sizeof(*mapping)) {
        return;
    }
    mapping = dt_malloc((size_t)unit->numTmps * sizeof(*mapping));
    if (!mapping) return;
    for (i = 0; i < unit->count; i++) {
        Xtl_ILInsn *insn = &unit->insns[i];
        Xtl_ILOperands operands = Xtl_ILBindOperands(insn->op);
        if (operands.hasSrc1) insn->src1 = mapping[insn->src1];
        if (operands.hasSrc2) insn->src2 = mapping[insn->src2];
        if (operands.hasDst) {
            mapping[insn->dst] = next;
            insn->dst = next++;
        }
    }
    if (unit->resultTemp >= 0) unit->resultTemp = mapping[unit->resultTemp];
    unit->numTmps = next;
    dt_free(mapping);
}
