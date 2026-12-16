#include "internal.h"
#include <string.h>

/* jit_support.c - profiling, guard epochs, and C variable traces.
 *
 * This is the Xtl side of the XtlIL JIT substrate contract (docs/il.md):
 * per-command execution counts with a hot threshold callback, monotonic
 * guard epochs for commands and globals, and variable write/unset traces
 * with C callbacks. Enabling profiling never changes semantics; epochs only
 * move forward, so stale compiled traces fail closed (recompile), never
 * silently wrong.
 */

void Xtl_ProfileEnable(Xtl_Interp *ip, int on) {
    if (!ip) return;
    ip->profileOn = on ? 1 : 0;
}

void Xtl_ProfileReset(Xtl_Interp *ip) {
    if (!ip) return;
    while (ip->profile) {
        ProfileEntry *next = ip->profile->next;
        dt_free(ip->profile->name);
        dt_free(ip->profile);
        ip->profile = next;
    }
}

unsigned long Xtl_ProfileCount(Xtl_Interp *ip, const char *command) {
    ProfileEntry *e;
    if (!ip || !command) return 0;
    for (e = ip->profile; e; e = e->next) {
        if (strcmp(e->name, command) == 0) return e->count;
    }
    return 0;
}

void Xtl_ProfileHotCallback(Xtl_Interp *ip, Xtl_HotProc proc,
                               unsigned long threshold, void *clientData) {
    if (!ip) return;
    ip->hotProc = proc;
    ip->hotThreshold = threshold;
    ip->hotData = clientData;
}

void Xtl_ProfileRecord(Xtl_Interp *ip, const char *name) {
    ProfileEntry *e;
    if (!ip || !ip->profileOn || !name) return;
    for (e = ip->profile; e; e = e->next) {
        if (strcmp(e->name, name) == 0) break;
    }
    if (!e) {
        e = (ProfileEntry *)dt_calloc(1, sizeof(*e));
        if (!e) return;
        e->name = dt_strdup(name);
        if (!e->name) {
            dt_free(e);
            return;
        }
        e->next = ip->profile;
        ip->profile = e;
    }
    e->count++;
    if (ip->hotProc && ip->hotThreshold > 0 && e->count == ip->hotThreshold) {
        /* A callback may reset profiling before it finishes using name. */
        char *name = dt_strdup(e->name);
        if (name) {
            ip->hotProc(ip, name, e->count, ip->hotData);
            dt_free(name);
        }
    }
}

unsigned long Xtl_GuardEpoch(Xtl_Interp *ip) {
    return ip ? ip->guardEpoch : 0;
}

unsigned long Xtl_CommandVersion(Xtl_Interp *ip, const char *name) {
    CommandEntry *ce = NULL;
    if (!ip || !name) return 0;
    if (Xtl_CommandLookup(ip, name, &ce) != XTL_OK || !ce) return 0;
    return ce->version;
}

unsigned long Xtl_VarEpoch(Xtl_Interp *ip) {
    return ip ? ip->varEpoch : 0;
}

void Xtl_BumpVarEpoch(Xtl_Interp *ip) {
    if (ip) ip->varEpoch++;
}

static int trace_ops_valid(const char *ops) {
    size_t i;
    if (!ops || !*ops) return 0;
    for (i = 0; ops[i]; i++) {
        if (ops[i] != 'w' && ops[i] != 'u') return 0;
    }
    return 1;
}

int Xtl_TraceVarC(Xtl_Interp *ip, const char *varName, const char *ops,
                     Xtl_VarTraceProc proc, void *clientData) {
    VarEntry *ve;
    const char *op;
    if (!ip || !varName || !proc || !trace_ops_valid(ops)) {
        if (ip) {
            snprintf(ip->errorMsg, sizeof(ip->errorMsg),
                     "bad trace ops (want a combination of \"wu\")");
        }
        return XTL_ERROR;
    }
    ve = Xtl_EnsureBaseEntry(ip, varName);
    if (!ve) return XTL_ERROR;
    for (op = ops; *op; op++) {
        const char *full = *op == 'w' ? "write" : "unset";
        VarTrace *t;
        for (t = ve->traces; t; t = t->next) {
            if (t->cproc == proc && t->clientData == clientData &&
                strcmp(t->op, full) == 0) {
                break;
            }
        }
        if (t) continue;
        t = (VarTrace *)dt_calloc(1, sizeof(*t));
        if (!t) return XTL_ERROR;
        t->op = dt_strdup(full);
        t->procName = NULL;
        t->cproc = proc;
        t->clientData = clientData;
        if (!t->op) {
            dt_free(t);
            return XTL_ERROR;
        }
        t->next = ve->traces;
        ve->traces = t;
    }
    return XTL_OK;
}

int Xtl_UntraceVarC(Xtl_Interp *ip, const char *varName, const char *ops,
                       Xtl_VarTraceProc proc, void *clientData) {
    VarEntry *ve;
    const char *op;
    if (!ip || !varName || !proc || !trace_ops_valid(ops)) return XTL_ERROR;
    ve = Xtl_FindVarEntry(ip, varName, 0, NULL);
    if (!ve) return XTL_OK;
    for (op = ops; *op; op++) {
        const char *full = *op == 'w' ? "write" : "unset";
        VarTrace **pp = &ve->traces;
        while (*pp) {
            VarTrace *t = *pp;
            if (t->cproc == proc && t->clientData == clientData &&
                strcmp(t->op, full) == 0) {
                *pp = t->next;
                dt_free(t->op);
                dt_free(t->procName);
                dt_free(t);
            } else {
                pp = &t->next;
            }
        }
    }
    return XTL_OK;
}

void Xtl_FreeParseError(char *errMsg) {
    dt_free(errMsg);
}

const char *Xtl_CommandHead(const Xtl_Command *cmd) {
    if (!cmd || cmd->nwords == 0) return NULL;
    const Xtl_Word *word = &cmd->words[0];
    if (word->isExpand || word->nsegs != 1) return NULL;
    const Xtl_WordSeg *seg = &word->segs[0];
    if (memchr(seg->text, '\0', seg->len) || memchr(seg->text, '\\', seg->len))
        return NULL;
    if (seg->kind == WORD_BRACED ||
        (!memchr(seg->text, '$', seg->len) && !memchr(seg->text, '[', seg->len))) {
        return seg->text;
    }
    return NULL;
}
