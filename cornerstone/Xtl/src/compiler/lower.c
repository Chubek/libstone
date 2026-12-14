#include "expr.h"
#include "../il/il.h"
#include "../runtime/internal.h"

/* Preserve Tcl's dynamic lookup and two rounds of substitution by default.
 * The traceable subset is a single, static expression: an earlier command
 * in a script can redefine expr, and lowering return as arithmetic changes
 * both its literal result and its completion options. */
static int lower_arithmetic(Xtl_Interp *ip, Xtl_ILUnit *unit, const Xtl_Command *cmd) {
    const char *head = Xtl_CommandHead(cmd);
    if (!head || strcmp(head, "expr") || cmd->nwords != 2 || !Xtl_IsBuiltinExpr(ip))
        return -1;
    const Xtl_Word *word = &cmd->words[1];
    if (!word->allBraced || word->isExpand || word->nsegs != 1) return -1;
    const Xtl_WordSeg *seg = &word->segs[0];
    /* Tcl replaces braced backslash-newline before expr sees it. */
    if (memchr(seg->text, '\\', seg->len)) return -1;
    return Xtl_LowerArithmetic(unit, seg->text, seg->len, cmd->loc.line);
}

static int lower_call(Xtl_Interp *ip, Xtl_ILUnit *unit, const Xtl_Command *cmd) {
    const char *head = Xtl_CommandHead(cmd);
    unsigned long version = head ? Xtl_CommandVersion(ip, head) : 0;
    int temp = Xtl_ILAllocTemp(unit);
    if (temp < 0 || !Xtl_ILEmitCall(unit, temp, head ? head : "", cmd, version,
                                    cmd->loc.line)) return -1;
    return temp;
}

Xtl_ILUnit *Xtl_LowerScript(Xtl_Interp *ip, const Xtl_Script *script,
                            const char *source, char *error, size_t errorSize) {
    if (!ip || !script) {
        if (error && errorSize) snprintf(error, errorSize, "NULL script");
        return NULL;
    }

    Xtl_ILUnit *unit = dt_calloc(1, sizeof(*unit));
    if (!unit) goto failed;
    Xtl_ILUnitInit(unit);
    unit->guardEpoch = ip->guardEpoch;
    unit->varEpoch = ip->varEpoch;
    if (source) {
        unit->source = dt_strdup(source);
        if (!unit->source) goto failed;
    }

    if (source && script->ncmds == 1) {
        int result = lower_arithmetic(ip, unit, &script->cmds[0]);
        if (result >= 0) {
            unit->resultTemp = result;
        } else {
            Xtl_ILRewind(unit, 0, 0);
        }
    }
    if (unit->resultTemp < 0) {
        for (size_t i = 0; i < script->ncmds; ++i) {
            const Xtl_Command *cmd = &script->cmds[i];
            if (!cmd->nwords) continue;
            unit->resultTemp = lower_call(ip, unit, cmd);
            if (unit->resultTemp < 0) goto failed;
        }
    }
    if (!Xtl_ILEmitDone(unit)) goto failed;
    return unit;

failed:
    if (error && errorSize) snprintf(error, errorSize, "lower: out of memory");
    if (unit) {
        Xtl_ILUnitFree(unit);
        dt_free(unit);
    }
    return NULL;
}
