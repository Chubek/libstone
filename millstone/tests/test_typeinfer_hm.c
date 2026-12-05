#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

static void *blocked_allocation;
static int fail_allocation;

static void *test_realloc(void *ptr, size_t size)
{
    if (fail_allocation || (blocked_allocation && ptr == blocked_allocation))
        return NULL;
    return realloc(ptr, size);
}

#define realloc test_realloc
#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_HM
#include "mulib-typeinfer-hm.h"
#undef realloc

#define COUNT(array) (sizeof(array) / sizeof(*(array)))

static mulib_typeinfer_type_id_t intern(mulib_typeinfer_types_t *types,
                                       mulib_typeinfer_type_kind_t kind, size_t a, size_t b)
{
    mulib_typeinfer_type_id_t result;
    assert(mulib_typeinfer_type_make(types, kind, a, b, &result) == MULIB_TYPEINFER_OK);
    return result;
}

static mulib_typeinfer_type_id_t infer(mulib_typeinfer_types_t *types,
    const mulib_typeinfer_expr_t *nodes, size_t count)
{
    mulib_typeinfer_type_id_t result;
    assert(mulib_typeinfer_hm_infer(types, nodes, count, count, NULL, &result) ==
           MULIB_TYPEINFER_OK);
    return result;
}

static void fails(mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
                  size_t count, const mulib_typeinfer_hm_limits_t *limits,
                  mulib_typeinfer_status_t expected)
{
    mulib_typeinfer_type_id_t result = SIZE_MAX;
    const size_t initial_count = types->count;
    assert(mulib_typeinfer_hm_infer(types, nodes, count, count, limits, &result) == expected);
    assert(result == SIZE_MAX && types->count == initial_count);
}

static void let_polymorphism(void)
{
    /* let id = \x. x in (id true, id 1) */
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 1, 0},
        {MULIB_TYPEINFER_EXPR_VAR, SIZE_MAX, 0, 0},
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 3, 4, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 3, 5, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 6, 7, 0},
        {MULIB_TYPEINFER_EXPR_LET, SIZE_MAX, 2, 8}
    };
    mulib_typeinfer_types_t types = {0};
    const size_t boolean = intern(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    const size_t integer = intern(&types, MULIB_TYPEINFER_INT, 0, 0);
    const size_t expected = intern(&types, MULIB_TYPEINFER_PRODUCT, boolean, integer);
    assert(infer(&types, nodes, COUNT(nodes)) == expected);
    assert(infer(&types, nodes, COUNT(nodes)) == expected);
    assert(types.count == 3);
    mulib_typeinfer_types_free(&types);
}

static void capture_and_principal_type(void)
{
    /* \f. let g = \x. (f (), x) in (g true, g 1) */
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_UNIT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 1, 2, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 3, 4, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 5, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 2, 0, 0},
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 7, 8, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 7, 9, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 10, 11, 0},
        {MULIB_TYPEINFER_EXPR_LET, 2, 6, 12},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 13, 0}
    };
    /* \f. let y = f () in (y true, y 1) */
    const mulib_typeinfer_expr_t monomorphic[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_UNIT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 1, 2, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 4, 5, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 4, 6, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 7, 8, 0},
        {MULIB_TYPEINFER_EXPR_LET, 1, 3, 9},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 10, 0}
    };
    /* \x. \y. (y, x) */
    const mulib_typeinfer_expr_t order[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 2, 1, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 3, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 4, 0}
    };
    mulib_typeinfer_types_t types = {0};
    const size_t unit = intern(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    const size_t boolean = intern(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    const size_t integer = intern(&types, MULIB_TYPEINFER_INT, 0, 0);
    const size_t a = intern(&types, MULIB_TYPEINFER_VAR, 0, 0);
    const size_t b = intern(&types, MULIB_TYPEINFER_VAR, 1, 0);
    const size_t fn = intern(&types, MULIB_TYPEINFER_ARROW, unit, a);
    const size_t first = intern(&types, MULIB_TYPEINFER_PRODUCT, a, boolean);
    const size_t second = intern(&types, MULIB_TYPEINFER_PRODUCT, a, integer);
    const size_t pair = intern(&types, MULIB_TYPEINFER_PRODUCT, first, second);
    const size_t captured = intern(&types, MULIB_TYPEINFER_ARROW, fn, pair);
    const size_t swapped = intern(&types, MULIB_TYPEINFER_PRODUCT, b, a);
    const size_t inner = intern(&types, MULIB_TYPEINFER_ARROW, b, swapped);
    const size_t ordered = intern(&types, MULIB_TYPEINFER_ARROW, a, inner);
    assert(infer(&types, nodes, COUNT(nodes)) == captured);
    assert(infer(&types, order, COUNT(order)) == ordered);
    fails(&types, monomorphic, COUNT(monomorphic), NULL, MULIB_TYPEINFER_MISMATCH);
    mulib_typeinfer_types_free(&types);
}

static void scope_and_projections(void)
{
    /* let x = 1 in (if true then (let x = true in x) else false, x) */
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_LET, 0, 2, 3},
        {MULIB_TYPEINFER_EXPR_IF, 2, 4, 2},
        {MULIB_TYPEINFER_EXPR_PAIR, 5, 3, 0},
        {MULIB_TYPEINFER_EXPR_LET, 0, 1, 6},
        {MULIB_TYPEINFER_EXPR_FIRST, 7, 0, 0},
        {MULIB_TYPEINFER_EXPR_SECOND, 7, 0, 0}
    };
    const mulib_typeinfer_expr_t nonrecursive[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_LET, 0, 1, 1}
    };
    mulib_typeinfer_types_t types = {0};
    const size_t boolean = intern(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    const size_t integer = intern(&types, MULIB_TYPEINFER_INT, 0, 0);
    assert(infer(&types, nodes, 8) == boolean);
    assert(infer(&types, nodes, COUNT(nodes)) == integer);
    fails(&types, nonrecursive, COUNT(nonrecursive), NULL, MULIB_TYPEINFER_UNBOUND);
    mulib_typeinfer_types_free(&types);
}

static void annotations(void)
{
    mulib_typeinfer_types_t types = {0};
    const size_t symbol = intern(&types, MULIB_TYPEINFER_VAR, SIZE_MAX, 0);
    const size_t pair = intern(&types, MULIB_TYPEINFER_PRODUCT, symbol, symbol);
    const size_t integer = intern(&types, MULIB_TYPEINFER_INT, 0, 0);
    const size_t boolean = intern(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    const size_t top = intern(&types, MULIB_TYPEINFER_TOP, 0, 0);
    const size_t expected = intern(&types, MULIB_TYPEINFER_PRODUCT, boolean, integer);
    /* Two annotations of the same symbol are independent. */
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, symbol, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 3, integer},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 4, 5, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 6, symbol, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 2, 7, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 8, pair, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, top, 0},
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, SIZE_MAX, 0}
    };
    assert(infer(&types, nodes, 8) == expected);
    fails(&types, nodes, 9, NULL, MULIB_TYPEINFER_MISMATCH);
    fails(&types, nodes, 10, NULL, MULIB_TYPEINFER_INVALID);
    fails(&types, nodes, COUNT(nodes), NULL, MULIB_TYPEINFER_INVALID);
    mulib_typeinfer_types_free(&types);
}

static void shared_annotation_type(void)
{
    mulib_typeinfer_types_t types = {0};
    size_t input = intern(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    for (size_t i = 0; i < 24; ++i)
        input = intern(&types, MULIB_TYPEINFER_PRODUCT, input, input);
    const size_t expected = intern(&types, MULIB_TYPEINFER_ARROW, input, input);
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 1, input}
    };
    const mulib_typeinfer_hm_limits_t limits = {5000, 32};
    const mulib_typeinfer_hm_limits_t shallow = {0, 16};
    size_t result;
    /* A large unfolded type still fits the budget as an interned DAG. */
    assert(mulib_typeinfer_hm_infer(&types, nodes, COUNT(nodes), COUNT(nodes),
                                   &limits, &result) == MULIB_TYPEINFER_OK);
    assert(result == expected && types.count == 26);
    fails(&types, nodes, COUNT(nodes), &shallow, MULIB_TYPEINFER_LIMIT);
    mulib_typeinfer_types_free(&types);
}

static void failures_and_limits(void)
{
    const mulib_typeinfer_expr_t invalid[] = {
        {MULIB_TYPEINFER_EXPR_PAIR, 0, 1, 0}
    };
    const mulib_typeinfer_expr_t occurs[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 1, 1, 0},
        {MULIB_TYPEINFER_EXPR_LAMBDA, 0, 2, 0}
    };
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 2, 0},
        {MULIB_TYPEINFER_EXPR_FIRST, 2, 0, 0},
        {MULIB_TYPEINFER_EXPR_IF, 2, 3, 3},
        {MULIB_TYPEINFER_EXPR_IF, 1, 1, 2}
    };
    const mulib_typeinfer_hm_limits_t shallow = {0, 1};
    const mulib_typeinfer_hm_limits_t invalid_depth = {0, 257};
    const mulib_typeinfer_hm_limits_t work = {12, 0};
    const mulib_typeinfer_hm_limits_t dag_work = {1000, 0};
    mulib_typeinfer_expr_t dag[32] = {{MULIB_TYPEINFER_EXPR_UNIT, 0, 0, 0}};
    mulib_typeinfer_types_t types = {0};
    const size_t unit = intern(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    for (size_t i = 1; i < COUNT(dag); ++i) {
        dag[i].kind = MULIB_TYPEINFER_EXPR_PAIR;
        dag[i].a = dag[i].b = i;
    }
    fails(&types, NULL, 0, NULL, MULIB_TYPEINFER_INVALID);
    fails(&types, invalid, COUNT(invalid), NULL, MULIB_TYPEINFER_INVALID);
    fails(&types, occurs, COUNT(occurs), NULL, MULIB_TYPEINFER_OCCURS);
    fails(&types, nodes, 4, NULL, MULIB_TYPEINFER_MISMATCH);
    fails(&types, nodes, 5, NULL, MULIB_TYPEINFER_MISMATCH);
    fails(&types, nodes, 6, NULL, MULIB_TYPEINFER_MISMATCH);
    fails(&types, nodes, 3, &shallow, MULIB_TYPEINFER_LIMIT);
    fails(&types, nodes, 3, &invalid_depth, MULIB_TYPEINFER_INVALID);
    fails(&types, dag, COUNT(dag), &dag_work, MULIB_TYPEINFER_LIMIT);
    /* Exhaust the budget while interning the result's components. */
    fails(&types, nodes, 3, &work, MULIB_TYPEINFER_LIMIT);
    assert(mulib_typeinfer_type_get(&types, unit)->kind == MULIB_TYPEINFER_UNIT);
    assert(!mulib_typeinfer_type_get(&types, unit + 1));
    assert(infer(&types, nodes, 3) == 4);
    mulib_typeinfer_types_free(&types);
}

static void allocation_failure(void)
{
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 2, 0}
    };
    mulib_typeinfer_types_t types = {0};
    fail_allocation = 1;
    fails(&types, nodes, COUNT(nodes), NULL, MULIB_TYPEINFER_OOM);
    fail_allocation = 0;
    const size_t unit = intern(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    while (types.count + 1 < types.capacity)
        intern(&types, MULIB_TYPEINFER_VAR, types.count, 0);
    /* Leave room for only the first result component, then fail arena growth. */
    blocked_allocation = types.nodes;
    fails(&types, nodes, COUNT(nodes), NULL, MULIB_TYPEINFER_OOM);
    blocked_allocation = NULL;
    assert(mulib_typeinfer_type_get(&types, unit)->kind == MULIB_TYPEINFER_UNIT);
    const size_t next = types.count + 1;
    assert(!mulib_typeinfer_type_get(&types, next));
    assert(infer(&types, nodes, COUNT(nodes)) == next + 2);
    mulib_typeinfer_types_free(&types);
}

int main(void)
{
    let_polymorphism();
    capture_and_principal_type();
    scope_and_projections();
    annotations();
    shared_annotation_type();
    failures_and_limits();
    allocation_failure();
    return 0;
}
