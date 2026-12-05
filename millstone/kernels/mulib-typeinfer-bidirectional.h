/**
 * @file mulib-typeinfer-bidirectional.h
 * @brief Bounded bidirectional typing for monomorphic expressions.
 *
 * Define MULIB_IMPL_TYPEINFER_BIDIRECTIONAL in one translation unit.
 */
#ifndef MULIB_TYPEINFER_BIDIRECTIONAL_H
#define MULIB_TYPEINFER_BIDIRECTIONAL_H

#include "mulib-typeinfer-core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum number of expression visits on one path, including the root. */
#define MULIB_TYPEINFER_BIDIRECTIONAL_MAX_DEPTH 128u
/** Per-call work budget covering expression visits, lookups, and interning. */
#define MULIB_TYPEINFER_BIDIRECTIONAL_MAX_WORK 32768u

/**
 * Synthesize the type of root in a borrowed expression table and initial environment.
 *
 * Bindings are ordered outermost first; env may be NULL if env_count is zero.
 * The type arena is owned by the caller and must not overlap the borrowed inputs.
 * Success writes an interned ID to out, which must not alias any input. Failure
 * leaves out, the arena's count, and all existing IDs unchanged.
 * Returns OK, INVALID, UNBOUND, NEEDS_ANNOTATION, MISMATCH, LIMIT, or OOM.
 */
mulib_typeinfer_status_t mulib_typeinfer_bidirectional_synth(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root,
    const mulib_typeinfer_binding_t *env, size_t env_count,
    mulib_typeinfer_type_id_t *out);

/**
 * Check root against an existing type in the same arena, with the same
 * expression and environment conventions as synthesis.
 *
 * Failure leaves the arena's count and all existing IDs unchanged. Either
 * operation may reallocate the arena and invalidate pointers to its nodes.
 */
mulib_typeinfer_status_t mulib_typeinfer_bidirectional_check(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root,
    const mulib_typeinfer_binding_t *env, size_t env_count,
    mulib_typeinfer_type_id_t expected);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_TYPEINFER_BIDIRECTIONAL_H */

#if defined(MULIB_IMPL_TYPEINFER_BIDIRECTIONAL) && !defined(MULIB_TYPEINFER_BIDIRECTIONAL_IMPLEMENTED)
#define MULIB_TYPEINFER_BIDIRECTIONAL_IMPLEMENTED

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mulib_typeinfer_bidi_context {
    mulib_typeinfer_types_t *types;
    const mulib_typeinfer_expr_t *nodes;
    size_t count;
    const mulib_typeinfer_binding_t *env;
    size_t env_count;
    size_t initial_type_count;
    size_t work;
} mulib_typeinfer_bidi_context_t;

typedef struct mulib_typeinfer_bidi_scope {
    const struct mulib_typeinfer_bidi_scope *outer;
    mulib_typeinfer_binding_t binding;
} mulib_typeinfer_bidi_scope_t;

static mulib_typeinfer_status_t mulib_typeinfer_bidi_lookup(
    mulib_typeinfer_bidi_context_t *context, const mulib_typeinfer_bidi_scope_t *scope,
    size_t name, mulib_typeinfer_type_id_t *out)
{
    size_t index = context->env_count;
    for (; scope; scope = scope->outer) {
        if (!context->work)
            return MULIB_TYPEINFER_LIMIT;
        --context->work;
        if (scope->binding.name == name) {
            *out = scope->binding.type;
            return MULIB_TYPEINFER_OK;
        }
    }
    while (index) {
        if (!context->work)
            return MULIB_TYPEINFER_LIMIT;
        --context->work;
        --index;
        if (context->env[index].name == name) {
            *out = context->env[index].type;
            return MULIB_TYPEINFER_OK;
        }
    }
    return MULIB_TYPEINFER_UNBOUND;
}

static mulib_typeinfer_status_t mulib_typeinfer_bidi_make(
    mulib_typeinfer_bidi_context_t *context, mulib_typeinfer_type_kind_t kind,
    mulib_typeinfer_type_id_t a, mulib_typeinfer_type_id_t b, mulib_typeinfer_type_id_t *out)
{
    /* Charge for a full scan of the existing intern table and the request itself. */
    if (context->types->count >= context->work)
        return MULIB_TYPEINFER_LIMIT;
    context->work -= context->types->count + 1;
    return mulib_typeinfer_type_make(context->types, kind, a, b, out);
}

static mulib_typeinfer_status_t mulib_typeinfer_bidi_literal(
    mulib_typeinfer_bidi_context_t *context, mulib_typeinfer_type_kind_t kind,
    mulib_typeinfer_type_id_t expected, mulib_typeinfer_type_id_t *out)
{
    const mulib_typeinfer_type_t *type;
    if (!expected)
        return mulib_typeinfer_bidi_make(context, kind, 0, 0, out);
    type = mulib_typeinfer_type_get(context->types, expected);
    if (!type)
        return MULIB_TYPEINFER_INVALID;
    return type->kind == kind ? MULIB_TYPEINFER_OK : MULIB_TYPEINFER_MISMATCH;
}

/* A zero expected ID selects synthesis; checking does not need an output. */
static mulib_typeinfer_status_t mulib_typeinfer_bidi_visit(
    mulib_typeinfer_bidi_context_t *context, const mulib_typeinfer_bidi_scope_t *scope,
    mulib_typeinfer_expr_id_t id, size_t depth, mulib_typeinfer_type_id_t expected,
    mulib_typeinfer_type_id_t *out)
{
    const mulib_typeinfer_expr_t *expr;
    const mulib_typeinfer_type_t *type;
    mulib_typeinfer_bidi_scope_t inner;
    mulib_typeinfer_type_id_t actual, left, right;
    mulib_typeinfer_status_t status;

    if (!depth || !context->work)
        return MULIB_TYPEINFER_LIMIT;
    --depth;
    --context->work;
    expr = mulib_typeinfer_expr_get(context->nodes, context->count, id);
    if (!expr)
        return MULIB_TYPEINFER_INVALID;

    switch (expr->kind) {
    case MULIB_TYPEINFER_EXPR_UNIT:
        return mulib_typeinfer_bidi_literal(context, MULIB_TYPEINFER_UNIT, expected, out);
    case MULIB_TYPEINFER_EXPR_BOOL:
        return mulib_typeinfer_bidi_literal(context, MULIB_TYPEINFER_BOOL, expected, out);
    case MULIB_TYPEINFER_EXPR_INT:
        return mulib_typeinfer_bidi_literal(context, MULIB_TYPEINFER_INT, expected, out);
    case MULIB_TYPEINFER_EXPR_VAR:
        status = mulib_typeinfer_bidi_lookup(context, scope, expr->a, &actual);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        break;
    case MULIB_TYPEINFER_EXPR_LAMBDA:
        if (expr->c > context->initial_type_count)
            return MULIB_TYPEINFER_INVALID;
        inner.outer = scope;
        inner.binding.name = expr->a;
        if (expected) {
            type = mulib_typeinfer_type_get(context->types, expected);
            if (!type)
                return MULIB_TYPEINFER_INVALID;
            if (type->kind != MULIB_TYPEINFER_ARROW || (expr->c && expr->c != type->a))
                return MULIB_TYPEINFER_MISMATCH;
            inner.binding.type = type->a;
            return mulib_typeinfer_bidi_visit(context, &inner, expr->b, depth, type->b, NULL);
        }
        if (!expr->c)
            return MULIB_TYPEINFER_NEEDS_ANNOTATION;
        inner.binding.type = expr->c;
        status = mulib_typeinfer_bidi_visit(context, &inner, expr->b, depth, 0, &right);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        return mulib_typeinfer_bidi_make(context, MULIB_TYPEINFER_ARROW, expr->c, right, out);
    case MULIB_TYPEINFER_EXPR_APPLY:
        status = mulib_typeinfer_bidi_visit(context, scope, expr->a, depth, 0, &left);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        type = mulib_typeinfer_type_get(context->types, left);
        if (!type)
            return MULIB_TYPEINFER_INVALID;
        if (type->kind != MULIB_TYPEINFER_ARROW)
            return MULIB_TYPEINFER_MISMATCH;
        actual = type->b;
        status = mulib_typeinfer_bidi_visit(context, scope, expr->b, depth, type->a, NULL);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        break;
    case MULIB_TYPEINFER_EXPR_LET:
        status = mulib_typeinfer_bidi_visit(context, scope, expr->b, depth, 0, &left);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        inner.outer = scope;
        inner.binding.name = expr->a;
        inner.binding.type = left;
        return mulib_typeinfer_bidi_visit(context, &inner, expr->c, depth, expected, out);
    case MULIB_TYPEINFER_EXPR_IF:
        status = mulib_typeinfer_bidi_make(context, MULIB_TYPEINFER_BOOL, 0, 0, &left);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        status = mulib_typeinfer_bidi_visit(context, scope, expr->a, depth, left, NULL);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        status = mulib_typeinfer_bidi_visit(context, scope, expr->b, depth,
            expected, expected ? NULL : &actual);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        if (expected)
            return mulib_typeinfer_bidi_visit(context, scope, expr->c, depth, expected, NULL);
        status = mulib_typeinfer_bidi_visit(context, scope, expr->c, depth, 0, &right);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        if (actual != right)
            return MULIB_TYPEINFER_MISMATCH;
        break;
    case MULIB_TYPEINFER_EXPR_PAIR:
        if (expected) {
            type = mulib_typeinfer_type_get(context->types, expected);
            if (!type)
                return MULIB_TYPEINFER_INVALID;
            if (type->kind != MULIB_TYPEINFER_PRODUCT)
                return MULIB_TYPEINFER_MISMATCH;
            right = type->b;
            status = mulib_typeinfer_bidi_visit(context, scope, expr->a, depth, type->a, NULL);
            if (status != MULIB_TYPEINFER_OK)
                return status;
            return mulib_typeinfer_bidi_visit(context, scope, expr->b, depth, right, NULL);
        }
        status = mulib_typeinfer_bidi_visit(context, scope, expr->a, depth, 0, &left);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        status = mulib_typeinfer_bidi_visit(context, scope, expr->b, depth, 0, &right);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        return mulib_typeinfer_bidi_make(context, MULIB_TYPEINFER_PRODUCT, left, right, out);
    case MULIB_TYPEINFER_EXPR_FIRST:
    case MULIB_TYPEINFER_EXPR_SECOND:
        status = mulib_typeinfer_bidi_visit(context, scope, expr->a, depth, 0, &left);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        type = mulib_typeinfer_type_get(context->types, left);
        if (!type)
            return MULIB_TYPEINFER_INVALID;
        if (type->kind != MULIB_TYPEINFER_PRODUCT)
            return MULIB_TYPEINFER_MISMATCH;
        actual = expr->kind == MULIB_TYPEINFER_EXPR_FIRST ? type->a : type->b;
        break;
    case MULIB_TYPEINFER_EXPR_ANNOT:
        actual = expr->b;
        if (actual > context->initial_type_count)
            return MULIB_TYPEINFER_INVALID;
        status = mulib_typeinfer_bidi_visit(context, scope, expr->a, depth, actual, NULL);
        if (status != MULIB_TYPEINFER_OK)
            return status;
        break;
    default:
        return MULIB_TYPEINFER_INVALID;
    }

    if (expected && actual != expected)
        return MULIB_TYPEINFER_MISMATCH;
    if (out)
        *out = actual;
    return MULIB_TYPEINFER_OK;
}

static mulib_typeinfer_status_t mulib_typeinfer_bidi_run(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root, const mulib_typeinfer_binding_t *env,
    size_t env_count, mulib_typeinfer_type_id_t expected, mulib_typeinfer_type_id_t *out)
{
    mulib_typeinfer_bidi_context_t context;
    mulib_typeinfer_type_id_t actual;
    mulib_typeinfer_status_t status;
    size_t index;

    if (!types || types->count > types->capacity ||
        (types->nodes != NULL) != (types->capacity != 0) ||
        types->capacity > SIZE_MAX / sizeof(*types->nodes) ||
        !nodes || !root || root > count || count > SIZE_MAX / sizeof(*nodes) ||
        (!env && env_count) || env_count > SIZE_MAX / sizeof(*env) || (!expected && !out))
        return MULIB_TYPEINFER_INVALID;

    if (expected && !mulib_typeinfer_type_get(types, expected))
        return MULIB_TYPEINFER_INVALID;
    if (env_count > MULIB_TYPEINFER_BIDIRECTIONAL_MAX_WORK)
        return MULIB_TYPEINFER_LIMIT;
    for (index = 0; index < env_count; ++index) {
        if (!mulib_typeinfer_type_get(types, env[index].type))
            return MULIB_TYPEINFER_INVALID;
    }
    context.types = types;
    context.nodes = nodes;
    context.count = count;
    context.env = env;
    context.env_count = env_count;
    context.initial_type_count = types->count;
    context.work = MULIB_TYPEINFER_BIDIRECTIONAL_MAX_WORK - env_count;
    status = mulib_typeinfer_bidi_visit(&context, NULL, root,
        MULIB_TYPEINFER_BIDIRECTIONAL_MAX_DEPTH, expected, out ? &actual : NULL);
    if (status != MULIB_TYPEINFER_OK)
        types->count = context.initial_type_count;
    else if (out)
        *out = actual;
    return status;
}

mulib_typeinfer_status_t mulib_typeinfer_bidirectional_synth(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root,
    const mulib_typeinfer_binding_t *env, size_t env_count,
    mulib_typeinfer_type_id_t *out)
{
    return mulib_typeinfer_bidi_run(types, nodes, count, root, env, env_count, 0, out);
}

mulib_typeinfer_status_t mulib_typeinfer_bidirectional_check(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t root,
    const mulib_typeinfer_binding_t *env, size_t env_count,
    mulib_typeinfer_type_id_t expected)
{
    return mulib_typeinfer_bidi_run(types, nodes, count, root, env, env_count, expected, NULL);
}

#ifdef __cplusplus
}
#endif
#endif /* MULIB_IMPL_TYPEINFER_BIDIRECTIONAL */
