#ifndef MLVM_RUNTIME_RTTI_H
#define MLVM_RUNTIME_RTTI_H

#include "../support/value_ops.h"

static inline int mlvm_runtime_compare_names(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

/* Uses the class records accepted by resolve_virtual and dynamic_cast_check.
 * Type IDs are lexical ranks plus one, and base offsets accumulate along
 * the single-inheritance chain. IDs are local to the supplied hierarchy. */
static inline mlvm_k_value *mlvm_runtime_rtti(const char *op,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *classes = mlvm_k_get(input, "classes"), *base, *entry;
    const char *receiver = mlvm_value_name(mlvm_k_get(input, "receiver"));
    const char *target = mlvm_value_name(mlvm_k_get(input, "target"));
    const char **names = NULL, *current, *parent;
    mlvm_k_value *result = NULL, *record = NULL, *offsets;
    long long offset, delta;
    size_t count, i, depth;
    int ids = !strcmp(op, "emit_typeid"), base_offset = !strcmp(op, "emit_base_offset");
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(classes, MLVM_K_OBJECT) ||
        (base_offset && (!receiver || !target)))
        return mlvm_value_error(error, "expected classes and, for a base offset, receiver and target");
    count = classes->as.object.len;
    if (count > 16384) return mlvm_value_error(error, "RTTI class limit exceeded");
    names = (const char **)malloc((count ? count : 1) * sizeof(*names));
    if (!names) return NULL;
    for (i = 0; i < count; ++i) names[i] = classes->as.object.keys[i];
    qsort(names, count, sizeof(*names), mlvm_runtime_compare_names);
    result = mlvm_k_new(MLVM_K_OBJECT);
    if (!result) goto fail;
    for (i = 0; i < count; ++i) {
        offset = 0;
        offsets = NULL;
        if ((!receiver || !strcmp(receiver, names[i])) && !ids) {
            record = mlvm_value_object_field("typeid", mlvm_k_integer((long long)i + 1));
            offsets = mlvm_k_new(MLVM_K_OBJECT);
            if (!mlvm_k_put(record, "base_offsets", offsets)) goto fail;
            base = mlvm_k_get(mlvm_k_get(classes, names[i]), "base");
            if (!mlvm_k_put(record, "base", base ? mlvm_k_clone(base) : mlvm_k_new(MLVM_K_NULL)))
                goto fail;
        }
        for (depth = 0, current = names[i]; current; current = parent, ++depth) {
            entry = mlvm_k_get(classes, current);
            if (!*current || depth == count || !mlvm_value_kind(entry, MLVM_K_OBJECT) ||
                !mlvm_value_optional_nat(entry, "base_offset", 0, &delta)) goto invalid;
            base = mlvm_k_get(entry, "base");
            parent = base && base->kind != MLVM_K_NULL ? mlvm_value_name(base) : NULL;
            if ((base && base->kind != MLVM_K_NULL && !parent) ||
                (!parent && delta) || delta > LLONG_MAX - offset) goto invalid;
            if (offsets && !mlvm_k_put(offsets, current, mlvm_k_integer(offset))) goto fail;
            offset += delta;
        }
        if (ids && (!receiver || !strcmp(receiver, names[i])))
            record = mlvm_k_integer((long long)i + 1);
        if (record) {
            if (!mlvm_k_object_set(result, names[i], record)) goto fail;
            record = NULL;
        }
    }
    if (receiver) {
        const mlvm_k_value *selected = mlvm_k_get(result, receiver);
        if (!selected) {
            *error = "unknown RTTI receiver";
            goto fail;
        }
        if (base_offset) {
            selected = mlvm_k_get(mlvm_k_get(selected, "base_offsets"), target);
            if (!selected) {
                *error = "RTTI target is not a base of the receiver";
                goto fail;
            }
        }
        record = mlvm_k_clone(selected);
        mlvm_k_free(result);
        result = record;
    }
    free(names);
    return result;
invalid:
    *error = "invalid class hierarchy, cycle, or base offset overflow";
fail:
    free(names);
    mlvm_k_free(record);
    mlvm_k_free(result);
    return NULL;
}

#endif
