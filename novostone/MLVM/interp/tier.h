#ifndef MLVM_INTERP_TIER_H
#define MLVM_INTERP_TIER_H

/* State maps name destinations and their source slots. All entries are
 * resolved before exposing the new frame. */
static inline mlvm_k_value *mlvm_interp_transfer_slots(const mlvm_k_value *source,
    const mlvm_k_value *map, const char **error)
{
    const mlvm_k_value *value;
    const char *name;
    mlvm_k_value *result;
    size_t i;
    if (!mlvm_value_kind(source, MLVM_K_OBJECT) || !mlvm_value_kind(map, MLVM_K_OBJECT))
        return mlvm_value_error(error, "transfer requires source slots and a state map");
    result = mlvm_k_new(MLVM_K_OBJECT);
    if (!result) return NULL;
    for (i = 0; i < map->as.object.len; ++i) {
        name = mlvm_value_name(map->as.object.values[i]);
        value = mlvm_k_get(source, name);
        if (!value) {
            *error = "state map references an unknown slot";
            goto fail;
        }
        if (!mlvm_k_put(result, map->as.object.keys[i], mlvm_k_clone(value))) goto fail;
    }
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_value *mlvm_interp_deopt(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *compiled = mlvm_k_get(input, "compiled_frame");
    const mlvm_k_value *state_map = mlvm_k_get(input, "state_map"), *slots, *frame_template;
    const mlvm_k_value *frame = mlvm_k_get(input, "interpreter_frame");
    const mlvm_k_value *stack_map, *program;
    mlvm_k_value *result, *mapped, *stack;
    long long pc;
    size_t i;
    if (!strcmp(op, "resume_interpreted")) {
        if (!mlvm_value_kind(frame, MLVM_K_OBJECT))
            return mlvm_value_error(error, "resume requires a reconstructed interpreter frame");
        return mlvm_interp_stack_execute("step_frame", frame, options, ctx, error);
    }
    if (!strcmp(op, "flush_caches")) {
        if (!mlvm_value_kind(input, MLVM_K_OBJECT))
            return mlvm_value_error(error, "expected interpreter state");
        result = mlvm_k_clone(input);
        if (mlvm_k_put(result, "caches", mlvm_k_new(MLVM_K_OBJECT))) return result;
        mlvm_k_free(result);
        return NULL;
    }
    slots = mlvm_k_get(compiled, "slots");
    frame_template = mlvm_k_get(state_map, "frame");
    program = mlvm_k_get(frame_template, "program");
    stack_map = mlvm_k_get(state_map, "stack");
    if (!mlvm_value_kind(program, MLVM_K_ARRAY) || !mlvm_value_kind(stack_map, MLVM_K_ARRAY) ||
        !mlvm_value_nat(mlvm_k_get(frame_template, "pc"), &pc) ||
        (unsigned long long)pc > program->as.array.len)
        return mlvm_value_error(error, "invalid deoptimization frame template or stack map");
    mapped = mlvm_interp_transfer_slots(slots, mlvm_k_get(state_map, "locals"), error);
    if (!mapped) return NULL;
    result = mlvm_k_clone(frame_template);
    if (!mlvm_k_put(result, "locals", mapped)) goto fail;
    stack = mlvm_k_new(MLVM_K_ARRAY);
    if (!mlvm_k_put(result, "stack", stack)) goto fail;
    for (i = 0; i < stack_map->as.array.len; ++i) {
        const mlvm_k_value *value = mlvm_k_get(slots, mlvm_value_name(stack_map->as.array.items[i]));
        if (!mlvm_value_kind(value, MLVM_K_INTEGER)) {
            *error = "deoptimization stack map names an absent or non-integer slot";
            goto fail;
        }
        if (!mlvm_k_push(stack, mlvm_k_clone(value))) goto fail;
    }
    if (!strcmp(op, "bailout_to_interp") &&
        (!mlvm_k_put(result, "caches", mlvm_k_new(MLVM_K_OBJECT)) ||
         !mlvm_k_put(result, "tier", mlvm_k_string("interpreter")))) goto fail;
    return mlvm_value_object_field("interpreter_frame", result);
fail:
    mlvm_k_free(result);
    return NULL;
}

/* OSR targets a compiled register plan with an entry index, initialized
 * registers (each may name a transferred slot), and fuel. It executes
 * register-VM operations and branches until an explicit return. */
static inline mlvm_k_value *mlvm_interp_run_register_plan(const mlvm_k_value *entry,
    const mlvm_k_value *slots, const char **error)
{
    const mlvm_k_value *program = mlvm_k_get(entry, "program"), *initial = mlvm_k_get(entry, "registers");
    const mlvm_k_value *instruction, *value;
    const char *op;
    mlvm_k_value *registers = NULL, *result = NULL;
    long long pc, fuel, calculated, target;
    size_t i, lhs, rhs, dst, count;
    if (!mlvm_value_kind(program, MLVM_K_ARRAY) || !mlvm_value_kind(initial, MLVM_K_ARRAY) ||
        initial->as.array.len > 4096 ||
        !mlvm_value_optional_nat(entry, "pc", 0, &pc) ||
        !mlvm_value_optional_nat(entry, "fuel", 100000, &fuel))
        return mlvm_value_error(error, "invalid OSR register plan");
    count = initial->as.array.len;
    registers = mlvm_k_new(MLVM_K_ARRAY);
    if (!registers) return NULL;
    for (i = 0; i < count; ++i) {
        value = initial->as.array.items[i];
        if (value->kind == MLVM_K_STRING) value = mlvm_k_get(slots, value->as.string);
        if (!mlvm_value_kind(value, MLVM_K_INTEGER)) goto invalid;
        if (!mlvm_k_push(registers, mlvm_k_clone(value))) goto done;
    }
    while ((unsigned long long)pc < program->as.array.len) {
        if (!fuel) {
            *error = "OSR execution fuel exhausted";
            goto done;
        }
        --fuel;
        instruction = program->as.array.items[pc++];
        op = mlvm_value_name(mlvm_k_get(instruction, "operation"));
        if (!op) goto invalid;
        if (!strcmp(op, "branch") || !strcmp(op, "jump")) {
            if (!mlvm_value_nat(mlvm_k_get(instruction, "target"), &target) ||
                (unsigned long long)target >= program->as.array.len) goto invalid;
            if (!strcmp(op, "jump")) pc = target;
            else {
                if (!mlvm_interp_index(instruction, "index", count, &lhs)) goto invalid;
                if (registers->as.array.items[lhs]->as.integer) pc = target;
            }
        } else if (!strcmp(op, "write_register")) {
            value = mlvm_k_get(instruction, "value");
            if (!mlvm_value_kind(value, MLVM_K_INTEGER) || !mlvm_interp_index(instruction, "index", count, &dst))
                goto invalid;
            registers->as.array.items[dst]->as.integer = value->as.integer;
        } else if (!strcmp(op, "eval_three_address")) {
            op = mlvm_value_name(mlvm_k_get(instruction, "opcode"));
            if (!op || !mlvm_interp_index(instruction, "dst", count, &dst) ||
                !mlvm_interp_index(instruction, "lhs", count, &lhs) ||
                !mlvm_interp_index(instruction, "rhs", count, &rhs)) goto invalid;
            if (!mlvm_interp_binary(op, registers->as.array.items[lhs]->as.integer,
                                    registers->as.array.items[rhs]->as.integer, &calculated, error)) goto done;
            registers->as.array.items[dst]->as.integer = calculated;
        } else if (!strcmp(op, "return")) {
            if (!mlvm_interp_index(instruction, "index", count, &lhs)) goto invalid;
            result = mlvm_value_object_field("value", mlvm_k_clone(registers->as.array.items[lhs]));
            if (!mlvm_k_put(result, "fuel", mlvm_k_integer(fuel))) {
                mlvm_k_free(result);
                result = NULL;
            }
            goto done;
        } else {
            goto invalid;
        }
    }
    *error = "OSR plan fell through without a return";
    goto done;
invalid:
    *error = "malformed OSR register instruction or entry slot";
done:
    mlvm_k_free(registers);
    return result;
}

static inline mlvm_k_value *mlvm_interp_osr(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *entry = mlvm_k_get(input, "compiled_entry"), *points = mlvm_k_get(input, "osr_points");
    const mlvm_k_value *transferred = mlvm_k_get(input, "transferred"), *active = mlvm_k_get(input, "active");
    const mlvm_k_value *frame = mlvm_k_get(input, "frame");
    mlvm_k_value *result, *slots;
    long long pc, point;
    size_t i;
    int eligible = 0, check = !strcmp(op, "check_osr_point"), transfer = !strcmp(op, "transfer_frame_state");
    (void)options;
    (void)ctx;
    if (!strcmp(op, "resume_compiled")) {
        if (!mlvm_value_kind(active, MLVM_K_BOOL) || !active->as.boolean ||
            !mlvm_value_kind(entry, MLVM_K_OBJECT) || !mlvm_value_kind(transferred, MLVM_K_OBJECT))
            return mlvm_value_error(error, "OSR entry has not been activated");
        return mlvm_interp_run_register_plan(entry, transferred, error);
    }
    if (!mlvm_value_kind(points, MLVM_K_ARRAY) || !mlvm_value_nat(mlvm_k_get(frame, "pc"), &pc))
        return mlvm_value_error(error, "expected frame program counter and OSR points");
    for (i = 0; i < points->as.array.len; ++i) {
        if (!mlvm_value_nat(points->as.array.items[i], &point))
            return mlvm_value_error(error, "invalid OSR point");
        if (point == pc) eligible = 1;
    }
    if (check) return mlvm_k_bool(eligible);
    if (!eligible) return mlvm_value_error(error, "interpreter frame is not at an OSR point");
    if (transfer) {
        slots = mlvm_interp_transfer_slots(mlvm_k_get(frame, "locals"), mlvm_k_get(input, "state_map"), error);
        if (!slots) return NULL;
    } else {
        if (!mlvm_value_kind(entry, MLVM_K_OBJECT) || !mlvm_value_kind(transferred, MLVM_K_OBJECT))
            return mlvm_value_error(error, "OSR requires a compiled entry and transferred frame state");
        slots = mlvm_k_clone(transferred);
    }
    result = mlvm_k_clone(input);
    if (!mlvm_k_put(result, "transferred", slots) || !mlvm_k_put(result, "active", mlvm_k_bool(!transfer))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

#endif
