#define MULIB_IMPL_TYPEINFER
#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_BIDIRECTIONAL
#define MULIB_IMPL_TYPEINFER_INHABIT
#include "mulib-typeinfer.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t a, b, pair, goal;
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, 0, 0, &a) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, 1, 0, &b) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_PRODUCT, a, b, &pair) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, pair, a, &goal) ==
           MULIB_TYPEINFER_OK);

    /* Synthesize and check a function of type (a * b) -> a. */
    mulib_typeinfer_expr_t *nodes = NULL;
    size_t count = 0;
    mulib_typeinfer_status_t status =
        mulib_typeinfer_inhabit(&types, goal, NULL, 0, 32, 4096, &nodes, &count);
    if (status == MULIB_TYPEINFER_OK)
        status = mulib_typeinfer_bidirectional_check(&types, nodes, count, count,
                                                     NULL, 0, goal);
    puts(mulib_typeinfer_status_string(status));
    free(nodes);
    mulib_typeinfer_types_free(&types);
    return status == MULIB_TYPEINFER_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
