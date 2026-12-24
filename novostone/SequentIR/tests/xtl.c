#include "sequentir/xtl.h"
#include <assert.h>
#include <string.h>
int main(void){
    seq_context *c=seq_create();
    Tcl_Interp *i=Tcl_CreateInterp();
    assert(c&&i&&seq_xtl_install(i,c)==TCL_OK);
    assert(Tcl_Eval(i,"set ir {sequent 1\nfunc f u32\njoin entry\ncut add 20 22 -> x:u32\nreturn x\nend\n}; set rewritten [seq_native std.rewrite.fold $ir]; seq_native std.eval.run \"f\\n$rewritten\"")==TCL_OK);
    assert(strcmp(Tcl_GetStringResult(i),"42")==0);
    Tcl_DeleteInterp(i);seq_destroy(c);return 0;
}
