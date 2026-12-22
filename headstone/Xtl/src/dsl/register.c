#include "xtl_dsl.h"
#include "../runtime/internal.h"

static void DeleteDslCommand(void *clientData) {
    Xtl_DslFree(clientData);
}

static int EvalDslCommand(void *clientData, Xtl_Interp *interp, int objc,
                          Xtl_Obj *const *objv) {
    if (objc != 2) {
        Tcl_WrongNumArgs(interp, objc > 0 ? 1 : 0, objv, "source");
        return XTL_ERROR;
    }

    /* A stage can delete or replace the command while it is running. */
    Tcl_Preserve(clientData);
    int status = Xtl_DslEval(interp, clientData, objv[1]);
    Tcl_Release(clientData);
    return status;
}

int Xtl_DslRegister(Xtl_Interp *interp, const char *command,
                    const Xtl_DslSpec *spec) {
    if (!interp) return XTL_ERROR;
    if (!command) return Xtl_SetError(interp, "missing DSL command name");
    if (Tcl_InterpDeleted(interp))
        return Xtl_SetError(interp, "cannot register a DSL command in a deleted interpreter");

    /* A replacement callback may invalidate storage backing the caller's name. */
    char *name = dt_strdup(command);
    if (!name) return Xtl_SetError(interp, "out of memory");

    Xtl_Dsl *dsl = NULL;
    int status = Xtl_DslCreate(interp, spec, &dsl);
    if (status != XTL_OK) {
        dt_free(name);
        return status;
    }

    Tcl_Preserve(interp);
    /* Use the entry returned by the native object-command registrar so cleanup
     * can target this command even if the old deletion callback changes scope. */
    CommandEntry *entry = Xtl_CreateCommandEntry(interp, name, EvalDslCommand,
                                                 dsl, DeleteDslCommand);
    if (!entry) Xtl_DslFree(dsl);

    if (Tcl_InterpDeleted(interp)) {
        status = Xtl_SetError(interp, "cannot register a DSL command in a deleted interpreter");
    } else if (!entry) {
        status = Xtl_SetError(interp, "could not register DSL command \"%s\"", name);
    } else if (entry->ns->deleted) {
        status = Xtl_SetError(interp, "could not register DSL command \"%s\": namespace was deleted",
                              name);
    }
    if (entry && status != XTL_OK) Xtl_DeleteCommandEntry(interp, entry);

    dt_free(name);
    Tcl_Release(interp);
    return status;
}
