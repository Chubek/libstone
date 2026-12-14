#include "scope.h"

static const char *const operations[] = { "array", "read", "write", "unset" };

static int TraceOps(Xtl_Interp *ip, Xtl_Obj *value, char *canonical) {
    Xtl_Obj **items = NULL;
    int count = 0;
    unsigned mask = 0;
    int rc = Xtl_SplitList(ip, value->bytes, value->length, &items, &count);
    if (rc != XTL_OK) return rc;
    for (int i = 0; i < count; ++i) {
        size_t op = 0;
        while (op < sizeof(operations) / sizeof(*operations) &&
               strcmp(items[i]->bytes, operations[op]) != 0) ++op;
        if (op == sizeof(operations) / sizeof(*operations)) {
            rc = Xtl_SetError(ip, "bad operation \"%s\": must be array, read, unset, or write",
                              items[i]->bytes);
            break;
        }
        mask |= 1U << op;
    }
    Xtl_ReleaseWords(items, count);
    if (rc != XTL_OK) return rc;
    if (!mask) return Xtl_SetError(ip, "bad operation list \"\": must be one or more of array, read, unset, or write");
    canonical[0] = '\0';
    for (size_t op = 0; op < sizeof(operations) / sizeof(*operations); ++op) {
        if (!(mask & (1U << op))) continue;
        if (*canonical) strcat(canonical, " ");
        strcat(canonical, operations[op]);
    }
    return XTL_OK;
}

static int TraceInfo(Xtl_Interp *ip, VarEntry *entry) {
    Xtl_Obj *list = Xtl_NewListObj();
    if (!list) return XTL_ERROR;
    int rc = XTL_OK;
    for (VarTrace *trace = entry ? entry->traces : NULL; trace && rc == XTL_OK; trace = trace->next) {
        if (!trace->procName) continue;
        Xtl_Obj *item = Xtl_NewListObj();
        rc = Xtl_ListAppendString(item, trace->op);
        if (rc == XTL_OK) rc = Xtl_ListAppendString(item, trace->procName);
        if (rc == XTL_OK) rc = Xtl_ListAppendObj(list, item);
        Xtl_DecrRefCount(item);
    }
    if (rc == XTL_OK) Xtl_SetObjResult(ip, list);
    Xtl_DecrRefCount(list);
    return rc;
}

static int CmdTrace(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "trace option ?arg ...?");
    const char *sub = objv[1]->bytes;
    int add = strcmp(sub, "add") == 0;
    int info = strcmp(sub, "info") == 0;
    if (!add && !info && strcmp(sub, "remove") != 0)
        return Xtl_SetError(ip, "bad option \"%s\": must be add, info, or remove", sub);
    if (objc != (info ? 4 : 6))
        return Xtl_WrongArgs(ip, info ? "trace info variable name" :
                             add ? "trace add variable name ops command" :
                                   "trace remove variable name ops command");
    if (strcmp(objv[2]->bytes, "variable") != 0)
        return Xtl_SetError(ip, "unsupported trace type \"%s\"", objv[2]->bytes);
    const char *name = objv[3]->bytes;
    if (info) return TraceInfo(ip, Xtl_FindVarEntry(ip, name, 0, NULL));

    char ops[24];
    if (TraceOps(ip, objv[4], ops) != XTL_OK) return XTL_ERROR;
    const char *prefix = objv[5]->bytes;
    VarEntry *entry = Xtl_FindVarEntry(ip, name, add, NULL);
    if (add) {
        if (!entry) return Xtl_SetError(ip, "can't trace \"%s\": no such variable", name);
        VarTrace *trace = dt_calloc(1, sizeof(*trace));
        if (!trace) return XTL_ERROR;
        trace->op = dt_strdup(ops);
        trace->procName = dt_strdup(prefix);
        if (!trace->op || !trace->procName) {
            dt_free(trace->op);
            dt_free(trace->procName);
            dt_free(trace);
            return XTL_ERROR;
        }
        trace->next = entry->traces;
        entry->traces = trace;
    } else if (entry) {
        for (VarTrace **link = &entry->traces; *link; link = &(*link)->next) {
            VarTrace *trace = *link;
            if (!trace->procName || strcmp(trace->op, ops) != 0 ||
                strcmp(trace->procName, prefix) != 0) continue;
            *link = trace->next;
            dt_free(trace->op);
            dt_free(trace->procName);
            dt_free(trace);
            break;
        }
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int EvalTrace(Xtl_Interp *ip, const char *prefix, const char *name,
                     const char *element, const char *op) {
    Xtl_Obj **words = NULL;
    int count = 0;
    if (Xtl_SplitList(ip, prefix, -1, &words, &count) != XTL_OK) return XTL_ERROR;
    if (!count) {
        Xtl_ReleaseWords(words, count);
        return Xtl_SetError(ip, "empty trace command prefix");
    }
    Xtl_Obj **args = dt_realloc(words, (size_t)(count + 3) * sizeof(*words));
    if (!args) {
        Xtl_ReleaseWords(words, count);
        return XTL_ERROR;
    }
    words = args;
    words[count] = Xtl_NewStringObj(name, -1);
    words[count + 1] = Xtl_NewStringObj(element ? element : "", -1);
    words[count + 2] = Xtl_NewStringObj(op, -1);
    count += 3;
    int rc = Xtl_InvokeObjv(ip, count, words);
    Xtl_ReleaseWords(words, count);
    return rc;
}

static int DispatchEntry(Xtl_Interp *ip, VarEntry *entry, const char *op,
                         const char *name, const char *element) {
    if (!entry || !entry->traces || entry->traceDepth) return XTL_OK;
    /* A callback may modify the trace list. Snapshot the initial order,
     * then look up each pending trace again before calling it. */
    size_t count = 0;
    for (VarTrace *trace = entry->traces; trace; trace = trace->next) ++count;
    VarTrace **pending = dt_malloc(count * sizeof(*pending));
    if (!pending) return XTL_ERROR;
    size_t i = 0;
    for (VarTrace *trace = entry->traces; trace; trace = trace->next)
        pending[i++] = trace;
    ++entry->traceDepth;
    int rc = XTL_OK;
    for (i = 0; i < count; ++i) {
        VarTrace *trace = entry->traces;
        while (trace && trace != pending[i]) trace = trace->next;
        if (!trace || !strstr(trace->op, op)) continue;
        Tcl_InterpState state = Tcl_SaveInterpState(ip, XTL_OK);
        if (!state) {
            rc = XTL_ERROR;
            break;
        }
        Tcl_ResetResult(ip);
        if (trace->cproc) trace->cproc(trace->clientData, ip, name, element ? element : "", op);
        else if (trace->procName) rc = EvalTrace(ip, trace->procName, name, element, op);
        if (rc != XTL_OK && strcmp(op, "unset") != 0) {
            Tcl_DiscardInterpState(state);
            const char *verb = strcmp(op, "write") == 0 ? "set" : op;
            Xtl_Obj *reason = Xtl_GetObjResult(ip);
            Xtl_IncrRefCount(reason);
            if (element)
                rc = Xtl_SetError(ip, "can't %s \"%s(%s)\": %s", verb, name, element, Xtl_GetString(reason));
            else
                rc = Xtl_SetError(ip, "can't %s \"%s\": %s", verb, name, Xtl_GetString(reason));
            Xtl_DecrRefCount(reason);
            break;
        }
        rc = Tcl_RestoreInterpState(ip, state);
    }
    --entry->traceDepth;
    dt_free(pending);
    return rc;
}

int Xtl_VarTraceDispatch(Xtl_Interp *ip, VarEntry *entry, VarEntry *base,
                        const char *op, const char *name, const char *element) {
    if (base) ++base->holds;
    if (entry) ++entry->holds;
    int rc = DispatchEntry(ip, base, op, name, element);
    if (rc == XTL_OK) rc = DispatchEntry(ip, entry, op, name, element);
    if (entry) Xtl_FreeVarEntry(entry);
    if (base) Xtl_FreeVarEntry(base);
    return rc;
}

int Xtl_TraceInit(Xtl_Interp *ip) {
    return Xtl_CreateObjCommand(ip, "trace", CmdTrace, NULL, NULL);
}
