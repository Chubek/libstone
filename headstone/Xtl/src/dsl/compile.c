#include "xtl_dsl.h"

#include "../runtime/internal.h"

#include <stdint.h>
#include <string.h>

struct Xtl_Dsl {
    Xtl_DialectGrammar *grammar;
    size_t stageCount;
    Xtl_DslStage stages[];
};

static void FreeDslStorage(void *data) {
    Xtl_Dsl *dsl = data;
    if (dsl->grammar) Xtl_DialectGrammarFree(dsl->grammar);
    dt_free(dsl);
}

int Xtl_DslCreate(Xtl_Interp *interp, const Xtl_DslSpec *spec, Xtl_Dsl **out) {
    if (out) *out = NULL;
    if (!interp) return XTL_ERROR;
    if (!out || !spec || !spec->dialect)
        return Xtl_SetError(interp, "invalid DSL creation arguments");
    if (!spec->stages || spec->stageCount == 0)
        return Xtl_SetError(interp, "a DSL requires at least one lowering stage");
    if (spec->stageCount > (SIZE_MAX - sizeof(Xtl_Dsl)) / sizeof(Xtl_DslStage))
        return Xtl_SetError(interp, "too many DSL stages");
    for (size_t i = 0; i < spec->stageCount; i++) {
        if (!spec->stages[i].proc)
            return Xtl_SetError(interp, "DSL stage %zu has no callback", i + 1);
    }

    size_t stagesSize = spec->stageCount * sizeof(Xtl_DslStage);
    Xtl_Dsl *dsl = dt_malloc(sizeof(*dsl) + stagesSize);
    if (!dsl) return Xtl_SetError(interp, "out of memory");
    dsl->grammar = NULL;
    dsl->stageCount = spec->stageCount;
    memcpy(dsl->stages, spec->stages, stagesSize);

    Tcl_Preserve(interp);
    int status;
    if (Tcl_InterpDeleted(interp))
        status = Xtl_SetError(interp, "cannot create a DSL in a deleted interpreter");
    else
        status = Xtl_DialectCompile(interp, spec->dialect, &dsl->grammar);
    if (status == XTL_OK && Tcl_InterpDeleted(interp))
        status = Xtl_SetError(interp, "interpreter deleted during DSL creation");
    if (status == XTL_OK)
        *out = dsl;
    else
        Xtl_DslFree(dsl);
    Tcl_Release(interp);
    return status;
}

void Xtl_DslFree(Xtl_Dsl *dsl) {
    if (dsl) Tcl_EventuallyFree(dsl, FreeDslStorage);
}

int Xtl_DslCompile(Xtl_Interp *interp, const Xtl_Dsl *dsl, Xtl_Obj *source,
                   Xtl_Obj **out) {
    if (out) *out = NULL;
    if (!interp) return XTL_ERROR;
    if (!out || !dsl || !source)
        return Xtl_SetError(interp, "invalid DSL compilation arguments");
    if (Tcl_InterpDeleted(interp))
        return Xtl_SetError(interp, "cannot compile a DSL in a deleted interpreter");

    /* A stage can delete the interpreter or the command that owns dsl. */
    Tcl_Preserve(interp);
    Tcl_Preserve((void *)dsl);
    Xtl_IncrRefCount(source);
    Xtl_Obj *input = source;
    Xtl_IncrRefCount(input);

    int length;
    const char *bytes = Xtl_GetStringFromObj(source, &length);
    Xtl_DialectTree *tree = NULL;
    int status = XTL_OK;
    if (!Tcl_InterpDeleted(interp))
        status = Xtl_DialectParse(interp, dsl->grammar, bytes, (size_t)length, &tree);

    for (size_t i = 0; status == XTL_OK && i < dsl->stageCount; i++) {
        if (Tcl_InterpDeleted(interp)) break;
        Tcl_ResetResult(interp);
        if (Tcl_InterpDeleted(interp)) break;

        Xtl_DslStage stage = dsl->stages[i];
        status = stage.proc(stage.clientData, interp, input, source, tree);
        if (status != XTL_OK || Tcl_InterpDeleted(interp)) break;

        Xtl_Obj *next = Xtl_GetObjResult(interp);
        if (!next) {
            status = Xtl_SetError(interp, "DSL stage %zu produced no result object", i + 1);
            break;
        }
        Xtl_IncrRefCount(next);
        Xtl_DecrRefCount(input);
        input = next;
    }

    if (tree) Xtl_DialectTreeFree(tree);
    Xtl_DecrRefCount(source);
    if (status == XTL_OK && Tcl_InterpDeleted(interp))
        status = Xtl_SetError(interp, "interpreter deleted during DSL compilation");
    if (status == XTL_OK)
        *out = input;
    else
        Xtl_DecrRefCount(input);
    Tcl_Release((void *)dsl);
    Tcl_Release(interp);
    return status;
}

int Xtl_DslEval(Xtl_Interp *interp, const Xtl_Dsl *dsl, Xtl_Obj *source) {
    if (!interp) return XTL_ERROR;
    Tcl_Preserve(interp);
    Xtl_Obj *script;
    int status = Xtl_DslCompile(interp, dsl, source, &script);
    if (status == XTL_OK) {
        status = Xtl_EvalObjEx(interp, script, 0);
        Xtl_DecrRefCount(script);
    }
    Tcl_Release(interp);
    return status;
}
