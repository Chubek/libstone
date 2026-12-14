/* compat_sample.c -- sample Tcl C extension for Xtl.
 *
 * Compiled against Xtl's own tcl.h (cornerstone/Xtl/include), the
 * original Tcl-compliant C-API surface implemented by
 * src/interop/tcl_compat.c. No third-party Tcl headers or libraries are
 * involved. Loaded by tests/test_compat.c via dlopen + Sample_Init, the
 * same shape as a Tcl loadable package init function.
 */
#include <tcl.h>

static int sample_add(ClientData cd, Tcl_Interp *ip, Tcl_Size objc,
                      Tcl_Obj *const *objv) {
    int a, b;
    (void)cd;
    if (objc != 3) {
        Tcl_WrongNumArgs(ip, 1, objv, "a b");
        return TCL_ERROR;
    }
    if (Tcl_GetIntFromObj(ip, objv[1], &a) != TCL_OK ||
        Tcl_GetIntFromObj(ip, objv[2], &b) != TCL_OK)
        return TCL_ERROR;
    Tcl_SetObjResult(ip, Tcl_NewWideIntObj((Tcl_WideInt)a + b));
    return TCL_OK;
}

static int sample_version(ClientData cd, Tcl_Interp *ip, Tcl_Size objc,
                          Tcl_Obj *const *objv) {
    (void)cd;
    (void)objc;
    (void)objv;
    Tcl_SetObjResult(ip, Tcl_NewStringObj("compat_sample-1.0", -1));
    return TCL_OK;
}

int Sample_Init(Tcl_Interp *interp) {
    if (!interp) return TCL_ERROR;
    if (!Tcl_CreateObjCommand2(interp, "sample::add", sample_add, NULL, NULL))
        return TCL_ERROR;
    if (!Tcl_CreateObjCommand2(interp, "sample::version", sample_version, NULL,
                              NULL))
        return TCL_ERROR;
    return TCL_OK;
}
