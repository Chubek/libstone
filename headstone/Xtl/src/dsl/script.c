/* Script-facing PEG dialects and staged lowering. Prefixes are Tcl lists,
 * never interpolated into scripts; registration happens only after validation. */
#include "xtl_dsl.h"
#include "../runtime/internal.h"
#include <stdint.h>
#include <string.h>

typedef struct {
    Xtl_Dsl *dsl;
    size_t count;
    Tcl_Obj *prefixes[];
} ScriptDsl;

static void FreeScriptDsl(void *data) {
    ScriptDsl *state = data;
    Xtl_DslFree(state->dsl);
    for (size_t i = 0; i < state->count; ++i)
        Tcl_DecrRefCount(state->prefixes[i]);
    dt_free(state);
}

static void DeleteScriptDsl(void *data) {
    Tcl_EventuallyFree(data, FreeScriptDsl);
}

static int AddCapture(Xtl_Interp *ip, Tcl_Obj *list, const Xtl_DialectCapture *c) {
    Tcl_Obj *words[] = {
        Tcl_NewStringObj(c->name, -1), Tcl_NewWideIntObj((Tcl_WideInt)c->begin),
        Tcl_NewWideIntObj((Tcl_WideInt)c->end), Tcl_NewWideIntObj((Tcl_WideInt)c->next)
    };
    Tcl_Obj *row = NULL;
    int status = XTL_ERROR;
    if (words[0] && words[1] && words[2] && words[3])
        row = Tcl_NewListObj(4, words);
    if (row) {
        status = Tcl_ListObjAppendElement(ip, list, row);
        Tcl_BounceRefCount(row);
    } else {
        for (size_t i = 0; i < 4; ++i) if (words[i]) Tcl_BounceRefCount(words[i]);
        Xtl_SetError(ip, "out of memory building dialect capture");
    }
    return status;
}

static Tcl_Obj *CaptureList(Xtl_Interp *ip, const Xtl_DialectTree *tree) {
    Tcl_Obj *list = Tcl_NewListObj(0, NULL);
    if (!list) { Xtl_SetError(ip, "out of memory"); return NULL; }
    Tcl_IncrRefCount(list);
    for (size_t i = 0; i < Xtl_DialectCaptureCount(tree); ++i) {
        Xtl_DialectCapture c;
        if (Xtl_DialectCaptureAt(tree, i, &c) != XTL_OK ||
            AddCapture(ip, list, &c) != XTL_OK) {
            Tcl_DecrRefCount(list);
            return NULL;
        }
    }
    return list;
}

static int ScriptStage(void *data, Xtl_Interp *ip, Xtl_Obj *input,
                       Xtl_Obj *source, const Xtl_DialectTree *tree) {
    Tcl_Obj *call = Tcl_DuplicateObj(data);
    Tcl_Obj *captures = CaptureList(ip, tree);
    if (!call || !captures) {
        if (call) Tcl_BounceRefCount(call);
        if (captures) Tcl_DecrRefCount(captures);
        return Xtl_SetError(ip, "could not construct DSL stage call");
    }
    Tcl_IncrRefCount(call);
    int status = Tcl_ListObjAppendElement(ip, call, input);
    if (status == XTL_OK) status = Tcl_ListObjAppendElement(ip, call, source);
    if (status == XTL_OK) status = Tcl_ListObjAppendElement(ip, call, captures);
    Tcl_DecrRefCount(captures);
    Tcl_Size count;
    Tcl_Obj **words;
    if (status == XTL_OK) status = Tcl_ListObjGetElements(ip, call, &count, &words);
    if (status == XTL_OK) status = Tcl_EvalObjv(ip, count, words, 0);
    Tcl_DecrRefCount(call);
    return status;
}

static int ScriptDslCommand(void *data, Xtl_Interp *ip, int objc,
                            Xtl_Obj *const *objv) {
    if (objc != 3)
        return Xtl_WrongArgs(ip, "dslCommand compile|eval|compilefile|evalfile sourceOrPath");
    ScriptDsl *state = data;
    Tcl_Preserve(state);
    Tcl_Preserve(ip);
    const char *op = Tcl_GetString(objv[1]);
    Tcl_Obj *output = NULL;
    int status;
    if (!strcmp(op, "compile"))
        status = Xtl_DslCompile(ip, state->dsl, objv[2], &output);
    else if (!strcmp(op, "eval"))
        status = Xtl_DslEval(ip, state->dsl, objv[2]);
    else if (!strcmp(op, "compilefile"))
        status = Xtl_DslCompileFile(ip, state->dsl, Tcl_GetString(objv[2]), &output);
    else if (!strcmp(op, "evalfile"))
        status = Xtl_DslEvalFile(ip, state->dsl, Tcl_GetString(objv[2]));
    else
        status = Xtl_SetError(ip, "unknown DSL operation: %s", op);
    if (output) {
        Xtl_SetObjResult(ip, output);
        Xtl_DecrRefCount(output);
    }
    Tcl_Release(state);
    Tcl_Release(ip);
    return status;
}

static const char *CString(Xtl_Interp *ip, Tcl_Obj *obj) {
    Tcl_Size size;
    const char *s = Tcl_GetStringFromObj(obj, &size);
    if (strlen(s) != (size_t)size) {
        Xtl_SetError(ip, "embedded NUL in DSL descriptor or command name");
        return NULL;
    }
    return s;
}

static int DslCommand(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "xtl::dsl parse|define ...");
    const char *op = CString(ip, objv[1]);
    if (!op) return XTL_ERROR;
    if (!strcmp(op, "parse")) {
        if (objc != 4) return Xtl_WrongArgs(ip, "xtl::dsl parse grammar source");
        const char *grammar = CString(ip, objv[2]);
        if (!grammar) return XTL_ERROR;
        Xtl_Dialect desc = {grammar, "script dialect", XTL_DIALECT_EBNF};
        Xtl_DialectGrammar *compiled = NULL;
        Xtl_DialectTree *tree = NULL;
        int status = Xtl_DialectCompile(ip, &desc, &compiled);
        if (status == XTL_OK) {
            Tcl_Size len;
            const char *source = Tcl_GetStringFromObj(objv[3], &len);
            status = Xtl_DialectParse(ip, compiled, source, (size_t)len, &tree);
        }
        if (status == XTL_OK) {
            Tcl_Obj *list = CaptureList(ip, tree);
            if (list) { Tcl_SetObjResult(ip, list); Tcl_DecrRefCount(list); }
            else status = XTL_ERROR;
        }
        Xtl_DialectTreeFree(tree);
        Xtl_DialectGrammarFree(compiled);
        return status;
    }
    if (strcmp(op, "define") || objc != 5)
        return Xtl_WrongArgs(ip, "xtl::dsl define command grammar stagePrefixes");
    const char *name = CString(ip, objv[2]);
    const char *grammar = CString(ip, objv[3]);
    if (!name || !grammar) return XTL_ERROR;
    CommandEntry *existing = NULL;
    Xtl_CommandLookup(ip, name, &existing);
    if (!*name || existing)
        return Xtl_SetError(ip, "empty or already existing DSL command");
    Tcl_Size count;
    Tcl_Obj **prefixes;
    if (Tcl_ListObjGetElements(ip, objv[4], &count, &prefixes) != TCL_OK)
        return XTL_ERROR;
    /* Bound allocation and pipeline depth. */
    if (count < 1 || count > 1024) return Xtl_SetError(ip, "expected 1..1024 stage prefixes");
    ScriptDsl *state = dt_calloc(1, sizeof(*state) + (size_t)count * sizeof(Tcl_Obj *));
    Xtl_DslStage *stages = dt_calloc((size_t)count, sizeof(*stages));
    if (!state || !stages) {
        dt_free(state); dt_free(stages);
        return Xtl_SetError(ip, "out of memory");
    }
    int status = XTL_OK;
    for (Tcl_Size i = 0; i < count; ++i) {
        Tcl_Size length;
        status = Tcl_ListObjLength(ip, prefixes[i], &length);
        if (status != XTL_OK || !length) {
            if (status == XTL_OK) status = Xtl_SetError(ip, "empty stage prefix");
            break;
        }
        Tcl_IncrRefCount(prefixes[i]);
        state->prefixes[state->count++] = prefixes[i];
        stages[i] = (Xtl_DslStage){ScriptStage, prefixes[i]};
    }
    if (status == XTL_OK) {
        Xtl_Dialect desc = {grammar, "script dialect", XTL_DIALECT_EBNF};
        Xtl_DslSpec spec = {&desc, stages, (size_t)count};
        status = Xtl_DslCreate(ip, &spec, &state->dsl);
    }
    dt_free(stages);
    if (status == XTL_OK)
        status = Xtl_CreateObjCommand(ip, name, ScriptDslCommand, state, DeleteScriptDsl);
    if (status != XTL_OK) FreeScriptDsl(state);
    else Tcl_SetObjResult(ip, objv[2]);
    return status;
}

int Xtl_ScriptDslInit(Xtl_Interp *ip) {
    if (Xtl_CreateObjCommand(ip, "::xtl::dsl", DslCommand, NULL, NULL) != XTL_OK)
        return XTL_ERROR;
    return Tcl_PkgProvide(ip, "xtl::dsl", "0.1");
}
