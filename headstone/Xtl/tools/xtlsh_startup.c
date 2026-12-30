#include "xtlsh_startup.h"
#include <stdio.h>

/* Xtl_SetVar retains its own reference. */
static int setGlobal(Xtl_Interp *ip, const char *name, Xtl_Obj *value) {
    if (!value) return XTL_ERROR;
    int rc = Xtl_SetVar(ip, name, value, XTL_GLOBAL_ONLY);
    Xtl_DecrRefCount(value);
    return rc;
}

int xtlsh_set_startup_vars(Xtl_Interp *ip, const char *argv0, int argc,
                          char *const *argv, int interactive) {
    Xtl_Obj *args = Xtl_NewStringObj("", 0);
    if (!args) return XTL_ERROR;
    for (int i = 0; i < argc; i++) {
        Xtl_Obj *arg = Xtl_NewStringObj(argv[i], -1);
        int rc = arg ? Xtl_ListObjAppendElement(ip, args, arg) : XTL_ERROR;
        Xtl_DecrRefCount(arg);
        if (rc != XTL_OK) {
            Xtl_DecrRefCount(args);
            return rc;
        }
    }

    if (setGlobal(ip, "argv", args) != XTL_OK ||
        setGlobal(ip, "argv0", Xtl_NewStringObj(argv0, -1)) != XTL_OK ||
        setGlobal(ip, "argc", Xtl_NewIntObj(argc)) != XTL_OK ||
        setGlobal(ip, "tcl_interactive", Xtl_NewIntObj(interactive)) != XTL_OK) {
        return XTL_ERROR;
    }
    return XTL_OK;
}

void xtlsh_flush_standard_output(void) {
    fflush(stdout);
    fflush(stderr);
#ifndef _WIN32
    Tcl_Channel output = Tcl_GetStdChannel(TCL_STDOUT);
    Tcl_Channel errors = Tcl_GetStdChannel(TCL_STDERR);
    if (output) Tcl_Flush(output);
    if (errors) Tcl_Flush(errors);
#endif
}
