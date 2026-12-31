#ifndef MLVM_SUPPORT_VALUE_OPS_H
#define MLVM_SUPPORT_VALUE_OPS_H

#include "../kernel.h"
#include <limits.h>

static inline int mlvm_value_kind(const mlvm_k_value *value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

static inline const char *mlvm_value_name(const mlvm_k_value *value)
{
    return mlvm_value_kind(value, MLVM_K_STRING) && *value->as.string ? value->as.string : NULL;
}

static inline int mlvm_value_nat(const mlvm_k_value *value, long long *out)
{
    if (!mlvm_value_kind(value, MLVM_K_INTEGER) || value->as.integer < 0) return 0;
    *out = value->as.integer;
    return 1;
}

static inline int mlvm_value_optional_nat(const mlvm_k_value *record, const char *key,
                                         long long fallback, long long *out)
{
    const mlvm_k_value *field = mlvm_k_get(record, key);
    *out = fallback;
    return !field || mlvm_value_nat(field, out);
}

static inline mlvm_k_value *mlvm_value_error(const char **error, const char *message)
{
    *error = message;
    return NULL;
}

static inline const mlvm_k_value *mlvm_value_input(const mlvm_k_value *payload)
{
    const mlvm_k_value *data = mlvm_k_get(payload, "data");
    return data ? data : payload;
}

static inline int mlvm_value_equal(const mlvm_k_value *left, const mlvm_k_value *right)
{
    size_t i;
    if (left == right) return 1;
    if (!left || !right || left->kind != right->kind) return 0;
    switch (left->kind) {
    case MLVM_K_NULL: return 1;
    case MLVM_K_INTEGER: return left->as.integer == right->as.integer;
    case MLVM_K_BOOL: return left->as.boolean == right->as.boolean;
    case MLVM_K_NUMBER: return left->as.number == right->as.number;
    case MLVM_K_STRING: return !strcmp(left->as.string, right->as.string);
    case MLVM_K_ARRAY:
        if (left->as.array.len != right->as.array.len) return 0;
        for (i = 0; i < left->as.array.len; ++i)
            if (!mlvm_value_equal(left->as.array.items[i], right->as.array.items[i])) return 0;
        return 1;
    case MLVM_K_OBJECT:
        if (left->as.object.len != right->as.object.len) return 0;
        for (i = 0; i < left->as.object.len; ++i)
            if (!mlvm_value_equal(left->as.object.values[i],
                                  mlvm_k_get(right, left->as.object.keys[i]))) return 0;
        return 1;
    }
    return 0;
}

static inline mlvm_k_value *mlvm_value_array_copy(const mlvm_k_value *array,
                                                 size_t begin, size_t end)
{
    mlvm_k_value *copy = mlvm_k_new(MLVM_K_ARRAY);
    size_t i;
    if (!copy) return NULL;
    for (i = begin; i < end; ++i) {
        if (!mlvm_k_push(copy, mlvm_k_clone(array->as.array.items[i]))) {
            mlvm_k_free(copy);
            return NULL;
        }
    }
    return copy;
}

static inline mlvm_k_value *mlvm_value_object_field(const char *key, mlvm_k_value *value)
{
    mlvm_k_value *result = mlvm_k_new(MLVM_K_OBJECT);
    if (!mlvm_k_put(result, key, value)) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

#endif
