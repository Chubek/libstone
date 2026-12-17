#ifndef MLVM_INTERP_EXECUTE_H
#define MLVM_INTERP_EXECUTE_H

#include "../kernel.h"
#include <limits.h>

/* Stack and register state are integer arrays under "stack"/"registers".
 * Operations take an object directly or as payload.data. Stack limit is an
 * optional nonnegative "limit". Binary operators use "opcode": add, sub, mul,
 * div, mod, lt, eq. Register evaluation uses "dst", "lhs", and "rhs" indices.
 * The returned state owns its arrays and never aliases the input. */
static inline int mlvm_interp_binary(const char *op, long long lhs, long long rhs,
                                     long long *out, const char **error)
{
    if (!strcmp(op, "add")) {
        if ((rhs > 0 && lhs > LLONG_MAX - rhs) ||
            (rhs < 0 && lhs < LLONG_MIN - rhs)) goto overflow;
        *out = lhs + rhs;
    } else if (!strcmp(op, "sub")) {
        if ((rhs < 0 && lhs > LLONG_MAX + rhs) ||
            (rhs > 0 && lhs < LLONG_MIN + rhs)) goto overflow;
        *out = lhs - rhs;
    } else if (!strcmp(op, "mul")) {
        if ((lhs > 0 && (rhs > LLONG_MAX / lhs || rhs < LLONG_MIN / lhs)) ||
            (lhs < 0 && ((rhs > 0 && lhs < LLONG_MIN / rhs) ||
                         (rhs < 0 && lhs < LLONG_MAX / rhs)))) goto overflow;
        *out = lhs * rhs;
    } else if (!strcmp(op, "div") || !strcmp(op, "mod")) {
        if (!rhs) { *error = "division by zero"; return 0; }
        if (lhs == LLONG_MIN && rhs == -1) goto overflow;
        *out = !strcmp(op, "div") ? lhs / rhs : lhs % rhs;
    } else if (!strcmp(op, "lt")) {
        *out = lhs < rhs;
    } else if (!strcmp(op, "eq")) {
        *out = lhs == rhs;
    } else {
        *error = "unknown arithmetic opcode";
        return 0;
    }
    return 1;
overflow:
    *error = "integer arithmetic overflow";
    return 0;
}

static inline int mlvm_interp_integer_array(const mlvm_k_value *a)
{
    size_t i;
    if (!a || a->kind != MLVM_K_ARRAY) return 0;
    for (i = 0; i < a->as.array.len; ++i)
        if (a->as.array.items[i]->kind != MLVM_K_INTEGER) return 0;
    return 1;
}

static inline int mlvm_interp_stack_step(mlvm_k_value *stack, const mlvm_k_value *args,
                                         const char *op, unsigned long long limit,
                                         long long *popped, const char **error)
{
    size_t length = stack->as.array.len;
    const mlvm_k_value *value;
    long long result;
    if (!strcmp(op, "guard_stack_limits")) return 1;
    if (!strcmp(op, "push_operand")) {
        value = mlvm_k_get(args, "value");
        if (!value || value->kind != MLVM_K_INTEGER) {
            *error = "push_operand needs an integer value"; return 0;
        }
        if (length >= limit) { *error = "operand stack limit exceeded"; return 0; }
        return mlvm_k_push(stack, mlvm_k_clone(value));
    }
    if (!strcmp(op, "pop_operand")) {
        if (!length) { *error = "operand stack underflow"; return 0; }
        *popped = stack->as.array.items[length - 1]->as.integer;
    } else if (!strcmp(op, "eval_binop")) {
        if (length < 2) { *error = "operand stack underflow"; return 0; }
        value = mlvm_k_get(args, "opcode");
        if (!value || value->kind != MLVM_K_STRING) {
            *error = "eval_binop needs an arithmetic opcode"; return 0;
        }
        if (!mlvm_interp_binary(value->as.string,
                                stack->as.array.items[length - 2]->as.integer,
                                stack->as.array.items[length - 1]->as.integer,
                                &result, error)) return 0;
        stack->as.array.items[length - 2]->as.integer = result;
    } else {
        *error = "unknown stack instruction"; return 0;
    }
    mlvm_k_free(stack->as.array.items[--stack->as.array.len]);
    return 1;
}

static inline int mlvm_interp_index(const mlvm_k_value *object, const char *key,
                                    size_t count, size_t *index)
{
    const mlvm_k_value *v = mlvm_k_get(object, key);
    if (!v || v->kind != MLVM_K_INTEGER || v->as.integer < 0 ||
        (unsigned long long)v->as.integer >= count) return 0;
    *index = (size_t)v->as.integer;
    return 1;
}

static inline const mlvm_k_value *mlvm_interp_input(const mlvm_k_value *payload)
{
    const mlvm_k_value *data = mlvm_k_get(payload, "data");
    return data ? data : payload;
}

/* step_frame executes one stack instruction from "program" at "pc". Each
 * instruction has "operation" and the operands used by stack_step. Optional
 * "fuel" counts successful steps; at end of program, no fuel is consumed. */
static inline mlvm_k_value *mlvm_interp_stack_execute(const char *op,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_interp_input(payload);
    const mlvm_k_value *source = mlvm_k_get(input, "stack");
    const mlvm_k_value *limit_value = mlvm_k_get(input, "limit");
    const mlvm_k_value *args = input, *fuel = NULL;
    const char *step = op;
    unsigned long long limit = ULLONG_MAX;
    long long popped = 0, pc = 0;
    size_t program_length = 0;
    int dispatch = !strcmp(op, "step_frame");
    mlvm_k_value *state, *stack;
    (void)options;
    (void)ctx;
    if (!mlvm_interp_integer_array(source) ||
        (limit_value && (limit_value->kind != MLVM_K_INTEGER || limit_value->as.integer < 0))) {
        *error = "expected an integer stack and optional nonnegative limit"; return NULL;
    }
    if (limit_value) limit = (unsigned long long)limit_value->as.integer;
    if (source->as.array.len > limit) { *error = "operand stack limit exceeded"; return NULL; }
    if (dispatch) {
        const mlvm_k_value *program = mlvm_k_get(input, "program");
        const mlvm_k_value *position = mlvm_k_get(input, "pc");
        const mlvm_k_value *instruction;
        fuel = mlvm_k_get(input, "fuel");
        if (!program || program->kind != MLVM_K_ARRAY || program->as.array.len > LLONG_MAX ||
            !position || position->kind != MLVM_K_INTEGER || position->as.integer < 0 ||
            (unsigned long long)position->as.integer > program->as.array.len ||
            (fuel && (fuel->kind != MLVM_K_INTEGER || fuel->as.integer < 0))) {
            *error = "expected program, valid pc, and optional nonnegative fuel"; return NULL;
        }
        pc = position->as.integer;
        program_length = program->as.array.len;
        step = NULL;
        if ((size_t)pc < program_length) {
            if (fuel && !fuel->as.integer) { *error = "step fuel exhausted"; return NULL; }
            args = program->as.array.items[(size_t)pc++];
            instruction = mlvm_k_get(args, "operation");
            if (!instruction || instruction->kind != MLVM_K_STRING) {
                *error = "instruction needs a stack operation"; return NULL;
            }
            step = instruction->as.string;
        }
    }
    state = mlvm_k_clone(input);
    if (!state) return NULL;
    stack = (mlvm_k_value *)mlvm_k_get(state, "stack");
    if (step && !mlvm_interp_stack_step(stack, args, step, limit, &popped, error)) goto fail;
    /* Clear the prior pop result when reusing the state for a later step. */
    if (!mlvm_k_put(state, "popped",
                    step && !strcmp(step, "pop_operand") ?
                    mlvm_k_integer(popped) : mlvm_k_new(MLVM_K_NULL))) goto fail;
    if (dispatch &&
        (!mlvm_k_put(state, "pc", mlvm_k_integer(pc)) ||
         !mlvm_k_put(state, "halted", mlvm_k_bool((size_t)pc == program_length)) ||
         (fuel && !mlvm_k_put(state, "fuel", mlvm_k_integer(fuel->as.integer - (step != NULL))))))
        goto fail;
    return state;
fail:
    mlvm_k_free(state);
    return NULL;
}

static inline mlvm_k_value *mlvm_interp_register_execute(const char *op,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_interp_input(payload);
    const mlvm_k_value *source = mlvm_k_get(input, "registers");
    const mlvm_k_value *value;
    mlvm_k_value *state, *registers;
    size_t index, lhs, rhs, count;
    long long result = 0;
    int read = !strcmp(op, "read_register");
    int check = !strcmp(op, "check_register_bounds");
    int eval = !strcmp(op, "eval_three_address");
    (void)options;
    (void)ctx;
    if (!mlvm_interp_integer_array(source)) {
        *error = "expected an integer register array"; return NULL;
    }
    count = source->as.array.len;
    if (!mlvm_interp_index(input, eval ? "dst" : "index", count, &index)) {
        *error = "register index out of bounds"; return NULL;
    }
    if (eval) {
        value = mlvm_k_get(input, "opcode");
        if (!value || value->kind != MLVM_K_STRING ||
            !mlvm_interp_index(input, "lhs", count, &lhs) ||
            !mlvm_interp_index(input, "rhs", count, &rhs)) {
            *error = "expected arithmetic opcode and valid lhs/rhs indices"; return NULL;
        }
        if (!mlvm_interp_binary(value->as.string, source->as.array.items[lhs]->as.integer,
                                source->as.array.items[rhs]->as.integer, &result, error)) return NULL;
    } else if (read) {
        result = source->as.array.items[index]->as.integer;
    } else if (!check) {
        value = mlvm_k_get(input, "value");
        if (!value || value->kind != MLVM_K_INTEGER) {
            *error = "write_register needs an integer value"; return NULL;
        }
        result = value->as.integer;
    }
    state = mlvm_k_clone(input);
    if (!state) return NULL;
    registers = (mlvm_k_value *)mlvm_k_get(state, "registers");
    if (!read && !check) registers->as.array.items[index]->as.integer = result;
    if ((read && !mlvm_k_put(state, "value", mlvm_k_integer(result))) ||
        (check && !mlvm_k_put(state, "valid", mlvm_k_bool(1)))) {
        mlvm_k_free(state);
        return NULL;
    }
    return state;
}

/* Fuel is an integer remaining-budget counter, independent of wall time.
 * set_step_budget copies "budget" to "fuel"; consume_fuel subtracts "cost". */
static inline mlvm_k_value *mlvm_interp_fuel_execute(const char *op,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_interp_input(payload);
    int reset = !strcmp(op, "set_step_budget");
    const mlvm_k_value *fuel = mlvm_k_get(input, reset ? "budget" : "fuel");
    const mlvm_k_value *cost = reset ? NULL : mlvm_k_get(input, "cost");
    long long amount = reset ? 0 : 1;
    mlvm_k_value *state;
    (void)options;
    (void)ctx;
    if (!fuel || fuel->kind != MLVM_K_INTEGER || fuel->as.integer < 0 ||
        (cost && (cost->kind != MLVM_K_INTEGER || cost->as.integer < 0))) {
        *error = "budget, fuel, and cost must be nonnegative integers"; return NULL;
    }
    if (cost) amount = cost->as.integer;
    if (amount > fuel->as.integer) { *error = "step fuel exhausted"; return NULL; }
    state = mlvm_k_clone(input);
    if (!state || !mlvm_k_put(state, "fuel", mlvm_k_integer(fuel->as.integer - amount))) {
        mlvm_k_free(state);
        return NULL;
    }
    return state;
}

static inline mlvm_k_executor mlvm_interp_executor_for(const char *name, const char *operation)
{
    if (!name || !operation) return NULL;
    if (!strcmp(name, "langsys.interp.stack_vm") &&
        (!strcmp(operation, "push_operand") || !strcmp(operation, "pop_operand") ||
         !strcmp(operation, "eval_binop") || !strcmp(operation, "guard_stack_limits")))
        return mlvm_interp_stack_execute;
    if (!strcmp(name, "langsys.interp.dispatch") && !strcmp(operation, "step_frame"))
        return mlvm_interp_stack_execute;
    if (!strcmp(name, "langsys.interp.register_vm") &&
        (!strcmp(operation, "read_register") || !strcmp(operation, "write_register") ||
         !strcmp(operation, "eval_three_address") || !strcmp(operation, "check_register_bounds")))
        return mlvm_interp_register_execute;
    if (!strcmp(name, "langsys.interp.resource_limits") &&
        (!strcmp(operation, "set_step_budget") || !strcmp(operation, "consume_fuel")))
        return mlvm_interp_fuel_execute;
    return NULL;
}

#endif
