/**
 * @file mulib-typeinfer-hm.h
 * @brief Bounded rank-1 Hindley–Milner inference for closed expressions.
 * Define MULIB_IMPL_TYPEINFER_HM in one translation unit for the implementation.
 */
#ifndef MULIB_TYPEINFER_HM_H
#define MULIB_TYPEINFER_HM_H

#include "mulib-typeinfer-core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Optional limits; a zero member selects that member's default. */
typedef struct mulib_typeinfer_hm_limits_t {
    size_t max_work;  /**< Work units; defaults to 1000000. */
    size_t max_depth; /**< Recursive walk depth; defaults to 128, at most 256. */
} mulib_typeinfer_hm_limits_t;

/**
 * Infer a closed expression, interning its principal type in the supplied arena.
 * Output VAR symbols, numbered from zero in left-to-right traversal order, are
 * implicitly universally quantified. Annotation VAR symbols are local to each
 * annotation and act as flexible variables in its monotype.
 *
 * The expression array and limits are borrowed. A NULL limits pointer selects
 * both defaults. Output must not alias input storage. On failure, *out and the
 * arena count are unchanged; arena capacity and node addresses may change.
 */
mulib_typeinfer_status_t mulib_typeinfer_hm_infer(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root,
    const mulib_typeinfer_hm_limits_t *limits, mulib_typeinfer_type_id_t *out);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_TYPEINFER_HM_H */

#if defined(MULIB_IMPL_TYPEINFER_HM) && !defined(MULIB_TYPEINFER_HM_IMPLEMENTED)
#define MULIB_TYPEINFER_HM_IMPLEMENTED

#include <stdint.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mulib_typeinfer_hm_node_ {
    mulib_typeinfer_type_kind_t kind;
    size_t left, right;
    size_t link, level;
    size_t mark, memo; /* Per-walk stamp and cached ID. */
} mulib_typeinfer_hm_node_;

typedef struct mulib_typeinfer_hm_scope_ {
    const struct mulib_typeinfer_hm_scope_ *outer;
    size_t name, type;
    size_t level; /* SIZE_MAX for a monomorphic lambda binding. */
} mulib_typeinfer_hm_scope_;

typedef struct mulib_typeinfer_hm_state_ {
    mulib_typeinfer_types_t *types;
    const mulib_typeinfer_expr_t *exprs;
    size_t expr_count;
    mulib_typeinfer_hm_node_ *nodes;
    size_t count, capacity;
    size_t work, max_depth, next_symbol;
    mulib_typeinfer_status_t status;
} mulib_typeinfer_hm_state_;

static int mulib_typeinfer_hm_spend_(mulib_typeinfer_hm_state_ *s, size_t work)
{
    if (s->status != MULIB_TYPEINFER_OK) return 0;
    if (work > s->work) {
        s->status = MULIB_TYPEINFER_LIMIT;
        return 0;
    }
    s->work -= work;
    return 1;
}

static int mulib_typeinfer_hm_visit_(mulib_typeinfer_hm_state_ *s, size_t depth)
{
    if (!mulib_typeinfer_hm_spend_(s, 1)) return 0;
    if (depth <= s->max_depth) return 1;
    s->status = MULIB_TYPEINFER_LIMIT;
    return 0;
}

static size_t mulib_typeinfer_hm_new_(mulib_typeinfer_hm_state_ *s,
                                     mulib_typeinfer_type_kind_t kind,
                                     size_t left, size_t right, size_t level)
{
    if (!mulib_typeinfer_hm_spend_(s, 1)) return 0;
    if (s->count == s->capacity) {
        const size_t max = SIZE_MAX / sizeof(*s->nodes);
        size_t capacity = s->capacity > max / 2 ? max : s->capacity * 2;
        mulib_typeinfer_hm_node_ *nodes;
        if (s->capacity == max) {
            s->status = MULIB_TYPEINFER_LIMIT;
            return 0;
        }
        if (!capacity) capacity = 1;
        nodes = (mulib_typeinfer_hm_node_ *)realloc(s->nodes, capacity * sizeof(*nodes));
        if (!nodes) {
            s->status = MULIB_TYPEINFER_OOM;
            return 0;
        }
        s->nodes = nodes;
        s->capacity = capacity;
    }
    {
        mulib_typeinfer_hm_node_ node = {kind, left, right, 0, level, 0, 0};
        s->nodes[s->count++] = node;
    }
    return s->count;
}

static size_t mulib_typeinfer_hm_var_(mulib_typeinfer_hm_state_ *s, size_t level)
{
    return mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_VAR, 0, 0, level);
}

static int mulib_typeinfer_hm_binary_(mulib_typeinfer_type_kind_t kind)
{
    return kind == MULIB_TYPEINFER_ARROW || kind == MULIB_TYPEINFER_PRODUCT;
}

/* Find a representative, shortening links as we go. */
static size_t mulib_typeinfer_hm_find_(mulib_typeinfer_hm_state_ *s, size_t id)
{
    size_t parent;
    while ((parent = s->nodes[id - 1].link) != 0) {
        size_t grandparent;
        if (!mulib_typeinfer_hm_spend_(s, 1)) return 0;
        grandparent = s->nodes[parent - 1].link;
        if (grandparent) s->nodes[id - 1].link = grandparent;
        id = s->nodes[id - 1].link;
    }
    return id;
}

/* Check for cycles and lower any free variables newly reachable at this level. */
static int mulib_typeinfer_hm_lower_(mulib_typeinfer_hm_state_ *s, size_t id,
                                    size_t var, size_t level, size_t mark,
                                    size_t depth)
{
    mulib_typeinfer_hm_node_ *node;
    if (!mulib_typeinfer_hm_visit_(s, depth)) return 0;
    id = mulib_typeinfer_hm_find_(s, id);
    if (!id) return 0;
    if (id == var) {
        s->status = MULIB_TYPEINFER_OCCURS;
        return 0;
    }
    node = &s->nodes[id - 1];
    if (node->mark == mark) return 1;
    node->mark = mark;
    if (node->kind == MULIB_TYPEINFER_VAR && level < node->level) node->level = level;
    if (!mulib_typeinfer_hm_binary_(node->kind)) return 1;
    return mulib_typeinfer_hm_lower_(s, node->left, var, level, mark, depth + 1) &&
           mulib_typeinfer_hm_lower_(s, node->right, var, level, mark, depth + 1);
}

static int mulib_typeinfer_hm_unify_(mulib_typeinfer_hm_state_ *s, size_t left,
                                    size_t right, size_t depth)
{
    mulib_typeinfer_hm_node_ *a, *b;
    if (!mulib_typeinfer_hm_visit_(s, depth)) return 0;
    left = mulib_typeinfer_hm_find_(s, left);
    right = mulib_typeinfer_hm_find_(s, right);
    if (!left || !right) return 0;
    if (left == right) return 1;
    a = &s->nodes[left - 1];
    b = &s->nodes[right - 1];
    if (a->kind == MULIB_TYPEINFER_VAR || b->kind == MULIB_TYPEINFER_VAR) {
        if (a->kind != MULIB_TYPEINFER_VAR) {
            size_t swap = left;
            left = right;
            right = swap;
            a = b;
        }
        /* Remaining work decreases strictly between memoized walks. */
        if (!mulib_typeinfer_hm_lower_(s, right, left, a->level, s->work, depth))
            return 0;
        a->link = right;
        return 1;
    }
    if (a->kind != b->kind) {
        s->status = MULIB_TYPEINFER_MISMATCH;
        return 0;
    }
    if (mulib_typeinfer_hm_binary_(a->kind)) {
        if (!mulib_typeinfer_hm_unify_(s, a->left, b->left, depth + 1) ||
            !mulib_typeinfer_hm_unify_(s, a->right, b->right, depth + 1))
            return 0;
    }
    /* Equal representatives can be shared, including repeated DAG children. */
    a->link = right;
    return 1;
}

/* Levels lowered during unification track variables reachable from the outer
 * scope. A let scheme quantifies only variables deeper than its binding level. */
static size_t mulib_typeinfer_hm_instance_(mulib_typeinfer_hm_state_ *s, size_t id,
                                          size_t boundary, size_t level,
                                          size_t mark, size_t depth)
{
    mulib_typeinfer_hm_node_ node;
    size_t left, right, result;
    if (!mulib_typeinfer_hm_visit_(s, depth)) return 0;
    id = mulib_typeinfer_hm_find_(s, id);
    if (!id) return 0;
    node = s->nodes[id - 1];
    if (node.mark == mark) return node.memo;
    result = id;
    if (node.kind == MULIB_TYPEINFER_VAR && node.level > boundary) {
        result = mulib_typeinfer_hm_var_(s, level);
    } else if (mulib_typeinfer_hm_binary_(node.kind)) {
        left = mulib_typeinfer_hm_instance_(s, node.left, boundary, level, mark, depth + 1);
        if (!left) return 0;
        right = mulib_typeinfer_hm_instance_(s, node.right, boundary, level, mark, depth + 1);
        if (!right) return 0;
        if (left != node.left || right != node.right)
            result = mulib_typeinfer_hm_new_(s, node.kind, left, right, 0);
    }
    s->nodes[id - 1].mark = mark;
    s->nodes[id - 1].memo = result;
    return result;
}

/* Interned source IDs serve as keys, including repeated annotation variables. */
static size_t mulib_typeinfer_hm_annotation_(mulib_typeinfer_hm_state_ *s,
                                            mulib_typeinfer_type_id_t id,
                                            size_t level, size_t start, size_t depth)
{
    const mulib_typeinfer_type_t *node;
    size_t left = 0, right = 0, result;
    if (!mulib_typeinfer_hm_visit_(s, depth)) return 0;
    for (size_t i = start; i < s->count; ++i) {
        if (!mulib_typeinfer_hm_spend_(s, 1)) return 0;
        if (s->nodes[i].memo == id) return i + 1;
    }
    node = mulib_typeinfer_type_get(s->types, id);
    if (!node) {
        s->status = MULIB_TYPEINFER_INVALID;
        return 0;
    }
    switch (node->kind) {
    case MULIB_TYPEINFER_ARROW:
    case MULIB_TYPEINFER_PRODUCT:
        left = mulib_typeinfer_hm_annotation_(s, node->a, level, start, depth + 1);
        if (!left) return 0;
        right = mulib_typeinfer_hm_annotation_(s, node->b, level, start, depth + 1);
        if (!right) return 0;
        break;
    case MULIB_TYPEINFER_VAR:
    case MULIB_TYPEINFER_UNIT:
    case MULIB_TYPEINFER_BOOL:
    case MULIB_TYPEINFER_INT:
        break;
    default:
        s->status = MULIB_TYPEINFER_INVALID;
        return 0;
    }
    result = mulib_typeinfer_hm_new_(s, node->kind, left, right, level);
    if (result) s->nodes[result - 1].memo = id;
    return result;
}

static size_t mulib_typeinfer_hm_expr_(mulib_typeinfer_hm_state_ *s,
                                      const mulib_typeinfer_hm_scope_ *scope,
                                      mulib_typeinfer_expr_id_t id,
                                      size_t level, size_t depth)
{
    const mulib_typeinfer_expr_t *expr;
    size_t a, b, target;
    if (!mulib_typeinfer_hm_visit_(s, depth)) return 0;
    expr = mulib_typeinfer_expr_get(s->exprs, s->expr_count, id);
    if (!expr) {
        s->status = MULIB_TYPEINFER_INVALID;
        return 0;
    }
    switch (expr->kind) {
    case MULIB_TYPEINFER_EXPR_UNIT:
        return mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_UNIT, 0, 0, 0);
    case MULIB_TYPEINFER_EXPR_BOOL:
        return mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_BOOL, 0, 0, 0);
    case MULIB_TYPEINFER_EXPR_INT:
        return mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_INT, 0, 0, 0);
    case MULIB_TYPEINFER_EXPR_VAR:
        for (; scope; scope = scope->outer) {
            if (!mulib_typeinfer_hm_spend_(s, 1)) return 0;
            if (scope->name == expr->a) {
                if (scope->level == SIZE_MAX) return scope->type;
                return mulib_typeinfer_hm_instance_(s, scope->type, scope->level,
                                                    level, s->work, 1);
            }
        }
        s->status = MULIB_TYPEINFER_UNBOUND;
        return 0;
    case MULIB_TYPEINFER_EXPR_LAMBDA: {
        mulib_typeinfer_hm_scope_ binding = {scope, expr->a, 0, SIZE_MAX};
        if (expr->c) {
            a = mulib_typeinfer_hm_annotation_(s, expr->c, level, s->count, 1);
        } else {
            a = mulib_typeinfer_hm_var_(s, level);
        }
        if (!a) return 0;
        binding.type = a;
        b = mulib_typeinfer_hm_expr_(s, &binding, expr->b, level, depth + 1);
        if (!b) return 0;
        return mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_ARROW, a, b, 0);
    }
    case MULIB_TYPEINFER_EXPR_LET: {
        mulib_typeinfer_hm_scope_ binding = {scope, expr->a, 0, level};
        binding.type = mulib_typeinfer_hm_expr_(s, scope, expr->b, level + 1, depth + 1);
        if (!binding.type) return 0;
        return mulib_typeinfer_hm_expr_(s, &binding, expr->c, level, depth + 1);
    }
    case MULIB_TYPEINFER_EXPR_APPLY:
    case MULIB_TYPEINFER_EXPR_PAIR:
        a = mulib_typeinfer_hm_expr_(s, scope, expr->a, level, depth + 1);
        if (!a) return 0;
        b = mulib_typeinfer_hm_expr_(s, scope, expr->b, level, depth + 1);
        if (!b) return 0;
        if (expr->kind == MULIB_TYPEINFER_EXPR_PAIR)
            return mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_PRODUCT, a, b, 0);
        target = mulib_typeinfer_hm_var_(s, level);
        if (!target) return 0;
        b = mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_ARROW, b, target, 0);
        if (!b || !mulib_typeinfer_hm_unify_(s, a, b, 1)) return 0;
        return target;
    case MULIB_TYPEINFER_EXPR_IF:
        a = mulib_typeinfer_hm_expr_(s, scope, expr->a, level, depth + 1);
        if (!a) return 0;
        b = mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_BOOL, 0, 0, 0);
        if (!b || !mulib_typeinfer_hm_unify_(s, a, b, 1)) return 0;
        a = mulib_typeinfer_hm_expr_(s, scope, expr->b, level, depth + 1);
        if (!a) return 0;
        b = mulib_typeinfer_hm_expr_(s, scope, expr->c, level, depth + 1);
        if (!b || !mulib_typeinfer_hm_unify_(s, a, b, 1)) return 0;
        return a;
    case MULIB_TYPEINFER_EXPR_FIRST:
    case MULIB_TYPEINFER_EXPR_SECOND: {
        size_t pair = mulib_typeinfer_hm_expr_(s, scope, expr->a, level, depth + 1);
        if (!pair) return 0;
        a = mulib_typeinfer_hm_var_(s, level);
        b = mulib_typeinfer_hm_var_(s, level);
        if (!a || !b) return 0;
        target = mulib_typeinfer_hm_new_(s, MULIB_TYPEINFER_PRODUCT, a, b, 0);
        if (!target || !mulib_typeinfer_hm_unify_(s, pair, target, 1)) return 0;
        return expr->kind == MULIB_TYPEINFER_EXPR_FIRST ? a : b;
    }
    case MULIB_TYPEINFER_EXPR_ANNOT:
        a = mulib_typeinfer_hm_expr_(s, scope, expr->a, level, depth + 1);
        if (!a) return 0;
        b = mulib_typeinfer_hm_annotation_(s, expr->b, level, s->count, 1);
        if (!b || !mulib_typeinfer_hm_unify_(s, a, b, 1)) return 0;
        return a;
    default:
        s->status = MULIB_TYPEINFER_INVALID;
        return 0;
    }
}

static mulib_typeinfer_type_id_t mulib_typeinfer_hm_export_(
    mulib_typeinfer_hm_state_ *s, size_t id, size_t mark, size_t depth)
{
    mulib_typeinfer_hm_node_ *node;
    mulib_typeinfer_type_id_t result;
    size_t left = 0, right = 0;
    if (!mulib_typeinfer_hm_visit_(s, depth)) return 0;
    id = mulib_typeinfer_hm_find_(s, id);
    if (!id) return 0;
    node = &s->nodes[id - 1];
    if (node->mark == mark) return node->memo;
    if (node->kind == MULIB_TYPEINFER_VAR) {
        left = s->next_symbol++;
    } else if (mulib_typeinfer_hm_binary_(node->kind)) {
        left = mulib_typeinfer_hm_export_(s, node->left, mark, depth + 1);
        if (!left) return 0;
        right = mulib_typeinfer_hm_export_(s, node->right, mark, depth + 1);
        if (!right) return 0;
    }
    /* Account for the shared arena's linear interning lookup. */
    if (!mulib_typeinfer_hm_spend_(s, s->types->count)) return 0;
    s->status = mulib_typeinfer_type_make(s->types, node->kind, left, right, &result);
    if (s->status != MULIB_TYPEINFER_OK) return 0;
    node->mark = mark;
    node->memo = result;
    return result;
}

mulib_typeinfer_status_t mulib_typeinfer_hm_infer(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root,
    const mulib_typeinfer_hm_limits_t *limits, mulib_typeinfer_type_id_t *out)
{
    mulib_typeinfer_hm_state_ state = {types, nodes, count, NULL, 0, 0,
                                      1000000, 128, 0, MULIB_TYPEINFER_OK};
    size_t initial_count, type, result = 0;
    if (!types || !out || !nodes || !root || root > count ||
        count > SIZE_MAX / sizeof(*nodes) ||
        types->count > types->capacity || types->capacity > SIZE_MAX / sizeof(*types->nodes) ||
        (types->nodes == NULL) != (types->capacity == 0))
        return MULIB_TYPEINFER_INVALID;
    if (limits) {
        if (limits->max_depth > 256) return MULIB_TYPEINFER_INVALID;
        if (limits->max_depth) state.max_depth = limits->max_depth;
        if (limits->max_work) state.work = limits->max_work;
    }
    initial_count = types->count;
    type = mulib_typeinfer_hm_expr_(&state, NULL, root, 0, 1);
    if (type) result = mulib_typeinfer_hm_export_(&state, type, state.work, 1);
    free(state.nodes);
    if (state.status != MULIB_TYPEINFER_OK) {
        types->count = initial_count;
        return state.status;
    }
    *out = result;
    return MULIB_TYPEINFER_OK;
}

#ifdef __cplusplus
}
#endif
#endif /* MULIB_IMPL_TYPEINFER_HM */
