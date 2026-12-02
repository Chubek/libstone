#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_INHABIT
#include "mulib-typeinfer-inhabit.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t atom, identity;
    mulib_typeinfer_expr_t *nodes = NULL;
    size_t count = 0;
    int result = EXIT_FAILURE;

    if (mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, 0, 0, &atom)
            != MULIB_TYPEINFER_OK ||
        mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, atom, atom,
                                  &identity) != MULIB_TYPEINFER_OK ||
        mulib_typeinfer_inhabit(&types, identity, NULL, 0, 8, 100,
                                &nodes, &count) != MULIB_TYPEINFER_OK)
        goto cleanup;

    const mulib_typeinfer_expr_t *lambda = mulib_typeinfer_expr_get(nodes, count, count);
    if (!lambda || lambda->kind != MULIB_TYPEINFER_EXPR_LAMBDA || lambda->c != atom)
        goto cleanup;
    const mulib_typeinfer_expr_t *body = mulib_typeinfer_expr_get(nodes, count, lambda->b);
    if (!body || body->kind != MULIB_TYPEINFER_EXPR_VAR || body->a != lambda->a)
        goto cleanup;

    printf("lambda x%zu : A. x%zu\n", lambda->a, body->a);
    result = EXIT_SUCCESS;

cleanup:
    free(nodes);
    mulib_typeinfer_types_free(&types);
    return result;
}
