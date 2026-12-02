#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#define MULIB_IMPL_TYPEINFER_CORE
#include "mulib-typeinfer-core.h"

static size_t alloc_budget = SIZE_MAX;

static void *inhabit_test_realloc(void *ptr, size_t size)
{
    if (!alloc_budget)
        return NULL;
    if (alloc_budget != SIZE_MAX)
        --alloc_budget;
    return realloc(ptr, size);
}

#define realloc inhabit_test_realloc
#define MULIB_IMPL_TYPEINFER_INHABIT
#include "mulib-typeinfer-inhabit.h"
#undef realloc

static mulib_typeinfer_type_id_t make(mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_kind_t kind, size_t a, size_t b)
{
    mulib_typeinfer_type_id_t type;
    assert(mulib_typeinfer_type_make(types, kind, a, b, &type) == MULIB_TYPEINFER_OK);
    return type;
}

static const mulib_typeinfer_expr_t *expr(const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t id, mulib_typeinfer_expr_kind_t kind)
{
    const mulib_typeinfer_expr_t *node = mulib_typeinfer_expr_get(nodes, count, id);
    assert(node && node->kind == kind);
    return node;
}

static void literals_and_errors(mulib_typeinfer_types_t *types)
{
    const mulib_typeinfer_type_id_t goals[] = {
        make(types, MULIB_TYPEINFER_UNIT, 0, 0),
        make(types, MULIB_TYPEINFER_BOOL, 0, 0),
        make(types, MULIB_TYPEINFER_INT, 0, 0)
    };
    const mulib_typeinfer_expr_kind_t kinds[] = {
        MULIB_TYPEINFER_EXPR_UNIT, MULIB_TYPEINFER_EXPR_BOOL, MULIB_TYPEINFER_EXPR_INT
    };
    mulib_typeinfer_expr_t sentinel;
    mulib_typeinfer_expr_t *nodes = &sentinel;
    size_t count = 42;
    mulib_typeinfer_binding_t bad_context[] = {{0, 0}, {0, goals[0]}};

    assert(mulib_typeinfer_inhabit(types, 0, NULL, 0, 2, 100, &nodes, &count)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_inhabit(types, goals[0], NULL, 1, 2, 100, &nodes, &count)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_inhabit(types, goals[0], bad_context, 2, 2, 100, &nodes, &count)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_inhabit(types, goals[0], NULL, 0, 0, 100, &nodes, &count)
        == MULIB_TYPEINFER_LIMIT);
    assert(mulib_typeinfer_inhabit(types, goals[0], NULL, 0, 1, 1, &nodes, &count)
        == MULIB_TYPEINFER_LIMIT);
    assert(nodes == &sentinel && count == 42);
    for (size_t i = 0; i < sizeof(goals) / sizeof(*goals); ++i) {
        assert(mulib_typeinfer_inhabit(types, goals[i], NULL, 0, 1, 2, &nodes, &count)
            == MULIB_TYPEINFER_OK);
        assert(count == 1);
        const mulib_typeinfer_expr_t *literal = expr(nodes, count, count, kinds[i]);
        assert(!literal->a && !literal->b && !literal->c);
        free(nodes);
    }
}

static void introductions_and_eliminations(mulib_typeinfer_types_t *types)
{
    const mulib_typeinfer_type_id_t unit = make(types, MULIB_TYPEINFER_UNIT, 0, 0);
    const mulib_typeinfer_type_id_t a = make(types, MULIB_TYPEINFER_VAR, 0, 0);
    const mulib_typeinfer_type_id_t b = make(types, MULIB_TYPEINFER_VAR, SIZE_MAX, 0);
    const mulib_typeinfer_type_id_t goal = make(types, MULIB_TYPEINFER_PRODUCT, a, b);
    const mulib_typeinfer_type_id_t fn = make(types, MULIB_TYPEINFER_ARROW, unit, a);
    const mulib_typeinfer_type_id_t input = make(types, MULIB_TYPEINFER_PRODUCT, fn, b);
    const mulib_typeinfer_type_id_t a_to_b = make(types, MULIB_TYPEINFER_ARROW, a, b);
    const mulib_typeinfer_type_id_t lambda_goal = make(types, MULIB_TYPEINFER_ARROW,
                                                        a, a_to_b);
    const mulib_typeinfer_binding_t pair_context[] = {{SIZE_MAX, input}};
    const mulib_typeinfer_binding_t fn_context[] = {{0, a_to_b}, {SIZE_MAX, unit}};
    mulib_typeinfer_expr_t *nodes = NULL;
    size_t count = 0;

    assert(mulib_typeinfer_inhabit(types, goal, pair_context, 1, 3, 500, &nodes, &count)
        == MULIB_TYPEINFER_LIMIT);
    assert(!nodes && !count);
    assert(mulib_typeinfer_inhabit(types, goal, pair_context, 1, 4, 500, &nodes, &count)
        == MULIB_TYPEINFER_OK);
    assert(count == 7);
    const mulib_typeinfer_expr_t *pair = expr(nodes, count, count, MULIB_TYPEINFER_EXPR_PAIR);
    const mulib_typeinfer_expr_t *apply = expr(nodes, count, pair->a, MULIB_TYPEINFER_EXPR_APPLY);
    const mulib_typeinfer_expr_t *first = expr(nodes, count, apply->a, MULIB_TYPEINFER_EXPR_FIRST);
    const mulib_typeinfer_expr_t *second = expr(nodes, count, pair->b, MULIB_TYPEINFER_EXPR_SECOND);
    assert(expr(nodes, count, first->a, MULIB_TYPEINFER_EXPR_VAR)->a == SIZE_MAX);
    assert(expr(nodes, count, second->a, MULIB_TYPEINFER_EXPR_VAR)->a == SIZE_MAX);
    expr(nodes, count, apply->b, MULIB_TYPEINFER_EXPR_UNIT);
    mulib_typeinfer_expr_t *again = NULL;
    size_t again_count = 0;
    assert(mulib_typeinfer_inhabit(types, goal, pair_context, 1, 4, 500, &again, &again_count)
        == MULIB_TYPEINFER_OK);
    assert(again_count == count && again != nodes);
    for (size_t i = 0; i < count; ++i)
        assert(again[i].kind == nodes[i].kind && again[i].a == nodes[i].a &&
               again[i].b == nodes[i].b && again[i].c == nodes[i].c);
    free(again);
    free(nodes);

    assert(mulib_typeinfer_inhabit(types, lambda_goal, fn_context, 2, 4, 500, &nodes, &count)
        == MULIB_TYPEINFER_OK);
    assert(count == 5);
    const mulib_typeinfer_expr_t *outer = expr(nodes, count, count, MULIB_TYPEINFER_EXPR_LAMBDA);
    const mulib_typeinfer_expr_t *inner = expr(nodes, count, outer->b, MULIB_TYPEINFER_EXPR_LAMBDA);
    assert(outer->a == 1 && inner->a == 2 && outer->c == a && inner->c == a);
    apply = expr(nodes, count, inner->b, MULIB_TYPEINFER_EXPR_APPLY);
    assert(expr(nodes, count, apply->a, MULIB_TYPEINFER_EXPR_VAR)->a == 0);
    assert(expr(nodes, count, apply->b, MULIB_TYPEINFER_EXPR_VAR)->a == inner->a);
    free(nodes);
}

static void cycles_and_backtracking(mulib_typeinfer_types_t *types)
{
    const mulib_typeinfer_type_id_t a = make(types, MULIB_TYPEINFER_TOP, 0, 0);
    const mulib_typeinfer_type_id_t b = make(types, MULIB_TYPEINFER_BOTTOM, 0, 0);
    const mulib_typeinfer_type_id_t loop = make(types, MULIB_TYPEINFER_ARROW, a, a);
    const mulib_typeinfer_type_id_t blocked = make(types, MULIB_TYPEINFER_ARROW, b, a);
    const mulib_typeinfer_type_id_t higher = make(types, MULIB_TYPEINFER_ARROW, loop, a);
    const mulib_typeinfer_type_id_t product = make(types, MULIB_TYPEINFER_PRODUCT, blocked, a);
    mulib_typeinfer_binding_t context[] = {{7, a}, {7, loop}, {8, product}};
    mulib_typeinfer_expr_t *nodes = NULL;
    size_t count = 0;

    assert(mulib_typeinfer_inhabit(types, a, NULL, 0, 8, 500, &nodes, &count)
        == MULIB_TYPEINFER_NO_SOLUTION);
    assert(mulib_typeinfer_inhabit(types, a, context, 2, 8, 500, &nodes, &count)
        == MULIB_TYPEINFER_NO_SOLUTION);
    assert(!nodes && !count);
    /* A failed first projection+application leaves no stray nodes. */
    assert(mulib_typeinfer_inhabit(types, a, context, 3, 8, 500, &nodes, &count)
        == MULIB_TYPEINFER_OK);
    assert(count == 2);
    assert(expr(nodes, count, count, MULIB_TYPEINFER_EXPR_SECOND)->a == 1);
    assert(expr(nodes, count, 1, MULIB_TYPEINFER_EXPR_VAR)->a == 8);
    free(nodes);

    /* A depth cutoff on the first projection does not hide the second. */
    assert(mulib_typeinfer_inhabit(types, a, context, 3, 2, 500, &nodes, &count)
        == MULIB_TYPEINFER_OK);
    assert(count == 2);
    assert(expr(nodes, count, count, MULIB_TYPEINFER_EXPR_SECOND)->a == 1);
    free(nodes);

    /* Revisiting A after adding a new local assumption is not cyclic. */
    context[0].type = higher;
    assert(mulib_typeinfer_inhabit(types, a, context, 1, 8, 500, &nodes, &count)
        == MULIB_TYPEINFER_OK);
    const mulib_typeinfer_expr_t *apply = expr(nodes, count, count, MULIB_TYPEINFER_EXPR_APPLY);
    const mulib_typeinfer_expr_t *lambda = expr(nodes, count, apply->b, MULIB_TYPEINFER_EXPR_LAMBDA);
    assert(lambda->c == a && expr(nodes, count, lambda->b, MULIB_TYPEINFER_EXPR_VAR)->a == lambda->a);
    free(nodes);
}

static void depth_and_allocations(mulib_typeinfer_types_t *types)
{
    const mulib_typeinfer_type_id_t unit = make(types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t goal = unit;
    mulib_typeinfer_expr_t sentinel;
    mulib_typeinfer_expr_t *nodes = &sentinel;
    size_t count = 42;
    for (size_t depth = 1; depth < 128; ++depth)
        goal = make(types, MULIB_TYPEINFER_PRODUCT, unit, goal);
    alloc_budget = 0;
    assert(mulib_typeinfer_inhabit(types, goal, NULL, 0, 128, 100000, &nodes, &count)
        == MULIB_TYPEINFER_OOM);
    alloc_budget = 1;
    assert(mulib_typeinfer_inhabit(types, goal, NULL, 0, 128, 100000, &nodes, &count)
        == MULIB_TYPEINFER_OOM);
    alloc_budget = SIZE_MAX;
    assert(mulib_typeinfer_inhabit(types, goal, NULL, 0, 127, 100000, &nodes, &count)
        == MULIB_TYPEINFER_LIMIT);
    assert(nodes == &sentinel && count == 42);
    assert(mulib_typeinfer_inhabit(types, goal, NULL, 0, 128, 100000, &nodes, &count)
        == MULIB_TYPEINFER_OK);
    assert(count == 255);
    free(nodes);

    goal = make(types, MULIB_TYPEINFER_PRODUCT, unit, goal);
    nodes = &sentinel;
    count = 42;
    assert(mulib_typeinfer_inhabit(types, goal, NULL, 0, SIZE_MAX, 100000, &nodes, &count)
        == MULIB_TYPEINFER_LIMIT);
    assert(nodes == &sentinel && count == 42);
}

int main(void)
{
    mulib_typeinfer_types_t types = {0};
    literals_and_errors(&types);
    introductions_and_eliminations(&types);
    cycles_and_backtracking(&types);
    depth_and_allocations(&types);
    mulib_typeinfer_types_free(&types);
    return 0;
}
