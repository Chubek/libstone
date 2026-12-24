#include "sequentir/xtl.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int oversized(seq_context *ctx, const char *input, seq_sink out, void *user) {
    (void)ctx; (void)input;
    return out(user, "x", (size_t)INT_MAX + 1);
}
static void eval(Tcl_Interp *i, const char *script, int expected) {
    int status = Tcl_Eval(i, script);
    if (status != expected) {
        fprintf(stderr, "script: %s\nresult: %s\n", script, Tcl_GetStringResult(i));
        exit(1);
    }
}
int main(void) {
    seq_context *c = seq_create();
    Tcl_Interp *i = Tcl_CreateInterp();
    if (!c || !i || seq_xtl_install(i, c) != TCL_OK ||
        seq_register(c, "test.oversized", oversized) ||
        Tcl_EvalFile(i, "scripts/sequentir.tcl") != TCL_OK) return 1;
    eval(i, "set ir {sequent 1\nfunc f u32\njoin entry\ncut add 20 22 -> x:u32\nreturn x\nend\n}", TCL_OK);
    eval(i, "seqir::verify $ir", TCL_OK);
    eval(i, "seqir::analyze $ir", TCL_OK);
    eval(i, "proc optimize {s} {seqir::fold $s}; set r [seqir::transform $ir optimize]; seq_native std.eval.run \"f\\n$r\"", TCL_OK);
    if (strcmp(Tcl_GetStringResult(i), "42")) return 1;
    eval(i, "seqir::transform {invalid} optimize", TCL_ERROR);
    eval(i, "proc bad {s} {return invalid}; seqir::transform $ir bad", TCL_ERROR);
    eval(i, "seq_native test.oversized {}", TCL_ERROR);
    eval(i, "seq_native", TCL_ERROR);
    Tcl_DeleteInterp(i);
    seq_destroy(c);
    return 0;
}
