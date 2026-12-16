#include "tcl.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main(void) {
    Xtl_Interp *ip=Xtl_CreateInterp(); CHECK(ip);
    CHECK(Xtl_Eval(ip,"set s {set x 41; incr x}")==XTL_OK);
    const char *borrowed=Xtl_GetStringResult(ip);
    CHECK(Xtl_Eval(ip,borrowed)==XTL_OK);
    CHECK(!strcmp(Xtl_GetStringResult(ip),"42"));
    CHECK(Xtl_Eval(ip,"set script {set script {}; set y 23}; set script")==XTL_OK);
    Xtl_Obj *v=Xtl_GetVar(ip,"script",0); CHECK(v);
    CHECK(Tcl_Eval(ip,Xtl_GetString(v))==TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip),"23"));
    Xtl_DeleteInterp(ip);return 0;
}
