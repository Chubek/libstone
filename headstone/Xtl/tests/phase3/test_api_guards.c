#include "tcl.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    Tcl_Interp *ip = Tcl_CreateInterp();
    CHECK(ip);
    Tcl_Obj *args[1] = {NULL};
    CHECK(Tcl_EvalObjv(ip, 1, args, 0) == TCL_ERROR);
    Tcl_CmdInfo info;
    CHECK(Tcl_GetCommandInfo(ip, "expr", &info));
    unsigned long epoch = Xtl_GuardEpoch(ip);
    CHECK(Tcl_SetCommandInfo(ip, "expr", &info));
    CHECK(Xtl_GuardEpoch(ip) != epoch);
    Tcl_DeleteInterp(ip);
    return 0;
}
