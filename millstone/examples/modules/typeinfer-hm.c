#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_HM
#include "mulib-typeinfer-hm.h"

#include <stdio.h>

int main(void)
{
    enum { x, identity };
    /* let identity = \x. x in (identity true, identity 42) */
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, x, 0, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, x, 1, 0},
        {MULIB_TYPEINFER_EXPR_VAR, identity, 0, 0},
        {MULIB_TYPEINFER_EXPR_BOOL, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 42, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 3, 4, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 3, 5, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 6, 7, 0},
        {MULIB_TYPEINFER_EXPR_LET, identity, 2, 8}
    };
    const size_t count = sizeof(nodes) / sizeof(*nodes);
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t result;
    mulib_typeinfer_status_t status =
        mulib_typeinfer_hm_infer(&types, nodes, count, count, NULL, &result);
    int ok = 0;
    if (status == MULIB_TYPEINFER_OK) {
        const mulib_typeinfer_type_t *pair = mulib_typeinfer_type_get(&types, result);
        if (pair && pair->kind == MULIB_TYPEINFER_PRODUCT) {
            const mulib_typeinfer_type_t *first = mulib_typeinfer_type_get(&types, pair->a);
            const mulib_typeinfer_type_t *second = mulib_typeinfer_type_get(&types, pair->b);
            ok = first && second && first->kind == MULIB_TYPEINFER_BOOL &&
                 second->kind == MULIB_TYPEINFER_INT;
        }
    }
    if (ok) puts("Bool * Int");
    else fprintf(stderr, "Expected Bool * Int (inference status: %d)\n", (int)status);
    mulib_typeinfer_types_free(&types);
    return ok ? 0 : 1;
}
