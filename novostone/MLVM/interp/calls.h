#ifndef MLVM_INTERP_CALLS_H
#define MLVM_INTERP_CALLS_H

#include "../runtime/execute.h"

/* An embedding C caller may pass this context to mlvm_interp_native as the
 * executor override for a catalog kernel. The provider owns its context,
 * borrows the typed argument array for the call, and returns an owned value.
 * The ordinary catalog uses the in-process arithmetic/collection provider. */
typedef struct {
    mlvm_k_value *(*invoke)(void *, const char *, const mlvm_k_value *, const char **);
    void *context;
} mlvm_interp_native_provider;

static inline mlvm_k_value *mlvm_interp_core_call(const char *target, const mlvm_k_value *args,
                                                 const char **error)
{
    const mlvm_k_value *arg = args->as.array.len ? args->as.array.items[0] : NULL;
    const mlvm_k_value *idx;
    long long value;
    size_t size;
    if (!strcmp(target, "identity") && args->as.array.len == 1) return mlvm_k_clone(arg);
    if (!strcmp(target, "length") && args->as.array.len == 1) {
        if (arg->kind == MLVM_K_STRING) size = strlen(arg->as.string);
        else if (arg->kind == MLVM_K_ARRAY) size = arg->as.array.len;
        else if (arg->kind == MLVM_K_OBJECT) size = arg->as.object.len;
        else return mlvm_value_error(error, "length expects a string, array, or object");
        return mlvm_k_integer((long long)size);
    }
    if (!strcmp(target, "array_get") && args->as.array.len == 2) {
        idx = args->as.array.items[1];
        if (!mlvm_value_kind(arg, MLVM_K_ARRAY) || !mlvm_value_nat(idx, &value) ||
            (unsigned long long)value >= arg->as.array.len)
            return mlvm_value_error(error, "invalid array or array index");
        return mlvm_k_clone(arg->as.array.items[value]);
    }
    if (!strcmp(target, "field_get") && args->as.array.len == 2) {
        const char *field = mlvm_value_name(args->as.array.items[1]);
        const mlvm_k_value *found = mlvm_k_get(mlvm_k_get(arg, "fields"), field);
        if (!found) return mlvm_value_error(error, "unknown instance field");
        return mlvm_k_clone(found);
    }
    if (args->as.array.len == 2 && mlvm_value_kind(arg, MLVM_K_INTEGER) &&
        mlvm_value_kind(args->as.array.items[1], MLVM_K_INTEGER)) {
        if (!mlvm_interp_binary(target, arg->as.integer, args->as.array.items[1]->as.integer, &value, error))
            return NULL;
        return mlvm_k_integer(value);
    }
    return mlvm_value_error(error, "unknown host routine or incompatible arguments");
}

static inline int mlvm_interp_call_signature(const mlvm_k_value *record, long long *min, long long *max)
{
    const mlvm_k_value *types = mlvm_k_get(record, "params");
    const char *type;
    size_t i;
    if (!mlvm_value_kind(record, MLVM_K_OBJECT) || !mlvm_value_name(mlvm_k_get(record, "target"))) return 0;
    if (types) {
        if (!mlvm_value_kind(types, MLVM_K_ARRAY) || types->as.array.len > 4096) return 0;
        for (i = 0; i < types->as.array.len; ++i) {
            type = mlvm_value_name(types->as.array.items[i]);
            if (!type || (strcmp(type, "*") && strcmp(type, "null") && strcmp(type, "bool") &&
                strcmp(type, "int") && strcmp(type, "float") && strcmp(type, "str") &&
                strcmp(type, "list") && strcmp(type, "dict"))) return 0;
        }
        *min = *max = (long long)types->as.array.len;
        return 1;
    }
    return mlvm_value_optional_nat(record, "arity", 0, min) &&
           mlvm_value_optional_nat(record, "max_arity", *min, max) && *min <= *max && *max <= 4096;
}

static inline mlvm_k_value *mlvm_interp_call_dispatch(const char *op, const mlvm_k_value *payload,
    const mlvm_interp_native_provider *provider, int native, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *table = mlvm_k_get(input, native ? "natives" : "builtins");
    const mlvm_k_value *args = mlvm_k_get(input, "arguments"), *arity = mlvm_k_get(input, "arity");
    const mlvm_k_value *binding, *params;
    const char *name = mlvm_value_name(mlvm_k_get(input, "name")), *type, *target;
    long long min, max, count;
    size_t i;
    mlvm_k_value *result;
    int register_call = !strcmp(op, "register_native") || !strcmp(op, "register_builtin");
    if (native && !strcmp(op, "propagate_native_error")) {
        const mlvm_k_value *failure = mlvm_k_get(input, "error");
        const char *message = mlvm_value_name(mlvm_k_get(failure, "message"));
        const char *code = mlvm_value_name(mlvm_k_get(failure, "code"));
        if (!message) return mlvm_value_error(error, "native error requires a message");
        result = mlvm_value_object_field("type", mlvm_k_string("NativeError"));
        if (mlvm_k_put(result, "message", mlvm_k_string(message)) &&
            mlvm_k_put(result, "code", mlvm_k_string(code ? code : "native-error"))) return result;
        mlvm_k_free(result);
        return NULL;
    }
    if (!name || (table && !mlvm_value_kind(table, MLVM_K_OBJECT)))
        return mlvm_value_error(error, "expected a callable name and a valid binding table");
    binding = register_call ? mlvm_k_get(input, "binding") : mlvm_k_get(table, name);
    if (!strcmp(op, "fallback_slowpath") && mlvm_k_get(input, "fallback"))
        binding = mlvm_k_get(input, "fallback");
    if (!mlvm_interp_call_signature(binding, &min, &max))
        return mlvm_value_error(error, "unknown callable or invalid signature");
    if (register_call) {
        if (mlvm_k_get(table, name)) return mlvm_value_error(error, "callable is already registered");
        result = table ? mlvm_k_clone(table) : mlvm_k_new(MLVM_K_OBJECT);
        if (mlvm_k_put(result, name, mlvm_k_clone(binding)))
            return mlvm_value_object_field(native ? "natives" : "builtins", result);
        mlvm_k_free(result);
        return NULL;
    }
    if (mlvm_value_kind(args, MLVM_K_ARRAY) && args->as.array.len <= LLONG_MAX)
        count = (long long)args->as.array.len;
    else if (strcmp(op, "check_arity") || args || !mlvm_value_nat(arity, &count))
        return mlvm_value_error(error, "a call needs an argument array");
    if (!strcmp(op, "check_arity")) return mlvm_k_bool(count >= min && count <= max);
    if (count < min || count > max) return mlvm_value_error(error, "call arity mismatch");
    params = mlvm_k_get(binding, "params");
    for (i = 0; params && i < params->as.array.len; ++i) {
        type = params->as.array.items[i]->as.string;
        const mlvm_k_value *argument = args->as.array.items[i];
        if (strcmp(type, "*") && strcmp(type, argument->kind == MLVM_K_NULL ? "null" : mlvm_k_type(argument)))
            return mlvm_value_error(error, "call argument type mismatch");
    }
    if (!strcmp(op, "marshal_arguments")) return mlvm_value_object_field("arguments", mlvm_k_clone(args));
    target = mlvm_value_name(mlvm_k_get(binding, "target"));
    if (provider && provider->invoke) return provider->invoke(provider->context, target, args, error);
    return mlvm_interp_core_call(target, args, error);
}

static inline mlvm_k_value *mlvm_interp_builtin(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    (void)options;
    (void)ctx;
    return mlvm_interp_call_dispatch(op, payload, NULL, 0, error);
}

static inline mlvm_k_value *mlvm_interp_native(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    (void)options;
    return mlvm_interp_call_dispatch(op, payload, (const mlvm_interp_native_provider *)ctx, 1, error);
}

static inline mlvm_k_value *mlvm_interp_method(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *classes = mlvm_k_get(input, "classes"), *bound = mlvm_k_get(input, "bound");
    const mlvm_k_value *instance = mlvm_k_get(input, "instance"), *entry, *base;
    const mlvm_k_value *args = mlvm_k_get(input, "arguments"), *method;
    const char *receiver = mlvm_value_name(mlvm_k_get(input, "receiver")), *target;
    mlvm_k_value *result, *copy, *resolved;
    size_t i, depth = 0;
    if (!strcmp(op, "call_bound")) {
        method = mlvm_k_get(bound, "implementation");
        target = mlvm_value_name(method);
        instance = mlvm_k_get(bound, "instance");
        if (!target || !instance || !mlvm_value_kind(args, MLVM_K_ARRAY) || args->as.array.len > 4096)
            return mlvm_value_error(error, "bound call requires an instance, implementation, and arguments");
        copy = mlvm_k_new(MLVM_K_ARRAY);
        if (!mlvm_k_push(copy, mlvm_k_clone(instance))) goto fail_call;
        for (i = 0; i < args->as.array.len; ++i)
            if (!mlvm_k_push(copy, mlvm_k_clone(args->as.array.items[i]))) goto fail_call;
        result = mlvm_interp_core_call(target, copy, error);
        mlvm_k_free(copy);
        return result;
    }
    if (!strcmp(op, "lookup_method"))
        return mlvm_runtime_class_lookup("resolve_virtual", payload, options, ctx, error);
    if (!strcmp(op, "bind_method_slot")) {
        if (!instance || !receiver ||
            !mlvm_value_equal(mlvm_k_get(instance, "type"), mlvm_k_get(input, "receiver")))
            return mlvm_value_error(error, "binding requires an instance of the receiver type");
        resolved = mlvm_runtime_class_lookup("resolve_virtual", payload, options, ctx, error);
        if (!resolved) return NULL;
        result = mlvm_value_object_field("implementation", resolved);
        if (mlvm_k_put(result, "instance", mlvm_k_clone(instance))) return result;
        mlvm_k_free(result);
        return NULL;
    }
    if (!receiver || !mlvm_value_kind(classes, MLVM_K_OBJECT))
        return mlvm_value_error(error, "method order requires classes and a receiver");
    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!result) return NULL;
    while (receiver) {
        entry = mlvm_k_get(classes, receiver);
        if (depth++ == classes->as.object.len || !mlvm_value_kind(entry, MLVM_K_OBJECT)) goto invalid;
        if (!mlvm_k_push(result, mlvm_k_string(receiver))) goto fail;
        base = mlvm_k_get(entry, "base");
        if (!base || base->kind == MLVM_K_NULL) break;
        receiver = mlvm_value_name(base);
        if (!receiver) goto invalid;
    }
    return result;
invalid:
    *error = "invalid or cyclic method resolution order";
fail:
    mlvm_k_free(result);
    return NULL;
fail_call:
    mlvm_k_free(copy);
    return NULL;
}

#endif
