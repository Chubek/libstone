#include "pipeline.h"

#include <limits.h>
#include <stdio.h>

#include "../runtime/xtlmt_heap.h"
#include "../vm/trace_jit.h"

typedef struct {
    long value;
    int known;
} IntegerFact;

int Xtl_ILFoldConsts(Xtl_ILUnit *unit) {
    IntegerFact *facts;
    int rewrites = 0;
    size_t i;
    if (!unit || unit->numTmps <= 0 || Xtl_ILHasBranches(unit)) return 0;
    facts = dt_calloc((size_t)unit->numTmps, sizeof(*facts));
    if (!facts) return 0;
    for (i = 0; i < unit->count; i++) {
        Xtl_ILInsn *insn = &unit->insns[i];
        long value;
        if (!Xtl_ILBindOperands(insn->op).hasDst ||
            insn->dst < 0 || insn->dst >= unit->numTmps) continue;
        if (Xtl_ILIsArithmetic(insn->op) &&
            insn->src1 >= 0 && insn->src1 < unit->numTmps &&
            insn->src2 >= 0 && insn->src2 < unit->numTmps &&
            facts[insn->src1].known && facts[insn->src2].known &&
            Xtl_ILCheckedArith(insn->op, facts[insn->src1].value,
                               facts[insn->src2].value, &value)) {
            char text[sizeof(long) * CHAR_BIT + 2];
            char *copy;
            snprintf(text, sizeof(text), "%ld", value);
            copy = dt_strdup(text);
            if (copy) {
                if (!rewrites) Xtl_TraceCacheClear(unit->traceCache);
                Xtl_ILFreeInsn(insn);
                *insn = (Xtl_ILInsn){ .op = XTL_IL_CONST, .dst = insn->dst,
                                     .src1 = -1, .src2 = -1,
                                     .line = insn->line, .text = copy };
                if (rewrites < INT_MAX) rewrites++;
            }
        }
        facts[insn->dst].known = Xtl_ILInferInteger(insn, &facts[insn->dst].value);
    }
    dt_free(facts);
    return rewrites;
}
