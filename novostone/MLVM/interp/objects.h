#ifndef MLVM_INTERP_OBJECTS_H
#define MLVM_INTERP_OBJECTS_H

#include "../runtime/inline_cache.h"
#include <stdint.h>

/* Two low tag bits encode aligned address/handle (0), signed 62-bit integer
 * (1), Boolean (2), and null (3). A pointer is an opaque aligned integer;
 * interpreting or dereferencing it remains the embedding host's job. */
static inline mlvm_k_value *mlvm_interp_tags(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *value = mlvm_k_get(input, "value"), *word = mlvm_k_get(input, "tagged");
    const mlvm_k_value *requested = mlvm_k_get(input, "tag");
    const char *tag;
    const char *tags[] = {"pointer", "integer", "bool", "null"};
    long long number;
    unsigned kind;
    (void)options;
    (void)ctx;
    if (!strcmp(op, "tag_immediate")) {
        if (mlvm_value_kind(value, MLVM_K_BOOL)) return mlvm_k_integer(value->as.boolean ? 6 : 2);
        if (mlvm_value_kind(value, MLVM_K_NULL)) return mlvm_k_integer(3);
        if (!mlvm_value_kind(value, MLVM_K_INTEGER) || value->as.integer < INT64_MIN / 4 ||
            value->as.integer > INT64_MAX / 4)
            return mlvm_value_error(error, "immediate must be a signed 62-bit integer, Boolean, or null");
        return mlvm_k_integer(value->as.integer * 4 + 1);
    }
    if (!strcmp(op, "tag_pointer")) {
        if (!value) value = mlvm_k_get(input, "pointer");
        if (!mlvm_value_kind(value, MLVM_K_INTEGER) || (value->as.integer % 4) != 0)
            return mlvm_value_error(error, "pointer handle must be a four-byte aligned integer");
        return mlvm_k_clone(value);
    }
    if (!mlvm_value_kind(word, MLVM_K_INTEGER)) return mlvm_value_error(error, "expected a tagged word");
    number = word->as.integer;
    kind = (unsigned)((uint64_t)number & 3);
    if ((kind == 2 && number != 2 && number != 6) || (kind == 3 && number != 3))
        return mlvm_value_error(error, "tagged word has a malformed payload");
    if (!strcmp(op, "check_tag")) {
        if (!requested) return mlvm_k_string(tags[kind]);
        tag = mlvm_value_name(requested);
        if (!tag) return mlvm_value_error(error, "expected a tag name");
        return mlvm_k_bool(!strcmp(tag, tags[kind]));
    }
    if (requested && (!(tag = mlvm_value_name(requested)) || strcmp(tag, tags[kind])))
        return mlvm_value_error(error, "tag does not match expected value kind");
    switch (kind) {
    case 0: return mlvm_k_clone(word);
    case 1: return mlvm_k_integer((number - 1) / 4);
    case 2: return mlvm_k_bool(number == 6);
    default: return mlvm_k_new(MLVM_K_NULL);
    }
}

static inline mlvm_k_value *mlvm_interp_object_model(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *boxed = mlvm_k_get(input, "boxed"), *value = mlvm_k_get(input, "value");
    const mlvm_k_value *instance = mlvm_k_get(input, "instance"), *fields = mlvm_k_get(input, "fields");
    const mlvm_k_value *overrides = mlvm_k_get(input, "initializers");
    const char *type = mlvm_value_name(mlvm_k_get(input, "type"));
    const char *actual, *field;
    mlvm_k_value *result, *copy;
    size_t i;
    (void)options;
    (void)ctx;
    if (!strcmp(op, "box_value")) {
        if (!value || (!type && mlvm_k_get(input, "type")))
            return mlvm_value_error(error, "boxing requires a value and optional type name");
        result = mlvm_value_object_field("type", mlvm_k_string(type ? type : mlvm_k_type(value)));
        if (mlvm_k_put(result, "value", mlvm_k_clone(value))) return result;
        mlvm_k_free(result);
        return NULL;
    }
    if (!strcmp(op, "unbox_value")) {
        actual = mlvm_value_name(mlvm_k_get(boxed, "type"));
        value = mlvm_k_get(boxed, "value");
        if (!actual || !value || (mlvm_k_get(input, "type") && (!type || strcmp(type, actual))))
            return mlvm_value_error(error, "malformed box or mismatched type");
        return mlvm_k_clone(value);
    }
    if (!strcmp(op, "read_field")) {
        field = mlvm_value_name(mlvm_k_get(input, "field"));
        value = mlvm_k_get(mlvm_k_get(instance, "fields"), field);
        if (!value) return mlvm_value_error(error, "field is not defined on the instance");
        return mlvm_k_clone(value);
    }
    if (!type || (fields && !mlvm_value_kind(fields, MLVM_K_OBJECT)) ||
        (overrides && !mlvm_value_kind(overrides, MLVM_K_OBJECT)))
        return mlvm_value_error(error, "expected instance type and field/default maps");
    for (i = 0; overrides && i < overrides->as.object.len; ++i)
        if (!mlvm_k_get(fields, overrides->as.object.keys[i]))
            return mlvm_value_error(error, "initializer names an undeclared field");
    result = mlvm_value_object_field("type", mlvm_k_string(type));
    copy = fields ? mlvm_k_clone(fields) : mlvm_k_new(MLVM_K_OBJECT);
    if (!mlvm_k_put(result, "fields", copy)) goto fail;
    for (i = 0; overrides && i < overrides->as.object.len; ++i)
        if (!mlvm_k_put(copy, overrides->as.object.keys[i], mlvm_k_clone(overrides->as.object.values[i])))
            goto fail;
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_value *mlvm_interp_mono_cache(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload), *hit;
    mlvm_k_value *result, *probe;
    (void)options;
    (void)ctx;
    if (strcmp(op, "handle_miss")) return mlvm_runtime_cache_update(op, input, NULL, 0, error);
    probe = mlvm_runtime_cache_update("guard_shape", input, NULL, 0, error);
    if (!probe) return NULL;
    hit = probe;
    result = mlvm_value_object_field("hit", probe);
    if (!result) return NULL;
    if (!mlvm_k_put(result, "cache", hit->as.boolean ? mlvm_k_clone(mlvm_k_get(input, "cache")) :
            mlvm_runtime_cache_update("fill_cache", input, NULL, 0, error))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

static inline mlvm_k_value *mlvm_interp_poly_cache(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    (void)options;
    (void)ctx;
    return mlvm_runtime_cache_update(op, mlvm_value_input(payload), NULL, 1, error);
}

#endif
