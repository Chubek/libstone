#include "xtl-amalgamated.h"

/* Compile declarations and types without requiring the Xtl library. */
static int (*eval_fn)(Xtl_Interp *, const char *) = Xtl_Eval;
static Xtl_Interp *(*create_fn)(void) = Xtl_CreateInterp;

int main(void)
{
    size_t n = 0;
    return sizeof(Xtl_Loc) == 0 || n != 0 || !eval_fn || !create_fn;
}
