#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_BIDIRECTIONAL
#include "mulib-typeinfer-bidirectional.h"

#include <assert.h>

int main(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t integer, identity, inferred = 0;
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_INT, 0, 0, &integer)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, integer, integer, &identity)
        == MULIB_TYPEINFER_OK);

    /* ((fn x => x) : Int -> Int) 42 */
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 1, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 2, identity, 0},
        {MULIB_TYPEINFER_EXPR_INT, 42, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 3, 4, 0},
    };
    const size_t count = sizeof(nodes) / sizeof(*nodes);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, count, 2, NULL, 0, &inferred)
        == MULIB_TYPEINFER_NEEDS_ANNOTATION);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, count, 2, NULL, 0, identity)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, count, 5, NULL, 0, &inferred)
        == MULIB_TYPEINFER_OK);
    assert(inferred == integer);

    mulib_typeinfer_types_free(&types);
    return 0;
}
