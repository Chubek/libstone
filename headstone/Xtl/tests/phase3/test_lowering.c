#include "xtl.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main(void) {
    Xtl_Interp *ip = Xtl_CreateInterp(); CHECK(ip);
    const char *scripts[] = {"expr {42}", "expr {-42}", "expr {+0}", "expr {-2 * 21}", "expr {010 + 1}", "expr {-0.0}", "expr {-7 / 3}", "expr {-7 % 3}", "expr {7 % -3}", "expr {2.5 / 2}", "expr {(-5 & 7) | 16 ^ 2}"};
    const char *answers[] = {"42", "-42", "0", "-42", "11", "-0.0", "-3", "2", "-2", "1.25", "19"};
    for (unsigned i=0; i<sizeof(scripts)/sizeof(*scripts); ++i) {
        char dump[2048];
        Xtl_ILUnit *unit = Xtl_CompileScript(ip,scripts[i],NULL,0); CHECK(unit);
        Xtl_DumpUnit(unit,dump,sizeof dump);
        if (i<4) CHECK(!strstr(dump,"call \"expr\""));
        CHECK(Xtl_ExecUnit(ip,unit)==XTL_OK);
        if (strcmp(Xtl_GetStringResult(ip),answers[i])) {
            fprintf(stderr, "%s: expected <%s>, got <%s>\n",scripts[i],answers[i],Xtl_GetStringResult(ip));
            return 1;
        }
        Xtl_FreeUnit(unit);
    }
    CHECK(Xtl_Eval(ip,"proc a {} {expr {1+2}}; proc b {} {expr {3+4}}") == XTL_OK);
    Xtl_ILUnit *u = Xtl_CompileProc(ip,"a",NULL,0); CHECK(u);
    Xtl_Obj *arg = Xtl_NewStringObj("b",-1); CHECK(arg);
    CHECK(Xtl_ExecProcUnit(ip,u,"b",1,&arg)==XTL_ERROR);
    Xtl_DecrRefCount(arg); Xtl_FreeUnit(u); Xtl_DeleteInterp(ip); return 0;
}
