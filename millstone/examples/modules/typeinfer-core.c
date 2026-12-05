#define MULIB_IMPL_TYPEINFER_CORE
#include "mulib-typeinfer-core.h"
#include <assert.h>

int main(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t integer, function;
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_INT, 0, 0, &integer) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, integer, integer,
                                   &function) == MULIB_TYPEINFER_OK);
    const mulib_typeinfer_expr_t identity[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 42, 0, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 42, 1, integer}
    };
    assert(mulib_typeinfer_expr_get(identity, 2, 2)->c ==
           mulib_typeinfer_type_get(&types, function)->a);
    mulib_typeinfer_types_free(&types);
    return 0;
}
