#ifndef MLVM_SUPPORT_EXECUTE_H
#define MLVM_SUPPORT_EXECUTE_H

#include "../kernel.h"

static inline int mlvm_support_string_set(const mlvm_k_value *set)
{
    size_t i;
    if (!set || set->kind != MLVM_K_ARRAY) return 0;
    for (i = 0; i < set->as.array.len; ++i)
        if (set->as.array.items[i]->kind != MLVM_K_STRING) return 0;
    return 1;
}

static inline int mlvm_support_set_contains(const mlvm_k_value *set, const char *member)
{
    size_t i;
    for (i = 0; i < set->as.array.len; ++i)
        if (!strcmp(set->as.array.items[i]->as.string, member)) return 1;
    return 0;
}

/* Finite sets of strings ordered by inclusion. Meet and join return unique
 * members in first-occurrence order (left input first, then right for join).
 * check_partial_order returns whether left is a subset of right. */
static inline mlvm_k_value *mlvm_support_lattice(const char *operation,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *context, const char **error)
{
    const mlvm_k_value *input = mlvm_k_get(payload, "data");
    const mlvm_k_value *left, *right;
    mlvm_k_value *result;
    size_t i;
    int join = !strcmp(operation, "compute_join");
    (void)options;
    (void)context;
    if (!input) input = payload;
    left = mlvm_k_get(input, "left");
    right = mlvm_k_get(input, "right");
    if (!mlvm_support_string_set(left) || !mlvm_support_string_set(right)) {
        *error = "left and right must be arrays of strings";
        return NULL;
    }

    if (!strcmp(operation, "check_partial_order")) {
        for (i = 0; i < left->as.array.len; ++i)
            if (!mlvm_support_set_contains(right, left->as.array.items[i]->as.string))
                return mlvm_k_bool(0);
        return mlvm_k_bool(1);
    }

    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!result) return NULL;
    for (i = 0; i < left->as.array.len; ++i) {
        const char *member = left->as.array.items[i]->as.string;
        if ((join || mlvm_support_set_contains(right, member)) &&
            !mlvm_support_set_contains(result, member) &&
            !mlvm_k_push(result, mlvm_k_string(member))) goto fail;
    }
    if (join)
        for (i = 0; i < right->as.array.len; ++i) {
            const char *member = right->as.array.items[i]->as.string;
            if (!mlvm_support_set_contains(result, member) &&
                !mlvm_k_push(result, mlvm_k_string(member))) goto fail;
        }
    return result;

fail:
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_executor mlvm_support_executor_for(const char *kernel, const char *operation)
{
    if (!strcmp(kernel, "langsys.support.lattice_ops") &&
        (!strcmp(operation, "compute_meet") || !strcmp(operation, "compute_join") ||
         !strcmp(operation, "check_partial_order"))) return mlvm_support_lattice;
    return NULL;
}

#endif
