#ifndef MLVM_INTERP_EVAL_H
#define MLVM_INTERP_EVAL_H

/* The evaluator and CPS operations share a serializable trampoline. Tasks
 * describe the next reduction; values and lexical scopes are separate
 * stacks. Fuel counts every transition, including loop iterations. */
typedef struct {
    mlvm_k_value *scopes, *tasks, *values;
    long long fuel;
    const char **error;
} mlvm_interp_eval;

static inline int mlvm_interp_eval_task(mlvm_interp_eval *machine, const char *action,
                                        const char *field, const mlvm_k_value *data)
{
    mlvm_k_value *task;
    if (machine->tasks->as.array.len >= 65536) {
        *machine->error = "continuation stack limit exceeded";
        return 0;
    }
    task = mlvm_value_object_field("action", mlvm_k_string(action));
    if (field && !mlvm_k_put(task, field, mlvm_k_clone(data))) {
        mlvm_k_free(task);
        return 0;
    }
    return mlvm_k_push(machine->tasks, task);
}

static inline mlvm_k_value *mlvm_interp_eval_pop(mlvm_k_value *stack)
{
    if (!stack->as.array.len) return NULL;
    return stack->as.array.items[--stack->as.array.len];
}

static inline int mlvm_interp_eval_push(mlvm_interp_eval *machine, mlvm_k_value *value)
{
    if (machine->values->as.array.len < 65536) return mlvm_k_push(machine->values, value);
    *machine->error = "evaluation value stack limit exceeded";
    mlvm_k_free(value);
    return 0;
}

static inline int mlvm_interp_eval_call(mlvm_interp_eval *machine, const mlvm_k_value *node)
{
    const char *op = mlvm_value_name(mlvm_k_get(node, "op"));
    const mlvm_k_value *items = mlvm_k_get(node, "items"), *condition, *value, *name;
    size_t i;
    if (!op) return 0;
    if (!strcmp(op, "literal")) return mlvm_interp_eval_push(machine, mlvm_k_clone(mlvm_k_get(node, "value")));
    if (!strcmp(op, "var")) {
        const char *variable = mlvm_value_name(mlvm_k_get(node, "name"));
        value = variable ? mlvm_interp_scope_find(machine->scopes, variable) : NULL;
        if (!value) {
            *machine->error = "unbound lexical variable";
            return 0;
        }
        return mlvm_interp_eval_push(machine, mlvm_k_clone(value));
    }
    if (!strcmp(op, "binary")) {
        return mlvm_interp_eval_task(machine, "binary", "op", mlvm_k_get(node, "operator")) &&
               mlvm_interp_eval_task(machine, "eval", "node", mlvm_k_get(node, "right")) &&
               mlvm_interp_eval_task(machine, "eval", "node", mlvm_k_get(node, "left"));
    }
    if (!strcmp(op, "if") || !strcmp(op, "while")) {
        condition = mlvm_k_get(node, "condition");
        return mlvm_interp_eval_task(machine, op, "node", node) &&
               mlvm_interp_eval_task(machine, "eval", "node", condition);
    }
    if (!strcmp(op, "let") || !strcmp(op, "set")) {
        name = mlvm_k_get(node, "name");
        value = mlvm_k_get(node, "value");
        return mlvm_interp_eval_task(machine, op, "name", name) &&
               mlvm_interp_eval_task(machine, "eval", "node", value);
    }
    if (!strcmp(op, "block") || !strcmp(op, "sequence")) {
        if (!mlvm_value_kind(items, MLVM_K_ARRAY) || items->as.array.len > 65536) return 0;
        if (!strcmp(op, "block")) {
            if (machine->scopes->as.array.len >= 4096 ||
                !mlvm_k_push(machine->scopes, mlvm_k_new(MLVM_K_OBJECT)) ||
                !mlvm_interp_eval_task(machine, "leave_scope", NULL, NULL)) return 0;
        }
        if (!items->as.array.len) return mlvm_interp_eval_push(machine, mlvm_k_new(MLVM_K_NULL));
        for (i = items->as.array.len; i; --i) {
            if (i != items->as.array.len && !mlvm_interp_eval_task(machine, "drop", NULL, NULL)) return 0;
            if (!mlvm_interp_eval_task(machine, "eval", "node", items->as.array.items[i - 1])) return 0;
        }
        return 1;
    }
    if (!strcmp(op, "array") || !strcmp(op, "tail_call") || !strcmp(op, "tail_transfer")) {
        mlvm_k_value *count;
        if (!mlvm_value_kind(items, MLVM_K_ARRAY) || items->as.array.len > 65536) return 0;
        if (strcmp(op, "array") &&
            !mlvm_interp_eval_task(machine, "tail_call", "callee", mlvm_k_get(node, "callee"))) return 0;
        count = mlvm_k_integer((long long)items->as.array.len);
        if (!count) return 0;
        i = (size_t)mlvm_interp_eval_task(machine, "collect", "count", count);
        mlvm_k_free(count);
        if (!i) return 0;
        for (i = items->as.array.len; i; --i)
            if (!mlvm_interp_eval_task(machine, "eval", "node", items->as.array.items[i - 1])) return 0;
        return 1;
    }
    return 0;
}

static inline int mlvm_interp_eval_action(mlvm_interp_eval *machine, const mlvm_k_value *task,
                                           const char *action)
{
    const mlvm_k_value *node = mlvm_k_get(task, "node"), *arm;
    const char *name;
    mlvm_k_value *value = NULL, *lhs = NULL, *scope, *array = NULL;
    long long integer, count;
    size_t i;
    int ok = 0, truth;
    if (!strcmp(action, "eval")) return mlvm_interp_eval_call(machine, node);
    if (!strcmp(action, "leave_scope")) {
        if (machine->scopes->as.array.len <= 1) return 0;
        mlvm_k_free(mlvm_interp_eval_pop(machine->scopes));
        return 1;
    }
    if (!strcmp(action, "collect")) {
        if (!mlvm_value_nat(mlvm_k_get(task, "count"), &count) ||
            (unsigned long long)count > machine->values->as.array.len) return 0;
        i = machine->values->as.array.len - (size_t)count;
        array = mlvm_value_array_copy(machine->values, i, machine->values->as.array.len);
        while (machine->values->as.array.len > i) mlvm_k_free(mlvm_interp_eval_pop(machine->values));
        return mlvm_interp_eval_push(machine, array);
    }
    value = mlvm_interp_eval_pop(machine->values);
    if (!value) return 0;
    if (!strcmp(action, "drop")) {
        ok = 1;
    } else if (!strcmp(action, "binary")) {
        name = mlvm_value_name(mlvm_k_get(task, "op"));
        lhs = mlvm_interp_eval_pop(machine->values);
        ok = name && mlvm_value_kind(lhs, MLVM_K_INTEGER) && mlvm_value_kind(value, MLVM_K_INTEGER) &&
            mlvm_interp_binary(name, lhs->as.integer, value->as.integer, &integer, machine->error) &&
            mlvm_interp_eval_push(machine, mlvm_k_integer(integer));
    } else if (!strcmp(action, "if") || !strcmp(action, "while")) {
        if (mlvm_value_kind(value, MLVM_K_BOOL)) truth = value->as.boolean;
        else if (mlvm_value_kind(value, MLVM_K_INTEGER)) truth = value->as.integer != 0;
        else goto done;
        if (!strcmp(action, "if")) {
            arm = mlvm_k_get(node, truth ? "then" : "else");
            ok = arm ? mlvm_interp_eval_task(machine, "eval", "node", arm) :
                       mlvm_interp_eval_push(machine, mlvm_k_new(MLVM_K_NULL));
        } else if (truth) {
            ok = mlvm_interp_eval_task(machine, "eval", "node", node) &&
                 mlvm_interp_eval_task(machine, "drop", NULL, NULL) &&
                 mlvm_interp_eval_task(machine, "eval", "node", mlvm_k_get(node, "body"));
        } else {
            ok = mlvm_interp_eval_push(machine, mlvm_k_new(MLVM_K_NULL));
        }
    } else if (!strcmp(action, "let") || !strcmp(action, "set")) {
        name = mlvm_value_name(mlvm_k_get(task, "name"));
        if (!name) goto done;
        i = machine->scopes->as.array.len;
        if (!i) goto done;
        scope = machine->scopes->as.array.items[--i];
        if (!strcmp(action, "let")) {
            if (mlvm_k_get(scope, name)) goto done;
        } else {
            while (i && !mlvm_k_get(scope, name)) scope = machine->scopes->as.array.items[--i];
            if (!mlvm_k_get(scope, name)) goto done;
        }
        ok = mlvm_k_put(scope, name, mlvm_k_clone(value)) &&
            mlvm_interp_eval_push(machine, mlvm_k_clone(value));
    } else if (!strcmp(action, "tail_call")) {
        name = mlvm_value_name(mlvm_k_get(task, "callee"));
        if (!name || !mlvm_value_kind(value, MLVM_K_ARRAY)) goto done;
        array = mlvm_value_object_field("tail_target", mlvm_k_string(name));
        if (mlvm_k_put(array, "arguments", mlvm_k_clone(value)))
            ok = mlvm_interp_eval_push(machine, array);
        else mlvm_k_free(array);
    }
done:
    mlvm_k_free(lhs);
    mlvm_k_free(value);
    return ok;
}

static inline int mlvm_interp_eval_step(mlvm_interp_eval *machine)
{
    mlvm_k_value *task;
    const char *action;
    int success;
    if (!machine->fuel) {
        *machine->error = "evaluation fuel exhausted";
        return 0;
    }
    --machine->fuel;
    task = mlvm_interp_eval_pop(machine->tasks);
    action = mlvm_value_name(mlvm_k_get(task, "action"));
    success = action && mlvm_interp_eval_action(machine, task, action);
    mlvm_k_free(task);
    if (!success && !*machine->error) *machine->error = "invalid AST node, continuation, or operand";
    return success;
}

static inline mlvm_k_value *mlvm_interp_evaluate(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *continuation = mlvm_k_get(input, "continuation"), *source;
    const mlvm_k_value *scopes, *tasks, *values, *node = mlvm_k_get(input, "ast"), *value;
    const char *name;
    mlvm_interp_eval machine = {NULL, NULL, NULL, 0, error};
    mlvm_k_value *result = NULL;
    long long budget;
    size_t i;
    int step = !strcmp(op, "trampoline_step") || !strcmp(op, "reduce_node");
    int build = !strcmp(op, "build_continuation");
    int apply = !strcmp(op, "apply_continuation"), statement = !strcmp(op, "exec_statement");
    (void)options;
    (void)ctx;
    source = continuation ? continuation : input;
    scopes = mlvm_k_get(source, "scopes");
    tasks = mlvm_k_get(source, "tasks");
    values = mlvm_k_get(source, "values");
    if ((!node && !tasks && strcmp(op, "lookup_scoped")) ||
        (scopes && (!mlvm_value_kind(scopes, MLVM_K_ARRAY) || scopes->as.array.len > 4096)) ||
        (tasks && (!mlvm_value_kind(tasks, MLVM_K_ARRAY) || tasks->as.array.len > 65536)) ||
        (values && (!mlvm_value_kind(values, MLVM_K_ARRAY) || values->as.array.len > 65536)) ||
        !mlvm_value_optional_nat(source, "fuel", 100000, &machine.fuel) ||
        !mlvm_value_optional_nat(input, "fuel", machine.fuel, &budget))
        return mlvm_value_error(error, "invalid evaluation input or continuation");
    if (budget < machine.fuel) machine.fuel = budget;
    for (i = 0; scopes && i < scopes->as.array.len; ++i)
        if (!mlvm_value_kind(scopes->as.array.items[i], MLVM_K_OBJECT))
            return mlvm_value_error(error, "invalid lexical scope");
    if (!strcmp(op, "lookup_scoped")) {
        name = mlvm_value_name(mlvm_k_get(input, "name"));
        value = scopes && name ? mlvm_interp_scope_find(scopes, name) : NULL;
        if (!value) return mlvm_value_error(error, "unbound lexical variable");
        return mlvm_k_clone(value);
    }
    machine.scopes = scopes ? mlvm_k_clone(scopes) : mlvm_k_new(MLVM_K_ARRAY);
    machine.tasks = tasks ? mlvm_k_clone(tasks) : mlvm_k_new(MLVM_K_ARRAY);
    machine.values = values ? mlvm_k_clone(values) : mlvm_k_new(MLVM_K_ARRAY);
    if (!machine.scopes || !machine.tasks || !machine.values ||
        (!machine.scopes->as.array.len && !mlvm_k_push(machine.scopes, mlvm_k_new(MLVM_K_OBJECT)))) goto done;
    if (node && !mlvm_interp_eval_task(&machine, "eval", "node", node)) goto done;
    if (apply && (value = mlvm_k_get(input, "argument")) &&
        !mlvm_interp_eval_push(&machine, mlvm_k_clone(value))) goto done;
    if (!build) {
        while (machine.tasks->as.array.len) {
            if (!mlvm_interp_eval_step(&machine)) goto done;
            if (step) break;
        }
    }
    if (!build && !machine.tasks->as.array.len && machine.values->as.array.len != 1) {
        *error = "completed continuation did not yield exactly one value";
        goto done;
    }
    if (step || build || apply || statement || !strcmp(op, "run_cps")) {
        result = mlvm_value_object_field("done", mlvm_k_bool(!machine.tasks->as.array.len));
        if (!mlvm_k_put(result, "fuel", mlvm_k_integer(machine.fuel)) ||
            !mlvm_k_put(result, "scopes", mlvm_k_clone(machine.scopes)) ||
            !mlvm_k_put(result, "tasks", mlvm_k_clone(machine.tasks)) ||
            !mlvm_k_put(result, "values", mlvm_k_clone(machine.values))) goto fail;
        if (!machine.tasks->as.array.len && machine.values->as.array.len == 1 &&
            !mlvm_k_put(result, "value", mlvm_k_clone(machine.values->as.array.items[0]))) goto fail;
    } else if (machine.values->as.array.len == 1) {
        result = mlvm_k_clone(machine.values->as.array.items[0]);
    } else {
        *error = "evaluation did not yield exactly one value";
    }
    goto done;
fail:
    mlvm_k_free(result);
    result = NULL;
done:
    mlvm_k_free(machine.scopes);
    mlvm_k_free(machine.tasks);
    mlvm_k_free(machine.values);
    return result;
}

#endif
