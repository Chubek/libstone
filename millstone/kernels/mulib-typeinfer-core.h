/** @file mulib-typeinfer-core.h
 * @brief Shared structural types, lexical bindings, and expression nodes for type inference.
 * Define MULIB_IMPL_TYPEINFER_CORE in one translation unit for the implementation.
 */
#ifndef MULIB_TYPEINFER_CORE_H
#define MULIB_TYPEINFER_CORE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Type IDs belong to one arena; expression IDs index one expression array.
 * Both are one-based; zero denotes an absent ID. */
typedef size_t mulib_typeinfer_type_id_t;
typedef size_t mulib_typeinfer_expr_id_t;

typedef enum {
    MULIB_TYPEINFER_OK = 0,
    MULIB_TYPEINFER_INVALID,
    MULIB_TYPEINFER_LIMIT,
    MULIB_TYPEINFER_OOM,
    MULIB_TYPEINFER_UNBOUND,
    MULIB_TYPEINFER_MISMATCH,
    MULIB_TYPEINFER_OCCURS,
    MULIB_TYPEINFER_NEEDS_ANNOTATION,
    MULIB_TYPEINFER_NO_SOLUTION
} mulib_typeinfer_status_t;

typedef enum {
    MULIB_TYPEINFER_UNIT,
    MULIB_TYPEINFER_BOOL,
    MULIB_TYPEINFER_INT,
    MULIB_TYPEINFER_VAR,
    MULIB_TYPEINFER_ARROW,
    MULIB_TYPEINFER_PRODUCT,
    MULIB_TYPEINFER_TOP,
    MULIB_TYPEINFER_BOTTOM
} mulib_typeinfer_type_kind_t;

/** For VAR, a is a variable symbol (any size_t) and b is zero. For ARROW,
 * a is the parameter and b is the result. For PRODUCT they are the first
 * and second component types. All other kinds take zero for both operands. */
typedef struct {
    mulib_typeinfer_type_kind_t kind;
    size_t a, b;
} mulib_typeinfer_type_t;

/** Owned interned type arena. Zero-initialize, do not modify its fields
 * or copy it by value, and release it with mulib_typeinfer_types_free. */
typedef struct {
    mulib_typeinfer_type_t *nodes;
    size_t count, capacity;
} mulib_typeinfer_types_t;

/** Intern a type and write its canonical ID. Composite operands must
 * already exist in this arena. On failure, the arena and output are unchanged.
 * Output must not alias arena storage. */
mulib_typeinfer_status_t mulib_typeinfer_type_make(mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_kind_t kind, size_t a, size_t b, mulib_typeinfer_type_id_t *out);

/** Borrow a node, or return NULL for an invalid ID or arena. The pointer
 * may be invalidated by any operation that adds types, or by freeing the arena. */
const mulib_typeinfer_type_t *mulib_typeinfer_type_get(const mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_id_t id);

/** Release and zero the arena. NULL and empty arenas are accepted. */
void mulib_typeinfer_types_free(mulib_typeinfer_types_t *types);

typedef enum {
    MULIB_TYPEINFER_EXPR_UNIT,
    MULIB_TYPEINFER_EXPR_BOOL,
    MULIB_TYPEINFER_EXPR_INT,
    MULIB_TYPEINFER_EXPR_VAR,
    MULIB_TYPEINFER_EXPR_LAMBDA,
    MULIB_TYPEINFER_EXPR_APPLY,
    MULIB_TYPEINFER_EXPR_LET,
    MULIB_TYPEINFER_EXPR_IF,
    MULIB_TYPEINFER_EXPR_PAIR,
    MULIB_TYPEINFER_EXPR_FIRST,
    MULIB_TYPEINFER_EXPR_SECOND,
    MULIB_TYPEINFER_EXPR_ANNOT
} mulib_typeinfer_expr_kind_t;

/** Expression operands (unused fields and literal payloads are ignored):
 * VAR (name); LAMBDA (name, body, optional parameter type);
 * APPLY (function, argument); LET (name, value, body);
 * IF (condition, then, else); PAIR (first, second); FIRST/SECOND (pair);
 * ANNOT (expression, type). Names are arbitrary size_t values. */
typedef struct {
    mulib_typeinfer_expr_kind_t kind;
    size_t a, b, c;
} mulib_typeinfer_expr_t;

/** Monomorphic lexical binding. Later entries shadow earlier names. */
typedef struct {
    size_t name;
    mulib_typeinfer_type_id_t type;
} mulib_typeinfer_binding_t;

/** Borrow an expression if its ID and local shape are valid. Every child
 * must have a nonzero, smaller ID. This does not inspect the child nodes
 * or look up annotation types. */
const mulib_typeinfer_expr_t *mulib_typeinfer_expr_get(const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t id);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_TYPEINFER_CORE_H */

#if defined(MULIB_IMPL_TYPEINFER_CORE) && !defined(MULIB_TYPEINFER_CORE_IMPLEMENTED)
#define MULIB_TYPEINFER_CORE_IMPLEMENTED

#include <stdint.h>
#include <stdlib.h>

static int mulib_typeinfer_types_valid_(const mulib_typeinfer_types_t *types)
{
    return types && types->count <= types->capacity &&
           types->capacity <= SIZE_MAX / sizeof(*types->nodes) &&
           (types->nodes != NULL) == (types->capacity != 0);
}

mulib_typeinfer_status_t mulib_typeinfer_type_make(mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_kind_t kind, size_t a, size_t b, mulib_typeinfer_type_id_t *out)
{
    if (!out || !mulib_typeinfer_types_valid_(types))
        return MULIB_TYPEINFER_INVALID;

    switch (kind) {
    case MULIB_TYPEINFER_ARROW:
    case MULIB_TYPEINFER_PRODUCT:
        if (!a || a > types->count || !b || b > types->count)
            return MULIB_TYPEINFER_INVALID;
        break;
    case MULIB_TYPEINFER_VAR:
        if (b)
            return MULIB_TYPEINFER_INVALID;
        break;
    case MULIB_TYPEINFER_UNIT:
    case MULIB_TYPEINFER_BOOL:
    case MULIB_TYPEINFER_INT:
    case MULIB_TYPEINFER_TOP:
    case MULIB_TYPEINFER_BOTTOM:
        if (a || b)
            return MULIB_TYPEINFER_INVALID;
        break;
    default:
        return MULIB_TYPEINFER_INVALID;
    }

    for (size_t i = 0; i < types->count; ++i) {
        const mulib_typeinfer_type_t *node = &types->nodes[i];
        if (node->kind == kind && node->a == a && node->b == b) {
            *out = i + 1;
            return MULIB_TYPEINFER_OK;
        }
    }

    if (types->count == types->capacity) {
        const size_t max_capacity = SIZE_MAX / sizeof(*types->nodes);
        size_t capacity = types->capacity;
        if (capacity == max_capacity)
            return MULIB_TYPEINFER_LIMIT;
        if (!capacity)
            capacity = max_capacity < 16 ? max_capacity : 16;
        else
            capacity = capacity > max_capacity / 2 ? max_capacity : capacity * 2;
        void *nodes = realloc(types->nodes, capacity * sizeof(*types->nodes));
        if (!nodes)
            return MULIB_TYPEINFER_OOM;
        types->nodes = (mulib_typeinfer_type_t *)nodes;
        types->capacity = capacity;
    }

    const mulib_typeinfer_type_t node = {kind, a, b};
    types->nodes[types->count++] = node;
    *out = types->count;
    return MULIB_TYPEINFER_OK;
}

const mulib_typeinfer_type_t *mulib_typeinfer_type_get(const mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_id_t id)
{
    if (!mulib_typeinfer_types_valid_(types) || !id || id > types->count)
        return NULL;
    return &types->nodes[id - 1];
}

void mulib_typeinfer_types_free(mulib_typeinfer_types_t *types)
{
    if (types) {
        free(types->nodes);
        types->nodes = NULL;
        types->count = 0;
        types->capacity = 0;
    }
}

static int mulib_typeinfer_expr_child_(size_t child, mulib_typeinfer_expr_id_t parent)
{
    return child && child < parent;
}

const mulib_typeinfer_expr_t *mulib_typeinfer_expr_get(const mulib_typeinfer_expr_t *nodes,
    size_t count, mulib_typeinfer_expr_id_t id)
{
    if (!nodes || count > SIZE_MAX / sizeof(*nodes) || !id || id > count)
        return NULL;
    const mulib_typeinfer_expr_t *node = &nodes[id - 1];

    switch (node->kind) {
    case MULIB_TYPEINFER_EXPR_UNIT:
    case MULIB_TYPEINFER_EXPR_BOOL:
    case MULIB_TYPEINFER_EXPR_INT:
    case MULIB_TYPEINFER_EXPR_VAR:
        return node;
    case MULIB_TYPEINFER_EXPR_LAMBDA:
        return mulib_typeinfer_expr_child_(node->b, id) ? node : NULL;
    case MULIB_TYPEINFER_EXPR_APPLY:
    case MULIB_TYPEINFER_EXPR_PAIR:
        return mulib_typeinfer_expr_child_(node->a, id) &&
               mulib_typeinfer_expr_child_(node->b, id) ? node : NULL;
    case MULIB_TYPEINFER_EXPR_LET:
        return mulib_typeinfer_expr_child_(node->b, id) &&
               mulib_typeinfer_expr_child_(node->c, id) ? node : NULL;
    case MULIB_TYPEINFER_EXPR_IF:
        return mulib_typeinfer_expr_child_(node->a, id) &&
               mulib_typeinfer_expr_child_(node->b, id) &&
               mulib_typeinfer_expr_child_(node->c, id) ? node : NULL;
    case MULIB_TYPEINFER_EXPR_FIRST:
    case MULIB_TYPEINFER_EXPR_SECOND:
        return mulib_typeinfer_expr_child_(node->a, id) ? node : NULL;
    case MULIB_TYPEINFER_EXPR_ANNOT:
        return node->b && mulib_typeinfer_expr_child_(node->a, id) ? node : NULL;
    default:
        return NULL;
    }
}

#endif /* implementation */
