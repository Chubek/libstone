#include "pipeline.h"

#include <string.h>

/* Validate the statically named edge against the captured command. An
 * unresolved edge is valid as long as it carries no version assumption. */
int Xtl_ILCheckCall(const Xtl_ILInsn *insn) {
    const char *head;
    if (!insn->callHead || !Xtl_ILCheckCapture(insn->callCmd)) return 0;
    if (!*insn->callHead) return insn->callVersion == 0;
    head = Xtl_ILResolveHead(insn->callCmd);
    return head && strcmp(head, insn->callHead) == 0;
}

int Xtl_ILCallGuardsMatch(Xtl_Interp *ip, const Xtl_ILUnit *unit) {
    size_t i;
    if (!unit->insns || unit->count > unit->cap) return 0;
    for (i = 0; i < unit->count; i++) {
        const Xtl_ILInsn *insn = &unit->insns[i];
        if (insn->op == XTL_IL_CALL && insn->callVersion &&
            (!insn->callHead ||
             Xtl_CommandVersion(ip, insn->callHead) != insn->callVersion)) {
            return 0;
        }
    }
    return 1;
}
