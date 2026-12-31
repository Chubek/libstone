#ifndef MLVM_INTERP_TAIL_H
#define MLVM_INTERP_TAIL_H

static inline int mlvm_interp_tail_site(const mlvm_k_value *program, size_t index)
{
    const mlvm_k_value *call = program->as.array.items[index], *ret, *result;
    const char *op = mlvm_interp_instruction_op(call);
    if (!op) return 0;
    if (!strcmp(op, "tail_call")) return 1;
    if (strcmp(op, "call") || index + 1 == program->as.array.len ||
        !(result = mlvm_k_get(call, "result"))) return 0;
    ret = program->as.array.items[index + 1];
    op = mlvm_interp_instruction_op(ret);
    return op && !strcmp(op, "return") && mlvm_value_equal(result, mlvm_k_get(ret, "value"));
}

static inline mlvm_k_value *mlvm_interp_run_tail(const mlvm_k_value *input, const char **error)
{
    const mlvm_k_value *functions = mlvm_k_get(input, "functions");
    const mlvm_k_value *args = mlvm_k_get(input, "arguments"), *function, *params, *node, *value;
    const char *target = mlvm_value_name(mlvm_k_get(input, "entry")), *param, *next;
    mlvm_k_value *state = NULL, *run = NULL, *result = NULL, *locals, *scopes, *prior = NULL;
    size_t i;
    long long budget, calls = 0;
    if (!mlvm_value_kind(functions, MLVM_K_OBJECT) || !target ||
        !mlvm_value_optional_nat(input, "fuel", 100000, &budget))
        return mlvm_value_error(error, "expected a function table, entry, arguments, and optional fuel");
    for (;;) {
        function = mlvm_k_get(functions, target);
        params = mlvm_k_get(function, "params");
        node = mlvm_k_get(function, "body");
        if (!node || !mlvm_value_kind(params, MLVM_K_ARRAY) || !mlvm_value_kind(args, MLVM_K_ARRAY) ||
            params->as.array.len != args->as.array.len || params->as.array.len > 4096) goto invalid;
        state = mlvm_value_object_field("ast", mlvm_k_clone(node));
        scopes = mlvm_k_new(MLVM_K_ARRAY);
        if (!mlvm_k_put(state, "fuel", mlvm_k_integer(budget))) {
            mlvm_k_free(scopes);
            goto done;
        }
        if (!mlvm_k_put(state, "scopes", scopes)) goto done;
        locals = mlvm_k_new(MLVM_K_OBJECT);
        if (!mlvm_k_push(scopes, locals)) goto done;
        for (i = 0; i < params->as.array.len; ++i) {
            param = mlvm_value_name(params->as.array.items[i]);
            if (!param || mlvm_k_get(locals, param)) goto invalid;
            if (!mlvm_k_put(locals, param, mlvm_k_clone(args->as.array.items[i]))) goto done;
        }
        run = mlvm_interp_evaluate("run_cps", state, NULL, NULL, error);
        if (!run) goto done;
        mlvm_k_free(state);
        state = NULL;
        value = mlvm_k_get(run, "value");
        if (!value || !mlvm_value_nat(mlvm_k_get(run, "fuel"), &budget)) goto invalid;
        next = mlvm_value_name(mlvm_k_get(value, "tail_target"));
        if (!next) {
            result = mlvm_value_object_field("value", mlvm_k_clone(value));
            if (!mlvm_k_put(result, "tail_calls", mlvm_k_integer(calls)) ||
                !mlvm_k_put(result, "fuel", mlvm_k_integer(budget))) {
                mlvm_k_free(result);
                result = NULL;
            }
            goto done;
        }
        mlvm_k_free(prior);
        prior = run;
        run = NULL;
        target = next;
        args = mlvm_k_get(value, "arguments");
        ++calls;
    }
invalid:
    *error = "invalid tail target, parameters, argument count, or body";
done:
    mlvm_k_free(prior);
    mlvm_k_free(run);
    mlvm_k_free(state);
    return result;
}

static inline int mlvm_interp_convert_tail_body(mlvm_k_value *node, size_t depth)
{
    const char *op = mlvm_value_name(mlvm_k_get(node, "op"));
    mlvm_k_value *items;
    if (!op || depth >= 4096) return 0;
    if (!strcmp(op, "tail_call")) {
        return mlvm_value_name(mlvm_k_get(node, "callee")) &&
               mlvm_value_kind(mlvm_k_get(node, "items"), MLVM_K_ARRAY) &&
               mlvm_k_put(node, "op", mlvm_k_string("tail_transfer"));
    }
    if (!strcmp(op, "if")) {
        items = (mlvm_k_value *)mlvm_k_get(node, "else");
        return mlvm_interp_convert_tail_body((mlvm_k_value *)mlvm_k_get(node, "then"), depth + 1) &&
               (!items || mlvm_interp_convert_tail_body(items, depth + 1));
    }
    if (!strcmp(op, "block") || !strcmp(op, "sequence")) {
        items = (mlvm_k_value *)mlvm_k_get(node, "items");
        return mlvm_value_kind(items, MLVM_K_ARRAY) && (!items->as.array.len ||
            mlvm_interp_convert_tail_body(items->as.array.items[items->as.array.len - 1], depth + 1));
    }
    return 1;
}

static inline mlvm_k_value *mlvm_interp_tail(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *program = mlvm_k_get(input, "program"), *frame = mlvm_k_get(input, "frame");
    const mlvm_k_value *args = mlvm_k_get(input, "arguments"), *call, *callee;
    const mlvm_k_value *functions = mlvm_k_get(input, "functions");
    mlvm_k_value *result, *copy = NULL, *converted;
    long long index, target;
    size_t i;
    (void)options;
    (void)ctx;
    if (!strcmp(op, "run_tail_sequence")) return mlvm_interp_run_tail(input, error);
    if (!strcmp(op, "reuse_caller_frame")) {
        if (!mlvm_value_kind(frame, MLVM_K_OBJECT) || !mlvm_value_kind(args, MLVM_K_ARRAY) ||
            !mlvm_value_name(mlvm_k_get(input, "callee")) ||
            !mlvm_value_nat(mlvm_k_get(input, "entry"), &target))
            return mlvm_value_error(error, "tail transfer requires caller frame, callee, entry and arguments");
        result = mlvm_k_clone(frame);
        if (mlvm_k_put(result, "function", mlvm_k_clone(mlvm_k_get(input, "callee"))) &&
            mlvm_k_put(result, "arguments", mlvm_k_clone(args)) &&
            mlvm_k_put(result, "pc", mlvm_k_integer(target)) &&
            mlvm_k_put(result, "locals", mlvm_k_new(MLVM_K_OBJECT)) &&
            mlvm_k_put(result, "stack", mlvm_k_new(MLVM_K_ARRAY))) return result;
        mlvm_k_free(result);
        return NULL;
    }
    if (!strcmp(op, "convert_to_loop") && functions) {
        if (!mlvm_value_kind(functions, MLVM_K_OBJECT) || functions->as.object.len > 4096)
            return mlvm_value_error(error, "tail conversion requires a bounded function table");
        result = mlvm_k_clone(input);
        if (!result) return NULL;
        converted = (mlvm_k_value *)mlvm_k_get(result, "functions");
        for (i = 0; i < converted->as.object.len; ++i) {
            copy = (mlvm_k_value *)mlvm_k_get(converted->as.object.values[i], "body");
            if (!mlvm_interp_convert_tail_body(copy, 0)) {
                mlvm_k_free(result);
                return mlvm_value_error(error, "malformed or over-deep tail function body");
            }
        }
        return result;
    }
    if (!mlvm_value_kind(program, MLVM_K_ARRAY))
        return mlvm_value_error(error, "tail analysis requires a program array");
    if (!strcmp(op, "detect_tail_position")) {
        if (!mlvm_value_nat(mlvm_k_get(input, "pc"), &index) || (unsigned long long)index >= program->as.array.len)
            return mlvm_value_error(error, "tail call site is out of bounds");
        return mlvm_k_bool(mlvm_interp_tail_site(program, (size_t)index));
    }
    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!result) return NULL;
    for (i = 0; i < program->as.array.len; ++i) {
        call = program->as.array.items[i];
        copy = mlvm_k_clone(call);
        if (!copy) goto fail;
        if (mlvm_interp_tail_site(program, i)) {
            callee = mlvm_k_get(call, "callee");
            if (!mlvm_value_name(callee) || !mlvm_value_kind(mlvm_k_get(call, "arguments"), MLVM_K_ARRAY)) {
                *error = "tail call is missing callee or arguments";
                goto fail;
            }
            if (!mlvm_k_put(copy, "operation", mlvm_k_string("tail_transfer"))) goto fail;
        }
        if (!mlvm_k_array_append(result, copy)) goto fail;
        copy = NULL;
    }
    return mlvm_value_object_field("program", result);
fail:
    mlvm_k_free(copy);
    mlvm_k_free(result);
    return NULL;
}

#endif
