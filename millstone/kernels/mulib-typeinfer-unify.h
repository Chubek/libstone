/** @file mulib-typeinfer-unify.h
 * @brief First-order equality solving for interned MuLIB type DAGs.
 * Define MULIB_IMPL_TYPEINFER_UNIFY in exactly one translation unit.
 */
#ifndef MULIB_TYPEINFER_UNIFY_H
#define MULIB_TYPEINFER_UNIFY_H

#include "mulib-typeinfer-core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** An equality between two type IDs in the same arena. */
typedef struct mulib_typeinfer_equation {
    mulib_typeinfer_type_id_t left, right;
} mulib_typeinfer_equation_t;

/** Solve all equations and write the fully substituted requested IDs to out.
 * Unconstrained variables remain variables. Arrays may be NULL for zero counts;
 * requested and out may overlap. Arrays must be outside the arena and its
 * storage. All input IDs refer to the arena at entry.
 * On failure, out and the original nodes and count are preserved; an allocation
 * made during solving may still change the arena storage and its capacity.
 * Returns OK, INVALID, MISMATCH, OCCURS, LIMIT, or OOM.
 */
mulib_typeinfer_status_t mulib_typeinfer_solve(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_equation_t *equations,
    size_t equation_count, const mulib_typeinfer_type_id_t *requested,
    size_t requested_count, mulib_typeinfer_type_id_t *out);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_TYPEINFER_UNIFY_H */

#if defined(MULIB_IMPL_TYPEINFER_UNIFY) && !defined(MULIB_TYPEINFER_UNIFY_IMPLEMENTED)
#define MULIB_TYPEINFER_UNIFY_IMPLEMENTED

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MULIB_TYPEINFER_UNIFY_MAX_ITEMS 65536u
#define MULIB_TYPEINFER_UNIFY_MAX_DEPTH 256u
#define MULIB_TYPEINFER_UNIFY_INTERN_WORK 16777216u

typedef struct mulib_typeinfer_unify_class_ {
    mulib_typeinfer_type_id_t parent, shape, normal;
    size_t weight;
    unsigned height;
} mulib_typeinfer_unify_class_;

typedef struct mulib_typeinfer_unify_state_ {
    mulib_typeinfer_types_t *types;
    mulib_typeinfer_unify_class_ *classes;
    uint_least32_t intern_work;
} mulib_typeinfer_unify_state_;

static mulib_typeinfer_type_id_t mulib_typeinfer_unify_root_(
    mulib_typeinfer_unify_class_ *classes, mulib_typeinfer_type_id_t id)
{
    while (classes[id].parent != id) {
        classes[id].parent = classes[classes[id].parent].parent;
        id = classes[id].parent;
    }
    return id;
}

static int mulib_typeinfer_unify_binary_(mulib_typeinfer_type_kind_t kind)
{
    return kind == MULIB_TYPEINFER_ARROW || kind == MULIB_TYPEINFER_PRODUCT;
}

static mulib_typeinfer_status_t mulib_typeinfer_unify_merge_(
    mulib_typeinfer_unify_state_ *state, mulib_typeinfer_type_id_t left,
    mulib_typeinfer_type_id_t right, unsigned depth)
{
    mulib_typeinfer_unify_class_ *classes = state->classes;
    mulib_typeinfer_unify_class_ *lhs = &classes[mulib_typeinfer_unify_root_(classes, left)];
    mulib_typeinfer_unify_class_ *rhs = &classes[mulib_typeinfer_unify_root_(classes, right)];
    if (lhs == rhs) return MULIB_TYPEINFER_OK;
    if (depth > MULIB_TYPEINFER_UNIFY_MAX_DEPTH) return MULIB_TYPEINFER_LIMIT;

    const mulib_typeinfer_type_t a = *mulib_typeinfer_type_get(state->types, lhs->shape);
    const mulib_typeinfer_type_t b = *mulib_typeinfer_type_get(state->types, rhs->shape);
    if (a.kind != MULIB_TYPEINFER_VAR && b.kind != MULIB_TYPEINFER_VAR && a.kind != b.kind)
        return MULIB_TYPEINFER_MISMATCH;

    /* Each class keeps a constructor if bound, or its earliest variable. */
    mulib_typeinfer_type_id_t shape = lhs->shape;
    if (a.kind == MULIB_TYPEINFER_VAR &&
        (b.kind != MULIB_TYPEINFER_VAR || rhs->shape < shape))
        shape = rhs->shape;
    if (lhs->weight < rhs->weight) {
        mulib_typeinfer_unify_class_ *swap = lhs;
        lhs = rhs;
        rhs = swap;
    }
    rhs->parent = lhs->parent;
    lhs->weight += rhs->weight;
    lhs->shape = shape;

    /* Merge before descending so an already related pair costs no more work. */
    if (a.kind != b.kind || !mulib_typeinfer_unify_binary_(a.kind))
        return MULIB_TYPEINFER_OK;
    mulib_typeinfer_status_t status = mulib_typeinfer_unify_merge_(state, a.a, b.a, depth + 1);
    if (status != MULIB_TYPEINFER_OK) return status;
    return mulib_typeinfer_unify_merge_(state, a.b, b.b, depth + 1);
}

static mulib_typeinfer_status_t mulib_typeinfer_unify_check_(
    mulib_typeinfer_unify_state_ *state, mulib_typeinfer_type_id_t id, unsigned depth)
{
    mulib_typeinfer_unify_class_ *classes = state->classes;
    mulib_typeinfer_unify_class_ *entry = &classes[mulib_typeinfer_unify_root_(classes, id)];
    if (entry->height == UINT_MAX) return MULIB_TYPEINFER_OCCURS;
    if (depth > MULIB_TYPEINFER_UNIFY_MAX_DEPTH) return MULIB_TYPEINFER_LIMIT;
    if (entry->height) return MULIB_TYPEINFER_OK;

    const mulib_typeinfer_type_t *node = mulib_typeinfer_type_get(state->types, entry->shape);
    if (!mulib_typeinfer_unify_binary_(node->kind)) {
        entry->height = 1;
        return MULIB_TYPEINFER_OK;
    }

    /* A cycle in the merged type graph means a variable occurs in its own type. */
    entry->height = UINT_MAX;
    mulib_typeinfer_status_t status = mulib_typeinfer_unify_check_(state, node->a, depth + 1);
    if (status != MULIB_TYPEINFER_OK) return status;
    status = mulib_typeinfer_unify_check_(state, node->b, depth + 1);
    if (status != MULIB_TYPEINFER_OK) return status;
    unsigned a = classes[mulib_typeinfer_unify_root_(classes, node->a)].height;
    unsigned b = classes[mulib_typeinfer_unify_root_(classes, node->b)].height;
    entry->height = 1 + (a > b ? a : b);
    return entry->height > MULIB_TYPEINFER_UNIFY_MAX_DEPTH
        ? MULIB_TYPEINFER_LIMIT : MULIB_TYPEINFER_OK;
}

static mulib_typeinfer_status_t mulib_typeinfer_unify_normal_(
    mulib_typeinfer_unify_state_ *state, mulib_typeinfer_type_id_t id,
    mulib_typeinfer_type_id_t *out)
{
    mulib_typeinfer_unify_class_ *classes = state->classes;
    mulib_typeinfer_unify_class_ *entry = &classes[mulib_typeinfer_unify_root_(classes, id)];
    if (!entry->normal) {
        /* Copy the node because interning its descendants may move the arena. */
        const mulib_typeinfer_type_t node = *mulib_typeinfer_type_get(state->types, entry->shape);
        mulib_typeinfer_type_id_t normal = entry->shape;
        if (mulib_typeinfer_unify_binary_(node.kind)) {
            mulib_typeinfer_type_id_t a, b;
            mulib_typeinfer_status_t status = mulib_typeinfer_unify_normal_(state, node.a, &a);
            if (status != MULIB_TYPEINFER_OK) return status;
            status = mulib_typeinfer_unify_normal_(state, node.b, &b);
            if (status != MULIB_TYPEINFER_OK) return status;
            if (a != node.a || b != node.b) {
                /* Charge for a full arena scan when interning a changed node. */
                if (state->types->count >= state->intern_work) return MULIB_TYPEINFER_LIMIT;
                state->intern_work -= (uint_least32_t)state->types->count + 1;
                status = mulib_typeinfer_type_make(state->types, node.kind, a, b, &normal);
                if (status != MULIB_TYPEINFER_OK) return status;
            }
        }
        entry->normal = normal;
    }
    *out = entry->normal;
    return MULIB_TYPEINFER_OK;
}

mulib_typeinfer_status_t mulib_typeinfer_solve(
    mulib_typeinfer_types_t *types, const mulib_typeinfer_equation_t *equations,
    size_t equation_count, const mulib_typeinfer_type_id_t *requested,
    size_t requested_count, mulib_typeinfer_type_id_t *out)
{
    if (!types || types->count > types->capacity ||
        types->capacity > SIZE_MAX / sizeof(*types->nodes) ||
        (types->nodes != NULL) != (types->capacity != 0) ||
        (!equations && equation_count) || ((!requested || !out) && requested_count))
        return MULIB_TYPEINFER_INVALID;
    if (!equation_count && !requested_count) return MULIB_TYPEINFER_OK;

    const size_t count = types->count;
    if (count > MULIB_TYPEINFER_UNIFY_MAX_ITEMS ||
        equation_count > MULIB_TYPEINFER_UNIFY_MAX_ITEMS ||
        requested_count > MULIB_TYPEINFER_UNIFY_MAX_ITEMS ||
        count == SIZE_MAX || count + 1 > SIZE_MAX / sizeof(mulib_typeinfer_unify_class_) ||
        equation_count > SIZE_MAX / sizeof(*equations) ||
        requested_count > SIZE_MAX / sizeof(*out))
        return MULIB_TYPEINFER_LIMIT;
    for (size_t i = 0; i < equation_count; ++i) {
        if (!equations[i].left || equations[i].left > count ||
            !equations[i].right || equations[i].right > count)
            return MULIB_TYPEINFER_INVALID;
    }
    for (size_t i = 0; i < requested_count; ++i)
        if (!requested[i] || requested[i] > count) return MULIB_TYPEINFER_INVALID;
    if (!equation_count) {
        memmove(out, requested, requested_count * sizeof(*out));
        return MULIB_TYPEINFER_OK;
    }

    mulib_typeinfer_unify_class_ *classes =
        (mulib_typeinfer_unify_class_ *)calloc(count + 1, sizeof(*classes));
    if (!classes) return MULIB_TYPEINFER_OOM;
    for (size_t i = 1; i <= count; ++i) {
        classes[i].parent = classes[i].shape = i;
        classes[i].weight = 1;
    }
    mulib_typeinfer_unify_state_ state = { types, classes, MULIB_TYPEINFER_UNIFY_INTERN_WORK };
    mulib_typeinfer_status_t status = MULIB_TYPEINFER_OK;
    for (size_t i = 0; i < equation_count && status == MULIB_TYPEINFER_OK; ++i)
        status = mulib_typeinfer_unify_merge_(&state, equations[i].left, equations[i].right, 1);
    for (size_t i = 0; i < equation_count && status == MULIB_TYPEINFER_OK; ++i)
        status = mulib_typeinfer_unify_check_(&state, equations[i].left, 1);
    for (size_t i = 0; i < requested_count && status == MULIB_TYPEINFER_OK; ++i)
        status = mulib_typeinfer_unify_check_(&state, requested[i], 1);

    mulib_typeinfer_type_id_t *results = NULL;
    if (status == MULIB_TYPEINFER_OK && requested_count) {
        results = (mulib_typeinfer_type_id_t *)malloc(requested_count * sizeof(*results));
        if (!results) status = MULIB_TYPEINFER_OOM;
    }
    for (size_t i = 0; i < requested_count && status == MULIB_TYPEINFER_OK; ++i)
        status = mulib_typeinfer_unify_normal_(&state, requested[i], &results[i]);

    if (status != MULIB_TYPEINFER_OK) types->count = count;
    else if (requested_count) memcpy(out, results, requested_count * sizeof(*out));
    free(results);
    free(classes);
    return status;
}

#ifdef __cplusplus
}
#endif
#endif /* implementation */
