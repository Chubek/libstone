#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_UNIFY
#include "mulib-typeinfer-unify.h"

#include <stdio.h>

int main(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t a, b, integer, function, resolved;
    int result = 1;
    if (mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, 0, 0, &a) != MULIB_TYPEINFER_OK ||
        mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, 1, 0, &b) != MULIB_TYPEINFER_OK ||
        mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_INT, 0, 0, &integer) != MULIB_TYPEINFER_OK ||
        mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, a, b, &function) != MULIB_TYPEINFER_OK)
        goto cleanup;

    {
        const mulib_typeinfer_equation_t equations[] = {{a, b}, {b, integer}};
        if (mulib_typeinfer_solve(&types, equations, 2, &function, 1, &resolved) != MULIB_TYPEINFER_OK)
            goto cleanup;
        const mulib_typeinfer_type_t *type = mulib_typeinfer_type_get(&types, resolved);
        if (type && type->kind == MULIB_TYPEINFER_ARROW && type->a == integer && type->b == integer) {
            puts("Int -> Int");
            result = 0;
        }
    }

cleanup:
    mulib_typeinfer_types_free(&types);
    return result;
}
