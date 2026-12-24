#include "sequentir/xtl.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int bad_output(seq_context *ctx, const char *input, seq_sink out, void *user) {
    (void)ctx; (void)input;
    out(user, "prefix", 6);
    out(user, "x", (size_t)INT_MAX + 1);
    out(user, "suffix", 6);
    return 0; /* A buggy extension ignored the sink failure. */
}
static int pieces(seq_context *ctx, const char *input, seq_sink out, void *user) {
    (void)ctx; (void)input;
    return out(user, "ab", 2) || out(user, NULL, 0) || out(user, "cd", 2);
}
int main(void) {
    seq_context *ctx = seq_create();
    Tcl_Interp *interp = Tcl_CreateInterp();
    int ok = ctx && interp && seq_xtl_install(interp, ctx) == TCL_OK &&
        !seq_register(ctx, "test.bad", bad_output) &&
        !seq_register(ctx, "test.pieces", pieces);
    if (ok) ok = Tcl_Eval(interp, "seq_native test.bad {}") == TCL_ERROR &&
        strstr(Tcl_GetStringResult(interp), "output collection failed") != NULL;
    if (ok) ok = Tcl_Eval(interp, "seq_native test.pieces {}") == TCL_OK &&
        strcmp(Tcl_GetStringResult(interp), "abcd") == 0;
    if (!ok) fprintf(stderr, "Xtl bridge regression: %s\n",
                     interp ? Tcl_GetStringResult(interp) : "no interpreter");
    if (interp) Tcl_DeleteInterp(interp);
    seq_destroy(ctx);
    return ok ? 0 : 1;
}
