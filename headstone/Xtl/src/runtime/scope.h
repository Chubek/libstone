#pragma once

#include "internal.h"

int Xtl_NamespaceCmdInit(Xtl_Interp *ip);
char *Xtl_NamespaceName(Namespace *ns);
void Xtl_NsDetach(Xtl_Interp *ip, Namespace *ns);
void Xtl_FreeRetiredNamespaces(Xtl_Interp *ip);
int Xtl_FindLevel(Xtl_Interp *ip, const char *spec, CallFrame **frame);
int Xtl_LinkVar(Xtl_Interp *ip, CallFrame *frame, Namespace *ns,
                const char *target, const char *local);
int Xtl_SetVarResult(Xtl_Interp *ip, const char *name, const char *element,
                     Xtl_Obj *obj, int flags, Xtl_Obj **result);
Xtl_Obj *Xtl_GetVarForAppend(Xtl_Interp *ip, const char *name, const char *element, int flags);
int Xtl_UnsetVar2(Xtl_Interp *ip, const char *name, const char *element, int flags);
int Xtl_VarTraceDispatch(Xtl_Interp *ip, VarEntry *entry, VarEntry *base,
                        const char *op, const char *name, const char *element);
int Xtl_ConsumeReturn(Xtl_Interp *ip);
Xtl_Obj *Xtl_CompletionOptions(Xtl_Interp *ip, int status);
int Xtl_ApplyCompletionOptions(Xtl_Interp *ip, int optionCount,
                               Xtl_Obj *const *items, Xtl_Obj *result);
int Xtl_ExprBoolean(Xtl_Interp *ip, const char *expr, int *out);
Xtl_Obj *Xtl_ConcatScript(int count, Xtl_Obj *const *items);
int Xtl_EvalProcBody(Xtl_Interp *ip, ProcDef *pd, int objc,
                    Xtl_Obj *const *objv, int (*bodyProc)(Xtl_Interp *, void *),
                    void *bodyData);
void Xtl_ReleaseProc(void *data);

static inline void Xtl_ReleaseWords(Xtl_Obj **words, int count) {
    for (int i = 0; i < count; ++i) Xtl_DecrRefCount(words[i]);
    dt_free(words);
}

static inline int Xtl_ListAppendString(Xtl_Obj *list, const char *text) {
    Xtl_Obj *word = Xtl_NewStringObj(text, -1);
    int status = Xtl_ListAppendObj(list, word);
    Xtl_DecrRefCount(word);
    return status;
}

static inline int Xtl_IntResult(Xtl_Interp *ip, long value) {
    Xtl_Obj *result = Xtl_NewIntObj(value);
    if (!result) return XTL_ERROR;
    Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    return XTL_OK;
}
