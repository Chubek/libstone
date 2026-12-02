#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

static int fail_realloc;

static void *test_realloc(void *ptr, size_t size)
{
    return fail_realloc ? NULL : realloc(ptr, size);
}

#define realloc test_realloc
#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_BIDIRECTIONAL
#include "mulib-typeinfer-bidirectional.h"
#undef realloc

#define COUNT(array) (sizeof(array) / sizeof(*(array)))

static mulib_typeinfer_type_id_t make_type(mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_kind_t kind, size_t a, size_t b)
{
    mulib_typeinfer_type_id_t result = 0;
    assert(mulib_typeinfer_type_make(types, kind, a, b, &result) == MULIB_TYPEINFER_OK);
    return result;
}

static void rules(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t unit = make_type(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t boolean = make_type(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t identity = make_type(&types, MULIB_TYPEINFER_ARROW, integer, integer);
    mulib_typeinfer_type_id_t higher = make_type(&types, MULIB_TYPEINFER_ARROW, identity, integer);
    mulib_typeinfer_type_id_t product = make_type(&types, MULIB_TYPEINFER_PRODUCT, identity, unit);
    mulib_typeinfer_type_id_t out = 0;
    const mulib_typeinfer_binding_t env[] = {{2, higher}};
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},              /* 1: x */
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 1, 0},           /* 2: fn x => x */
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 1, integer},     /* 3: fn (x: Int) => x */
        {MULIB_TYPEINFER_EXPR_ANNOT, 2, identity, 0},     /* 4: (fn x => x): Int -> Int */
        {MULIB_TYPEINFER_EXPR_INT, 42, 0, 0},            /* 5 */
        {MULIB_TYPEINFER_EXPR_APPLY, 4, 5, 0},            /* 6: application */
        {MULIB_TYPEINFER_EXPR_BOOL, 1, 0, 0},             /* 7 */
        {MULIB_TYPEINFER_EXPR_UNIT, 0, 0, 0},             /* 8 */
        {MULIB_TYPEINFER_EXPR_PAIR, 6, 8, 0},             /* 9: (Int, Unit) */
        {MULIB_TYPEINFER_EXPR_FIRST, 9, 0, 0},            /* 10 */
        {MULIB_TYPEINFER_EXPR_SECOND, 9, 0, 0},           /* 11 */
        {MULIB_TYPEINFER_EXPR_IF, 7, 6, 10},             /* 12: Int branches */
        {MULIB_TYPEINFER_EXPR_IF, 7, 2, 3},              /* 13: lambda branches */
        {MULIB_TYPEINFER_EXPR_PAIR, 2, 8, 0},            /* 14: (fn x => x, Unit) */
        {MULIB_TYPEINFER_EXPR_VAR, 2, 0, 0},             /* 15: f */
        {MULIB_TYPEINFER_EXPR_APPLY, 15, 2, 0},           /* 16: f (fn x => x) */
        {MULIB_TYPEINFER_EXPR_APPLY, 15, 5, 0},           /* 17: bad argument */
        {MULIB_TYPEINFER_EXPR_FIRST, 5, 0, 0},            /* 18: bad projection */
        {MULIB_TYPEINFER_EXPR_ANNOT, 5, boolean, 0},      /* 19: bad ascription */
        {MULIB_TYPEINFER_EXPR_IF, 7, 5, 8},              /* 20: mismatched branches */
        {MULIB_TYPEINFER_EXPR_IF, 5, 5, 5},              /* 21: bad condition */
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 2, integer},     /* 22: nested unannotated lambda */
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 1, boolean},     /* 23: parameter mismatch */
        {MULIB_TYPEINFER_EXPR_APPLY, 5, 7, 0},            /* 24: bad callee */
        {MULIB_TYPEINFER_EXPR_LET, 2, 5, 2},             /* 25: lambda in let body */
        {MULIB_TYPEINFER_EXPR_LET, 2, 2, 1},             /* 26: lambda in let initializer */
    };

    const struct {
        mulib_typeinfer_expr_id_t root;
        mulib_typeinfer_type_id_t type;
    } synthesized[] = {
        {3, identity}, {4, identity}, {6, integer}, {10, integer}, {11, unit},
        {12, integer}, {16, integer},
    };
    for (size_t i = 0; i < COUNT(synthesized); ++i) {
        assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), synthesized[i].root,
            env, COUNT(env), &out) == MULIB_TYPEINFER_OK);
        assert(out == synthesized[i].type);
    }

    const mulib_typeinfer_expr_id_t mismatches[] = {17, 18, 19, 20, 21, 24};
    for (size_t i = 0; i < COUNT(mismatches); ++i)
        assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), mismatches[i],
            env, COUNT(env), &out) == MULIB_TYPEINFER_MISMATCH);
    const mulib_typeinfer_expr_id_t needs_annotation[] = {2, 13, 14, 22, 25, 26};
    for (size_t i = 0; i < COUNT(needs_annotation); ++i)
        assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), needs_annotation[i],
            env, COUNT(env), &out) == MULIB_TYPEINFER_NEEDS_ANNOTATION);

    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 2, NULL, 0, identity)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 13, NULL, 0, identity)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 14, NULL, 0, product)
        == MULIB_TYPEINFER_OK);
    mulib_typeinfer_type_id_t nested = make_type(&types, MULIB_TYPEINFER_ARROW, integer, identity);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 22, NULL, 0, nested)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 25, NULL, 0, identity)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 23, NULL, 0, identity)
        == MULIB_TYPEINFER_MISMATCH);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 2, NULL, 0, integer)
        == MULIB_TYPEINFER_MISMATCH);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 14, NULL, 0, integer)
        == MULIB_TYPEINFER_MISMATCH);
    mulib_typeinfer_types_free(&types);
}

static void scope_and_equality(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t unit = make_type(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t pair = make_type(&types, MULIB_TYPEINFER_PRODUCT, integer, unit);
    mulib_typeinfer_type_id_t alpha = make_type(&types, MULIB_TYPEINFER_VAR, 0, 0);
    mulib_typeinfer_type_id_t beta = make_type(&types, MULIB_TYPEINFER_VAR, 1, 0);
    mulib_typeinfer_type_id_t top = make_type(&types, MULIB_TYPEINFER_TOP, 0, 0);
    mulib_typeinfer_type_id_t bottom = make_type(&types, MULIB_TYPEINFER_BOTTOM, 0, 0);
    mulib_typeinfer_type_id_t out = 0;
    const mulib_typeinfer_binding_t env[] = {{0, integer}, {0, unit}, {1, alpha}, {2, bottom}};
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_VAR, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_LET, 0, 2, 1},    /* let x = 0 in x */
        {MULIB_TYPEINFER_EXPR_PAIR, 3, 1, 0},   /* (let x = 0 in x, x) */
        {MULIB_TYPEINFER_EXPR_LET, 0, 1, 1},    /* let x = x in x */
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 2, 0, 0},
    };
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 4, env, COUNT(env), &out)
        == MULIB_TYPEINFER_OK && out == pair);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 5, env, COUNT(env), &out)
        == MULIB_TYPEINFER_OK && out == unit);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 5, NULL, 0, &out)
        == MULIB_TYPEINFER_UNBOUND && out == unit);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 6, env, COUNT(env), alpha)
        == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 6, env, COUNT(env), beta)
        == MULIB_TYPEINFER_MISMATCH);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 2, NULL, 0, top)
        == MULIB_TYPEINFER_MISMATCH);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 7, env, COUNT(env), unit)
        == MULIB_TYPEINFER_MISMATCH);
    mulib_typeinfer_types_free(&types);
}

static void invalid_and_rollback(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t unit = make_type(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t out = unit;
    size_t count = types.count;
    const mulib_typeinfer_binding_t bad_env[] = {{0, 0}, {0, unit}};
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 2, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 4, 0},                      /* self-reference */
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, SIZE_MAX, 0},               /* invalid type ID */
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 1, SIZE_MAX},              /* invalid parameter */
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, 0, 0},                      /* absent ascription */
        {MULIB_TYPEINFER_EXPR_ANNOT, 1, count + 1, 0},              /* ID not present at entry */
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 8, 0},                      /* first child interns that ID */
        {MULIB_TYPEINFER_EXPR_LAMBDA, 1, 1, count + 1},             /* similar for parameters */
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 10, 0},
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_IF, 12, 1, 1},
    };
    assert(mulib_typeinfer_bidirectional_synth(&types, NULL, 0, 0, NULL, 0, &out)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 1, NULL, 1, &out)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 1,
        bad_env, COUNT(bad_env), &out) == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 1, NULL, 0, NULL)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 1, NULL, 0, 0)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 1, NULL, 0, SIZE_MAX)
        == MULIB_TYPEINFER_INVALID);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 3, NULL, 0, &out)
        == MULIB_TYPEINFER_UNBOUND && types.count == count && out == unit);
    for (size_t root = 4; root <= 11; ++root) {
        assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), root, NULL, 0, &out)
            == MULIB_TYPEINFER_INVALID && types.count == count && out == unit);
    }
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 13, NULL, 0, unit)
        == MULIB_TYPEINFER_MISMATCH && types.count == count);
    assert(mulib_typeinfer_type_get(&types, unit)->kind == MULIB_TYPEINFER_UNIT);
    mulib_typeinfer_types_free(&types);
}

static void bounds(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t out = integer;
    mulib_typeinfer_expr_t nodes[MULIB_TYPEINFER_BIDIRECTIONAL_MAX_DEPTH + 1] = {
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
    };
    for (size_t i = 1; i < COUNT(nodes); ++i) {
        const mulib_typeinfer_expr_t annot = {MULIB_TYPEINFER_EXPR_ANNOT, i, integer, 0};
        nodes[i] = annot;
    }
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes),
        MULIB_TYPEINFER_BIDIRECTIONAL_MAX_DEPTH, NULL, 0, &out) == MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), COUNT(nodes),
        NULL, 0, &out) == MULIB_TYPEINFER_LIMIT);

    /* A 20-level DAG expands to over a million visits without a work bound. */
    const size_t levels = 20;
    for (size_t i = 1; i <= levels; ++i) {
        const mulib_typeinfer_expr_t pair = {MULIB_TYPEINFER_EXPR_PAIR, i, i, 0};
        nodes[i] = pair;
    }
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), levels + 1,
        NULL, 0, &out) == MULIB_TYPEINFER_LIMIT && out == integer && types.count == 1);
    mulib_typeinfer_types_free(&types);
}

static void allocation_failure(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t unit = make_type(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t out = unit;
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 1, 1, 0},
    };
    while (types.count + 1 < types.capacity)
        (void)make_type(&types, MULIB_TYPEINFER_VAR, types.count, 0);
    size_t count = types.count;
    fail_realloc = 1;
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 2, NULL, 0, &out)
        == MULIB_TYPEINFER_OOM && types.count == count && out == unit);
    fail_realloc = 0;
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 2, NULL, 0, &out)
        == MULIB_TYPEINFER_OK);
    const mulib_typeinfer_type_t *pair = mulib_typeinfer_type_get(&types, out);
    assert(pair && pair->kind == MULIB_TYPEINFER_PRODUCT && pair->a == pair->b);
    assert(mulib_typeinfer_type_get(&types, pair->a)->kind == MULIB_TYPEINFER_INT);
    mulib_typeinfer_types_free(&types);
}

static void check_during_growth(void)
{
    mulib_typeinfer_types_t types = {NULL, 0, 0};
    mulib_typeinfer_type_id_t integer = make_type(&types, MULIB_TYPEINFER_INT, 0, 0);
    mulib_typeinfer_type_id_t unit = make_type(&types, MULIB_TYPEINFER_UNIT, 0, 0);
    mulib_typeinfer_type_id_t pair = make_type(&types, MULIB_TYPEINFER_PRODUCT, integer, integer);
    mulib_typeinfer_type_id_t arrow = make_type(&types, MULIB_TYPEINFER_ARROW, integer, unit);
    mulib_typeinfer_type_id_t out = 0;
    const mulib_typeinfer_binding_t env[] = {{1, arrow}};
    const mulib_typeinfer_expr_t nodes[] = {
        {MULIB_TYPEINFER_EXPR_BOOL, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_INT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_IF, 1, 2, 2},
        {MULIB_TYPEINFER_EXPR_UNIT, 0, 0, 0},
        {MULIB_TYPEINFER_EXPR_PAIR, 3, 4, 0},
        {MULIB_TYPEINFER_EXPR_VAR, 1, 0, 0},
        {MULIB_TYPEINFER_EXPR_APPLY, 6, 3, 0},
    };
    while (types.count < types.capacity)
        (void)make_type(&types, MULIB_TYPEINFER_VAR, types.count, 0);
    size_t count = types.count;

    /* Interning the condition type during the first component check grows the arena. */
    assert(mulib_typeinfer_bidirectional_check(&types, nodes, COUNT(nodes), 5, NULL, 0, pair)
        == MULIB_TYPEINFER_MISMATCH && types.count == count && types.capacity > count);

    /* Repeat with a callee whose result type must survive argument checking. */
    while (types.count < types.capacity)
        (void)make_type(&types, MULIB_TYPEINFER_VAR, types.count, 0);
    count = types.count;
    assert(mulib_typeinfer_bidirectional_synth(&types, nodes, COUNT(nodes), 7, env, COUNT(env), &out)
        == MULIB_TYPEINFER_OK && types.count == count + 1 && out == unit);
    mulib_typeinfer_types_free(&types);
}

int main(void)
{
    rules();
    scope_and_equality();
    invalid_and_rollback();
    bounds();
    allocation_failure();
    check_during_growth();
    return 0;
}
