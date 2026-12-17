#include "XtlEval.hpp"
#include <string.h>

/* A stub makes this a standalone test of the generated adapter's ABI and
 * forwarding, not a test of the interpreter. */
int Xtl_Eval(Xtl_Interp *interp, const char *script)
{
    return interp == (Xtl_Interp *)0 && strcmp(script, "expr {6 * 7}") == 0
        ? XTL_RETURN : XTL_ERROR;
}

int main(void)
{
    return xtl_eval_fixture(NULL, "expr {6 * 7}") != XTL_RETURN ||
           xtl_eval_fixture(NULL, "other") != XTL_ERROR;
}
