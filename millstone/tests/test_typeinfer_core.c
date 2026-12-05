#define MULIB_IMPL_TYPEINFER_CORE
#include "mulib-typeinfer-core.h"
#include <assert.h>
#include <stdint.h>

static void type_arena(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t integer = 0, id = 0;
    assert(!mulib_typeinfer_type_get(&types, 1));
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_INT, 0, 0, &integer) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_INT, 0, 0, &id) ==
           MULIB_TYPEINFER_OK);
    assert(id == 1 && id == integer && types.count == 1);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, integer, 0, &id) ==
           MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_PRODUCT, integer, 2, &id) ==
           MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_BOOL, 1, 0, &id) ==
           MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, SIZE_MAX, 1, &id) ==
           MULIB_TYPEINFER_INVALID);
    assert(id == integer && types.count == 1);

    for (size_t symbol = 0; symbol < 64; ++symbol) {
        assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, symbol, 0, &id) ==
               MULIB_TYPEINFER_OK);
        assert(id == symbol + 2);
    }
    assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_VAR, SIZE_MAX, 0, &id) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_get(&types, id)->a == SIZE_MAX);
    assert(mulib_typeinfer_type_get(&types, integer)->kind == MULIB_TYPEINFER_INT);
    assert(!mulib_typeinfer_type_get(&types, 0));
    mulib_typeinfer_types_free(&types);
    assert(!types.nodes && !types.count && !types.capacity);
    mulib_typeinfer_types_free(&types);
    mulib_typeinfer_types_free(NULL);
}

static void expression_shape(void)
{
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 1, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, SIZE_MAX, 2, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 3, 0, 0},
        {MULIB_TYPEINFER_EXPR_FIRST, 5, 0, 0},
        {MULIB_TYPEINFER_EXPR_SECOND, 7, 0, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 2, SIZE_MAX, 0}
    };
    const size_t count = sizeof(nodes) / sizeof(*nodes);
    assert(!mulib_typeinfer_expr_get(NULL, 0, 1));
    assert(!mulib_typeinfer_expr_get(nodes, SIZE_MAX, 1));
    assert(!mulib_typeinfer_expr_get(nodes, count, 0));
    assert(!mulib_typeinfer_expr_get(nodes, count, count + 1));
    assert(mulib_typeinfer_expr_get(nodes, count, 1) == nodes);
    assert(mulib_typeinfer_expr_get(nodes, count, 2) == nodes + 1);
    assert(mulib_typeinfer_expr_get(nodes, count, 3) == nodes + 2);
    for (size_t id = 4; id < 8; ++id)
        assert(!mulib_typeinfer_expr_get(nodes, count, id));
    assert(mulib_typeinfer_expr_get(nodes, count, 8) == nodes + 7);
}

int main(void)
{
    type_arena();
    expression_shape();
    return 0;
}
