#include "scope.h"
#include <ctype.h>
#include <errno.h>

void Xtl_PushFrame(Xtl_Interp *ip) {
    CallFrame *frame = dt_calloc(1, sizeof(*frame));
    if (!frame) return;
    frame->prev = ip->frame;
    frame->level = frame->prev ? frame->prev->level + 1 : 1;
    frame->procNs = ip->curNs;
    ip->frame = frame;
}

void Xtl_PopFrame(Xtl_Interp *ip) {
    CallFrame *frame = ip->frame;
    if (!frame) return;
    VarEntry *locals = frame->vars;
    frame->vars = NULL;
    while (locals) {
        VarEntry *next = locals->next;
        if (!locals->linkName) {
            Xtl_VarTraceDispatch(ip, locals, NULL, "unset", locals->name, NULL);
            for (VarEntry *item = locals->elements; item; item = item->next)
                Xtl_VarTraceDispatch(ip, item, NULL, "unset", locals->name, item->name);
        }
        Xtl_FreeVarEntry(locals);
        locals = next;
    }
    ip->frame = frame->prev;
    while (frame->vars) {
        VarEntry *next = frame->vars->next;
        Xtl_FreeVarEntry(frame->vars);
        frame->vars = next;
    }
    dt_free(frame->invocation);
    dt_free(frame);
}

int Xtl_FindLevel(Xtl_Interp *ip, const char *spec, CallFrame **frame) {
    int current = ip->frame ? ip->frame->level : 0;
    int absolute = *spec == '#';
    const char *number = spec + absolute;
    char *end = NULL;
    errno = 0;
    long value = strtol(number, &end, 10);
    if (errno || end == number || *end || value < 0 || value > current)
        return Xtl_SetError(ip, "bad level \"%s\"", spec);
    int target = absolute ? (int)value : current - (int)value;
    *frame = ip->frame;
    while (*frame && (*frame)->level > target) *frame = (*frame)->prev;
    return XTL_OK;
}

CallFrame *Xtl_ResolveLevel(Xtl_Interp *ip, const char *spec) {
    CallFrame *frame = NULL;
    if (!spec) return ip->frame;
    return Xtl_FindLevel(ip, spec, &frame) == XTL_OK ? frame : NULL;
}

Xtl_Obj *Xtl_ConcatScript(int count, Xtl_Obj *const *items) {
    if (count == 1) return Xtl_DuplicateObj(items[0]);
    size_t capacity = 1;
    for (int i = 0; i < count; ++i) capacity += (size_t)items[i]->length + 1;
    char *text = dt_malloc(capacity);
    if (!text) return NULL;
    size_t used = 0;
    for (int i = 0; i < count; ++i) {
        const char *begin = items[i]->bytes;
        const char *end = begin + items[i]->length;
        while (begin < end && isspace((unsigned char)*begin)) ++begin;
        while (begin < end && isspace((unsigned char)end[-1]) &&
               (end - begin < 2 || end[-2] != '\\')) --end;
        if (begin == end) continue;
        if (used) text[used++] = ' ';
        memcpy(text + used, begin, (size_t)(end - begin));
        used += (size_t)(end - begin);
    }
    Xtl_Obj *script = Xtl_NewStringObj(text, (int)used);
    dt_free(text);
    return script;
}

static int ExplicitLevel(const char *text) {
    return *text == '#' || isdigit((unsigned char)*text);
}

static int CmdUpvar(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    int first = objc > 1 && ExplicitLevel(objv[1]->bytes) ? 2 : 1;
    if (objc <= first || ((objc - first) % 2))
        return Xtl_WrongArgs(ip, "upvar ?level? otherVar localVar ?otherVar localVar ...?");
    CallFrame *target;
    if (Xtl_FindLevel(ip, first == 2 ? objv[1]->bytes : "1", &target) != XTL_OK)
        return XTL_ERROR;
    Namespace *ns = target ? target->procNs : ip->globalNs;
    for (int i = first; i < objc; i += 2)
        if (Xtl_LinkVar(ip, target && target->proc ? target : NULL, ns,
                        objv[i]->bytes, objv[i + 1]->bytes) != XTL_OK) return XTL_ERROR;
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int CmdUplevel(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    int first = objc > 1 && ExplicitLevel(objv[1]->bytes) ? 2 : 1;
    if (objc <= first) return Xtl_WrongArgs(ip, "uplevel ?level? command ?arg ...?");
    CallFrame *target;
    if (Xtl_FindLevel(ip, first == 2 ? objv[1]->bytes : "1", &target) != XTL_OK)
        return XTL_ERROR;
    Xtl_Obj *script = Xtl_ConcatScript(objc - first, objv + first);
    if (!script) return XTL_ERROR;
    CallFrame *savedFrame = ip->frame;
    Namespace *savedNs = ip->curNs;
    ip->frame = target;
    ip->curNs = target ? target->procNs : ip->globalNs;
    int rc = Xtl_EvalObjEx(ip, script, 0);
    ip->frame = savedFrame;
    ip->curNs = savedNs;
    Xtl_DecrRefCount(script);
    return rc;
}

typedef struct {
    Xtl_Obj **items;
    int count;
} Formal;

static void FreeFormals(Formal *formals, int count) {
    for (int i = 0; i < count; ++i)
        Xtl_ReleaseWords(formals[i].items, formals[i].count);
    dt_free(formals);
}

static int ParseFormals(Xtl_Interp *ip, const char *text, Formal **out, int *count) {
    Xtl_Obj **words = NULL;
    if (Xtl_SplitList(ip, text, -1, &words, count) != XTL_OK) return XTL_ERROR;
    Formal *formals = dt_calloc((size_t)*count + 1, sizeof(*formals));
    if (!formals) {
        Xtl_ReleaseWords(words, *count);
        return XTL_ERROR;
    }
    int rc = XTL_OK;
    for (int i = 0; i < *count; ++i) {
        Formal *arg = formals + i;
        rc = Xtl_SplitList(ip, words[i]->bytes, words[i]->length, &arg->items, &arg->count);
        if (rc != XTL_OK) break;
        if (arg->count > 2) {
            rc = Xtl_SetError(ip, "too many fields in argument specifier \"%s\"", words[i]->bytes);
            break;
        }
        if (!arg->count || !arg->items[0]->length) {
            rc = Xtl_SetError(ip, "argument with no name");
            break;
        }
        const char *name = arg->items[0]->bytes;
        if (strstr(name, "::") || (strchr(name, '(') && name[strlen(name) - 1] == ')')) {
            rc = Xtl_SetError(ip, "bad argument name \"%s\"", name);
            break;
        }
    }
    Xtl_ReleaseWords(words, *count);
    if (rc == XTL_OK) *out = formals;
    else FreeFormals(formals, *count);
    return rc;
}

static int ProcUsage(Xtl_Interp *ip, const char *name, Formal *formals,
                     int count, int variadic) {
    Xtl_Obj *usage = Xtl_NewListObj();
    if (!usage) return XTL_ERROR;
    Xtl_ListAppendString(usage, name);
    for (int i = 0; i < count - variadic; ++i) {
        Formal *formal = formals + i;
        if (formal->count == 2) {
            Xtl_Obj *word = Xtl_ObjPrintf("?%s?", formal->items[0]->bytes);
            Xtl_ListAppendObj(usage, word);
            Xtl_DecrRefCount(word);
        } else {
            Xtl_ListAppendObj(usage, formal->items[0]);
        }
    }
    int rc = Xtl_SetError(ip, "wrong # args: should be \"%s%s\"", usage->bytes,
                          variadic ? " ?arg ...?" : "");
    Xtl_DecrRefCount(usage);
    return rc;
}

static int BindFormals(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv,
                        Formal *formals, int count) {
    int variadic = count && strcmp(formals[count - 1].items[0]->bytes, "args") == 0;
    int fixed = count - variadic;
    int supplied = objc - 1;
    if (supplied > fixed && !variadic)
        return ProcUsage(ip, objv[0]->bytes, formals, count, variadic);
    for (int i = supplied; i < fixed; ++i)
        if (formals[i].count == 1)
            return ProcUsage(ip, objv[0]->bytes, formals, count, variadic);
    for (int i = 0; i < fixed; ++i) {
        Formal *arg = formals + i;
        Xtl_Obj *value = i < supplied ? objv[i + 1] : arg->items[1];
        if (Xtl_SetVar2Ex(ip, arg->items[0]->bytes, NULL, value, XTL_LEAVE_ERR_MSG) != XTL_OK)
            return XTL_ERROR;
    }
    if (variadic) {
        int extra = supplied > fixed ? supplied - fixed : 0;
        Xtl_Obj *rest = Xtl_ListFromObjs(extra, extra ? objv + 1 + fixed : NULL);
        if (!rest) return XTL_ERROR;
        int rc = Xtl_SetVar2Ex(ip, "args", NULL, rest, XTL_LEAVE_ERR_MSG);
        Xtl_DecrRefCount(rest);
        return rc;
    }
    return XTL_OK;
}

int Xtl_EvalProcBody(Xtl_Interp *ip, ProcDef *pd, int objc, Xtl_Obj *const *objv,
                    int (*bodyProc)(Xtl_Interp *, void *), void *bodyData) {
    Formal *formals = NULL;
    int count = 0;
    if (ParseFormals(ip, pd->args, &formals, &count) != XTL_OK) return XTL_ERROR;
    Namespace *savedNs = ip->curNs;
    CallFrame *savedFrame = ip->frame;
    ip->curNs = pd->ns;
    Xtl_PushFrame(ip);
    if (ip->frame == savedFrame) {
        ip->curNs = savedNs;
        FreeFormals(formals, count);
        return XTL_ERROR;
    }
    ip->frame->proc = pd;
    Xtl_Obj *invocation = Xtl_ListFromObjs(objc, objv);
    ip->frame->invocation = invocation ? dt_strdup(invocation->bytes) : NULL;
    Xtl_DecrRefCount(invocation);
    int rc = BindFormals(ip, objc, objv, formals, count);
    FreeFormals(formals, count);
    if (rc == XTL_OK) rc = bodyProc(ip, bodyData);
    Xtl_PopFrame(ip);
    ip->curNs = savedNs;
    if (rc == XTL_RETURN) return Xtl_ConsumeReturn(ip);
    if (rc == XTL_BREAK || rc == XTL_CONTINUE)
        return Xtl_SetError(ip, "invoked \"%s\" outside of a loop",
                             rc == XTL_BREAK ? "break" : "continue");
    return rc;
}

void Xtl_ReleaseProc(void *data) {
    ProcDef *pd = data;
    if (--pd->refCount) return;
    Xtl_ProcJitFree(pd);
    dt_free(pd->name);
    dt_free(pd->args);
    dt_free(pd->body);
    dt_free(pd);
}

static int EvalBody(Xtl_Interp *ip, void *script) {
    return Xtl_Eval(ip,script);
}
static int EvalJitProcBody(Xtl_Interp *ip,void *definition) {
    return Xtl_JitProcBody(ip,(ProcDef*)definition);
}

static int InvokeProc(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    ProcDef *pd = data;
    ++pd->refCount;
    CommandEntry *entry = NULL;
    Xtl_CommandLookup(ip, objv[0]->bytes, &entry);
    if (entry && entry->proc == InvokeProc && entry->clientData == pd)
        pd->ns = entry->ns;
    int rc = Xtl_EvalProcBody(ip, pd, objc, objv, EvalJitProcBody, pd);
    Xtl_ReleaseProc(pd);
    return rc;
}

ProcDef *Xtl_FindProc(Xtl_Interp *ip, const char *name) {
    CommandEntry *entry = NULL;
    if (!ip || !name) return NULL;
    Xtl_CommandLookup(ip, name, &entry);
    return entry && entry->proc == InvokeProc ? entry->clientData : NULL;
}

static int CmdProc(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc != 4) return Xtl_WrongArgs(ip, "proc name args body");
    Formal *formals = NULL;
    int count = 0;
    if (ParseFormals(ip, objv[2]->bytes, &formals, &count) != XTL_OK) return XTL_ERROR;
    FreeFormals(formals, count);
    char *name = NULL;
    Namespace *ns = Xtl_NsSplitCommand(ip, objv[1]->bytes, 0, &name);
    if (!ns) return Xtl_SetError(ip, "can't create procedure \"%s\": unknown namespace", objv[1]->bytes);
    ProcDef *pd = dt_calloc(1, sizeof(*pd));
    if (!pd) return XTL_ERROR;
    pd->refCount = 1;
    pd->ns = ns;
    pd->name = dt_strdup(name);
    pd->args = dt_strdup(objv[2]->bytes);
    pd->body = dt_strdup(objv[3]->bytes);
    if (!pd->name || !pd->args || !pd->body ||
        Xtl_CreateObjCommand(ip, objv[1]->bytes, InvokeProc, pd, Xtl_ReleaseProc) != XTL_OK) {
        Xtl_ReleaseProc(pd);
        return XTL_ERROR;
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int CmdApply(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "apply lambdaExpr ?arg ...?");
    Xtl_Obj **lambda = NULL;
    int count = 0;
    if (Xtl_SplitList(ip, objv[1]->bytes, objv[1]->length, &lambda, &count) != XTL_OK)
        return XTL_ERROR;
    int rc;
    if (count < 2 || count > 3) {
        rc = Xtl_SetError(ip, "can't interpret \"%s\" as a lambda expression", objv[1]->bytes);
    } else {
        Namespace *saved = ip->curNs;
        ip->curNs = ip->globalNs;
        Namespace *ns = count == 3 ? Xtl_NsResolve(ip, lambda[2]->bytes, 0) : ip->globalNs;
        ip->curNs = saved;
        if (!ns) {
            rc = Xtl_SetError(ip, "namespace \"%s\" not found", lambda[2]->bytes);
        } else {
            ProcDef def = { .args = lambda[0]->bytes, .ns = ns };
            rc = Xtl_EvalProcBody(ip, &def, objc - 1, objv + 1, EvalBody, lambda[1]->bytes);
        }
    }
    Xtl_ReleaseWords(lambda, count);
    return rc;
}

int Xtl_ProcCmdInit(Xtl_Interp *ip) {
    if (Xtl_CreateObjCommand(ip, "proc", CmdProc, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "apply", CmdApply, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "upvar", CmdUpvar, NULL, NULL) != XTL_OK)
        return XTL_ERROR;
    return Xtl_CreateObjCommand(ip, "uplevel", CmdUplevel, NULL, NULL);
}
