#include "xtl_dsl.h"
#include "../dialects/source_file.h"
#include "../runtime/internal.h"

int Xtl_DslCompileFile(Xtl_Interp *interp, const Xtl_Dsl *dsl,
                      const char *path, Xtl_Obj **out) {
    if (!out) return Xtl_SetError(interp, "missing DSL compile output");
    *out = NULL;
    if (!interp) return XTL_ERROR;
    if (!dsl) return Xtl_SetError(interp, "missing DSL");
    if (Tcl_InterpDeleted(interp))
        return Xtl_SetError(interp, "cannot compile a DSL in a deleted interpreter");

    Xtl_Obj *source = NULL;
    int status = Xtl_ReadSourceFile(interp, path, &source);
    if (status != XTL_OK) return status;

    status = Xtl_DslCompile(interp, dsl, source, out);
    Xtl_DecrRefCount(source);
    return status;
}

int Xtl_DslEvalFile(Xtl_Interp *interp, const Xtl_Dsl *dsl, const char *path) {
    if (!interp) return XTL_ERROR;
    if (!dsl) return Xtl_SetError(interp, "missing DSL");
    if (Tcl_InterpDeleted(interp))
        return Xtl_SetError(interp, "cannot evaluate a DSL in a deleted interpreter");

    Xtl_Obj *source = NULL;
    int status = Xtl_ReadSourceFile(interp, path, &source);
    if (status != XTL_OK) return status;

    status = Xtl_DslEval(interp, dsl, source);
    Xtl_DecrRefCount(source);
    return status;
}
