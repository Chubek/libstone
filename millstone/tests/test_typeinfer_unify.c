#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_UNIFY
#include "mulib-typeinfer-unify.h"

#include <assert.h>
#include <stdint.h>

static mulib_typeinfer_type_id_t make_type(mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_kind_t kind, size_t a, size_t b)
{
    mulib_typeinfer_type_id_t id = 0;
    assert(mulib_typeinfer_type_make(types, kind, a, b, &id) == MULIB_TYPEINFER_OK);
    return id;
}

static void test_composition(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t a = make_type(&types, MULIB_TYPEINFER_VAR, 0, 0);
    mulib_typeinfer_type_id_t b = make_type(&types, MULIB_TYPEINFER_VAR, 1, 0);
    mulib_typeinfer_type_id_t c = make_type(&types, MULIB_TYPEINFER_VAR, 2, 0);
    mulib_typeinfer_type_id_t d = make_type(&types, MULIB_TYPEINFER_VAR, 3, 0);
    mulib_typeinfer_type_id_t e = make_type(&types, MULIB_TYPEINFER_VAR, SIZE_MAX, 0);
    mulib_typeinfer_type_id_t f = make_type(&types, MULIB_TYPEINFER_VAR, 5, 0);
    mulib_typeinfer_type_id_t unit = make_type(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t boolean = make_type(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    mulib_typeinfer_type_id_t cu = make_type(&types, MULIB_TYPEINFER_PRODUCT, c, unit);
    mulib_typeinfer_type_id_t de = make_type(&types, MULIB_TYPEINFER_PRODUCT, d, e);
    mulib_typeinfer_type_id_t arrow = make_type(&types, MULIB_TYPEINFER_ARROW, a, de);
    mulib_typeinfer_type_id_t cd = make_type(&types, MULIB_TYPEINFER_ARROW, c, d);
    mulib_typeinfer_type_id_t ib = make_type(&types, MULIB_TYPEINFER_ARROW, integer, boolean);
    const mulib_typeinfer_equation_t equations[] = {{a, b}, {b, cu}, {cd, ib}, {f, e}};
    mulib_typeinfer_type_id_t ids[] = {arrow, b, c, d, f, 0};
    size_t count = types.count;

    assert(mulib_typeinfer_solve(&types, equations, 4, NULL, 0, NULL) == MULIB_TYPEINFER_OK);
    assert(types.count == count);

    /* A staged result also permits partially overlapping input and output. */
    assert(mulib_typeinfer_solve(&types, equations, 4, ids, 5, ids + 1) == MULIB_TYPEINFER_OK);
    assert(types.count == count + 3);
    assert(ids[0] == arrow && ids[3] == integer && ids[4] == boolean && ids[5] == e);
    const mulib_typeinfer_type_t *node = mulib_typeinfer_type_get(&types, ids[1]);
    assert(node && node->kind == MULIB_TYPEINFER_ARROW && node->a == ids[2]);
    mulib_typeinfer_type_id_t right = node->b;
    node = mulib_typeinfer_type_get(&types, right);
    assert(node && node->kind == MULIB_TYPEINFER_PRODUCT && node->a == boolean && node->b == e);
    node = mulib_typeinfer_type_get(&types, ids[2]);
    assert(node && node->kind == MULIB_TYPEINFER_PRODUCT && node->a == integer && node->b == unit);
    node = mulib_typeinfer_type_get(&types, arrow);
    assert(node && node->a == a && node->b == de);

    mulib_typeinfer_type_id_t again = 0;
    assert(mulib_typeinfer_solve(&types, equations, 4, &arrow, 1, &again) == MULIB_TYPEINFER_OK);
    assert(again == ids[1] && types.count == count + 3);
    assert(mulib_typeinfer_solve(&types, NULL, 0, &arrow, 1, &again) == MULIB_TYPEINFER_OK);
    assert(again == arrow && types.count == count + 3);
    mulib_typeinfer_types_free(&types);
}

static void test_failure(void)
{
    mulib_typeinfer_types_t types = {0};
    assert(mulib_typeinfer_solve(&types, NULL, 0, NULL, 0, NULL) == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_solve(NULL, NULL, 0, NULL, 0, NULL) == MULIB_TYPEINFER_INVALID);
    mulib_typeinfer_types_t malformed = {NULL, 0, 1};
    assert(mulib_typeinfer_solve(&malformed, NULL, 0, NULL, 0, NULL) == MULIB_TYPEINFER_INVALID);
    mulib_typeinfer_type_id_t a = make_type(&types, MULIB_TYPEINFER_VAR, 0, 0);
    mulib_typeinfer_type_id_t b = make_type(&types, MULIB_TYPEINFER_VAR, 1, 0);
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t top = make_type(&types, MULIB_TYPEINFER_TOP, 0, 0);
    mulib_typeinfer_type_id_t bottom = make_type(&types, MULIB_TYPEINFER_BOTTOM, 0, 0);
    mulib_typeinfer_type_id_t ai = make_type(&types, MULIB_TYPEINFER_ARROW, a, integer);
    mulib_typeinfer_type_id_t bi = make_type(&types, MULIB_TYPEINFER_ARROW, b, integer);
    mulib_typeinfer_type_id_t pb = make_type(&types, MULIB_TYPEINFER_PRODUCT, b, integer);
    mulib_typeinfer_type_id_t pp = make_type(&types, MULIB_TYPEINFER_PRODUCT, pb, integer);
    const mulib_typeinfer_equation_t direct[] = {{a, ai}};
    const mulib_typeinfer_equation_t indirect[] = {{a, b}, {b, ai}};
    const mulib_typeinfer_equation_t inside[] = {{a, pb}, {ai, bi}};
    const mulib_typeinfer_equation_t mismatch[] = {{a, pb}, {top, bottom}};
    const mulib_typeinfer_equation_t wrong_constructor[] = {{bi, pb}};
    const mulib_typeinfer_equation_t invalid[] = {{a, pb}, {b, 0}};
    const size_t count = types.count;
    const mulib_typeinfer_type_id_t invalid_request = count + 1;
    mulib_typeinfer_type_id_t out = SIZE_MAX;

    assert(mulib_typeinfer_solve(&types, direct, 1, NULL, 0, NULL) == MULIB_TYPEINFER_OCCURS);
    assert(mulib_typeinfer_solve(&types, indirect, 2, &a, 1, &out) == MULIB_TYPEINFER_OCCURS);
    assert(mulib_typeinfer_solve(&types, inside, 2, &a, 1, &out) == MULIB_TYPEINFER_OCCURS);
    assert(mulib_typeinfer_solve(&types, mismatch, 2, &a, 1, &out) == MULIB_TYPEINFER_MISMATCH);
    assert(mulib_typeinfer_solve(&types, wrong_constructor, 1, &a, 1, &out) == MULIB_TYPEINFER_MISMATCH);
    assert(mulib_typeinfer_solve(&types, invalid, 2, &a, 1, &out) == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_solve(&types, NULL, 1, &a, 1, &out) == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_solve(&types, NULL, 0, NULL, 1, &out) == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_solve(&types, NULL, 0, &invalid_request, 1, &out) == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_solve(&types, NULL, 0, &a, 1, NULL) == MULIB_TYPEINFER_INVALID);
    assert(out == SIZE_MAX && types.count == count);

    /* A failed solve does not bind variables for the next call. */
    const mulib_typeinfer_equation_t valid[] = {{a, pb}};
    assert(mulib_typeinfer_solve(&types, valid, 1, &ai, 1, &out) == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_type_get(&types, out)->a == pb);
    assert(mulib_typeinfer_solve(&types, valid, 1, &pp, 1, &out) == MULIB_TYPEINFER_OK);
    assert(out == pp);
    mulib_typeinfer_types_free(&types);
}

static void test_shared_dag_and_depth(void)
{
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t variable = make_type(&types, MULIB_TYPEINFER_VAR, 0, 0);
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t left = variable, right = integer, out = 0;
    for (size_t i = 1; i < 256; ++i) {
        left = make_type(&types, MULIB_TYPEINFER_PRODUCT, left, left);
        right = make_type(&types, MULIB_TYPEINFER_PRODUCT, right, right);
    }
    const mulib_typeinfer_equation_t equal[] = {{left, right}};
    assert(mulib_typeinfer_solve(&types, equal, 1, &variable, 1, &out) == MULIB_TYPEINFER_OK);
    assert(out == integer);
    assert(mulib_typeinfer_solve(&types, equal, 1, &left, 1, &out) == MULIB_TYPEINFER_OK);
    assert(out == right);

    /* A cached child at the depth limit still contributes its full height. */
    mulib_typeinfer_type_id_t deep = make_type(&types, MULIB_TYPEINFER_PRODUCT, left, right);
    const mulib_typeinfer_equation_t identity[] = {{left, left}};
    const size_t count = types.count;
    out = SIZE_MAX;
    assert(mulib_typeinfer_solve(&types, identity, 1, &deep, 1, &out) == MULIB_TYPEINFER_LIMIT);
    assert(mulib_typeinfer_solve(&types, equal, SIZE_MAX, &left, 1, &out) == MULIB_TYPEINFER_LIMIT);
    assert(out == SIZE_MAX && types.count == count);
    mulib_typeinfer_types_free(&types);
}

static void test_reification_rollback(void)
{
    enum { REQUESTS = 3072 };
    mulib_typeinfer_types_t types = {0};
    mulib_typeinfer_type_id_t variable = make_type(&types, MULIB_TYPEINFER_VAR, 0, 0);
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t requested[REQUESTS], out[REQUESTS];
    for (size_t i = 0; i < REQUESTS; ++i) {
        mulib_typeinfer_type_id_t leaf = make_type(&types, MULIB_TYPEINFER_VAR, i + 1, 0);
        requested[i] = make_type(&types, MULIB_TYPEINFER_PRODUCT, variable, leaf);
        out[i] = SIZE_MAX;
    }

    /* The work bound is reached only after some new compound types were interned. */
    const size_t count = types.count;
    const mulib_typeinfer_equation_t binding[] = {{variable, integer}};
    assert(mulib_typeinfer_solve(&types, binding, 1, requested, REQUESTS, out) == MULIB_TYPEINFER_LIMIT);
    assert(types.count == count && !mulib_typeinfer_type_get(&types, count + 1));
    for (size_t i = 0; i < REQUESTS; ++i) assert(out[i] == SIZE_MAX);
    assert(mulib_typeinfer_solve(&types, binding, 1, requested, 1, out) == MULIB_TYPEINFER_OK);
    assert(out[0] == count + 1 && types.count == count + 1);
    assert(mulib_typeinfer_type_get(&types, out[0])->a == integer);
    mulib_typeinfer_types_free(&types);
}

int main(void)
{
    test_composition();
    test_failure();
    test_shared_dag_and_depth();
    test_reification_rollback();
    return 0;
}
