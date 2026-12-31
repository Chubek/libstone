#ifndef MLVM_RUNTIME_INLINE_CACHE_H
#define MLVM_RUNTIME_INLINE_CACHE_H

#include "../support/value_ops.h"

/* A cache record contains entries keyed by shape and, for polymorphic
 * caches, capacity and megamorphic. Missing hits return null. All writes
 * produce independent records. Implementations and shapes are opaque values. */
static inline mlvm_k_value *mlvm_runtime_cache_update(const char *op, const mlvm_k_value *input,
                                                     const mlvm_k_value *resolved, int polymorphic,
                                                     const char **error)
{
    const mlvm_k_value *cache = mlvm_k_get(input, "cache");
    const mlvm_k_value *entries = mlvm_k_get(cache, "entries");
    const mlvm_k_value *mega = mlvm_k_get(cache, "megamorphic");
    const mlvm_k_value *shape = mlvm_k_get(input, "shape");
    const mlvm_k_value *implementation = resolved ? resolved : mlvm_k_get(input, "implementation");
    long long capacity;
    size_t i, count = 0, match = 0;
    int transition = !strcmp(op, "transition_megamorphic");
    int evict = !strcmp(op, "evict_entry");
    int guard = !strcmp(op, "guard_shape");
    int probe = !strcmp(op, "probe_cache") || !strcmp(op, "guard_multi_hit") ||
                !strcmp(op, "guard_polymorphic");
    int emit = !strcmp(op, "emit_inline_cache");
    int megamorphic = mega && mlvm_value_kind(mega, MLVM_K_BOOL) && mega->as.boolean;
    mlvm_k_value *result = NULL, *updated, *new_entry = NULL;
    if ((cache && !mlvm_value_kind(cache, MLVM_K_OBJECT)) ||
        (entries && !mlvm_value_kind(entries, MLVM_K_ARRAY)) ||
        (mega && !mlvm_value_kind(mega, MLVM_K_BOOL)) ||
        !mlvm_value_optional_nat(cache, "capacity", polymorphic ? 4 : 1, &capacity) ||
        !mlvm_value_optional_nat(input, "capacity", capacity, &capacity) ||
        !capacity || capacity > 256 || (!polymorphic && capacity != 1))
        return mlvm_value_error(error, "invalid inline cache or capacity");
    if (!shape) shape = mlvm_k_get(input, "receiver");
    if (!transition && !emit && !shape)
        return mlvm_value_error(error, "inline cache operation requires a shape");
    if (!evict && !transition && !emit && !guard && !probe &&
        (!implementation || implementation->kind == MLVM_K_NULL))
        return mlvm_value_error(error, "cache fill requires an implementation");
    if (entries) count = entries->as.array.len;
    if (count > (size_t)capacity || (megamorphic && count))
        return mlvm_value_error(error, "invalid inline cache entry count");
    match = count;
    for (i = 0; i < count; ++i) {
        const mlvm_k_value *entry = entries->as.array.items[i];
        const mlvm_k_value *entry_shape = mlvm_k_get(entry, "shape");
        size_t prior;
        const mlvm_k_value *entry_implementation = mlvm_k_get(entry, "implementation");
        if (!entry_shape || !entry_implementation || entry_implementation->kind == MLVM_K_NULL)
            return mlvm_value_error(error, "invalid inline cache entry");
        for (prior = 0; prior < i; ++prior)
            if (mlvm_value_equal(mlvm_k_get(entries->as.array.items[prior], "shape"), entry_shape))
                return mlvm_value_error(error, "duplicate inline cache shape");
        if (mlvm_value_equal(shape, entry_shape)) match = i;
    }
    if (guard) return mlvm_k_bool(match != count);
    if (probe) return match != count ?
        mlvm_k_clone(mlvm_k_get(entries->as.array.items[match], "implementation")) :
        mlvm_k_new(MLVM_K_NULL);
    if (transition || (!emit && !evict && polymorphic && match == count && count == (size_t)capacity))
        megamorphic = 1;
    result = mlvm_value_object_field("capacity", mlvm_k_integer(capacity));
    if (!mlvm_k_put(result, "megamorphic", mlvm_k_bool(megamorphic))) goto fail;
    updated = mlvm_k_new(MLVM_K_ARRAY);
    if (!mlvm_k_put(result, "entries", updated)) goto fail;
    if (!megamorphic) {
        for (i = 0; i < count; ++i) {
            if (!emit && (i == match || (!evict && !polymorphic))) continue;
            if (!mlvm_k_push(updated, mlvm_k_clone(entries->as.array.items[i]))) goto fail;
        }
        if (!emit && !evict) {
            new_entry = mlvm_value_object_field("shape", mlvm_k_clone(shape));
            if (!mlvm_k_put(new_entry, "implementation", mlvm_k_clone(implementation)) ||
                !mlvm_k_array_append(updated, new_entry)) goto fail;
            new_entry = NULL;
        }
    }
    return result;
fail:
    mlvm_k_free(new_entry);
    mlvm_k_free(result);
    return NULL;
}

#endif
