#ifndef MLVM_INTERP_CONTROL_H
#define MLVM_INTERP_CONTROL_H

#include "state.h"

/* Control state uses program instruction indices and an optional bounded
 * return stack. Branch conditions are Booleans or VM integers. */
static inline mlvm_k_value *mlvm_interp_control(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *program = mlvm_k_get(input, "program"), *condition = mlvm_k_get(input, "condition");
    const mlvm_k_value *returns = mlvm_k_get(input, "returns"), *frame;
    mlvm_k_value *result = NULL, *instruction, *stack;
    long long pc, target = 0, limit, length;
    size_t count, i;
    int returning = !strcmp(op, "sequence_returns"), call = !strcmp(op, "chain_calls");
    int patch = !strcmp(op, "patch_jump");
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(program, MLVM_K_ARRAY) || program->as.array.len > LLONG_MAX ||
        !mlvm_value_nat(mlvm_k_get(input, "pc"), &pc) ||
        !mlvm_value_optional_nat(input, "frame_limit", 4096, &limit))
        return mlvm_value_error(error, "expected a program, valid program counter and optional frame limit");
    length = (long long)program->as.array.len;
    if (pc >= length && !(returning && pc == length)) return mlvm_value_error(error, "program counter out of bounds");
    if (!returning && (!mlvm_value_nat(mlvm_k_get(input, "target"), &target) || target >= length))
        return mlvm_value_error(error, "control-transfer target out of bounds");
    if (call || returning) {
        if (!mlvm_value_kind(returns, MLVM_K_ARRAY))
            return mlvm_value_error(error, "expected a return stack");
        count = returns->as.array.len;
        if (count > (unsigned long long)limit || (call && count == (unsigned long long)limit))
            return mlvm_value_error(error, "return stack limit exceeded");
        for (i = 0; i < count; ++i) {
            long long position;
            if (!mlvm_value_nat(returns->as.array.items[i], &position) || position > length)
                return mlvm_value_error(error, "invalid saved return address");
        }
        if (returning && !count) return mlvm_value_error(error, "return stack underflow");
        if (returning) {
            frame = returns->as.array.items[count - 1];
            target = frame->as.integer;
            result = mlvm_interp_stack_record(input, "returns", returns, count - 1);
        } else {
            result = mlvm_k_clone(input);
            stack = (mlvm_k_value *)mlvm_k_get(result, "returns");
            if (!mlvm_k_push(stack, mlvm_k_integer(pc + 1))) goto fail;
        }
    } else {
        result = mlvm_k_clone(input);
        if (!result) return NULL;
        if (patch) {
            const char *opcode;
            instruction = ((mlvm_k_value *)mlvm_k_get(result, "program"))->as.array.items[pc];
            opcode = mlvm_value_name(mlvm_k_get(instruction, "operation"));
            if (!opcode) opcode = mlvm_value_name(mlvm_k_get(instruction, "opcode"));
            if (!opcode || (strcmp(opcode, "branch") && strcmp(opcode, "jump"))) {
                *error = "patch point is not a branch or jump";
                goto fail;
            }
            if (!mlvm_k_put(instruction, "target", mlvm_k_integer(target))) goto fail;
            return result;
        }
        if (mlvm_value_kind(condition, MLVM_K_BOOL)) {
            if (!condition->as.boolean) target = pc + 1;
        } else if (mlvm_value_kind(condition, MLVM_K_INTEGER)) {
            if (!condition->as.integer) target = pc + 1;
        } else {
            *error = "branch condition must be Boolean or integer";
            goto fail;
        }
    }
    if (!mlvm_k_put(result, "pc", mlvm_k_integer(target)) ||
        !mlvm_k_put(result, "halted", mlvm_k_bool(target == length))) goto fail;
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

/* Handlers are stacked records {type, target, resume}; "*" catches any
 * exception. Catching pops the matched handler and all younger handlers. */
static inline mlvm_k_value *mlvm_interp_exception(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *handlers = mlvm_k_get(input, "handlers"), *handler = mlvm_k_get(input, "handler");
    const mlvm_k_value *exception = mlvm_k_get(input, "exception"), *resume = mlvm_k_get(input, "resume");
    const char *kind, *thrown = mlvm_value_name(mlvm_k_get(exception, "type"));
    mlvm_k_value *result = NULL;
    long long pc, saved, limit;
    size_t count, i;
    int push_handler = !strcmp(op, "push_handler"), throwing = !strcmp(op, "throw_error");
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(handlers, MLVM_K_ARRAY) ||
        !mlvm_value_optional_nat(input, "handler_limit", 4096, &limit))
        return mlvm_value_error(error, "expected handlers and optional handler limit");
    count = handlers->as.array.len;
    if (count > (unsigned long long)limit || (push_handler && count == (unsigned long long)limit))
        return mlvm_value_error(error, "handler stack limit exceeded");
    for (i = 0; i < count + (size_t)push_handler; ++i) {
        const mlvm_k_value *record = i < count ? handlers->as.array.items[i] : handler;
        if (!mlvm_value_name(mlvm_k_get(record, "type")) ||
            !mlvm_value_nat(mlvm_k_get(record, "target"), &pc) ||
            !mlvm_value_nat(mlvm_k_get(record, "resume"), &saved))
            return mlvm_value_error(error, "invalid catch handler");
    }
    if (push_handler || throwing || !strcmp(op, "restore_resume_point")) {
        result = mlvm_k_clone(input);
        if (!result) return NULL;
        if (push_handler) {
            if (!mlvm_k_push((mlvm_k_value *)mlvm_k_get(result, "handlers"), mlvm_k_clone(handler)))
                goto fail;
        } else if (throwing) {
            if (!thrown) {
                *error = "throw requires a typed exception";
                goto fail;
            }
            if (!mlvm_k_put(result, "pending", mlvm_k_bool(1))) goto fail;
        } else {
            if (!mlvm_value_nat(resume, &saved)) {
                *error = "no saved resume point";
                goto fail;
            }
            if (!mlvm_k_put(result, "pc", mlvm_k_integer(saved)) ||
                !mlvm_k_put(result, "resume", mlvm_k_new(MLVM_K_NULL))) goto fail;
        }
        return result;
    }
    if (!thrown) return mlvm_value_error(error, "catch dispatch requires a typed exception");
    for (i = count; i; --i) {
        handler = handlers->as.array.items[i - 1];
        kind = mlvm_value_name(mlvm_k_get(handler, "type"));
        if (!strcmp(kind, "*") || !strcmp(kind, thrown)) break;
    }
    if (!i) return mlvm_value_error(error, "no handler caught the exception");
    result = mlvm_interp_stack_record(input, "handlers", handlers, i - 1);
    if (!mlvm_k_put(result, "pc", mlvm_k_clone(mlvm_k_get(handler, "target"))) ||
        !mlvm_k_put(result, "resume", mlvm_k_clone(mlvm_k_get(handler, "resume"))) ||
        !mlvm_k_put(result, "caught", mlvm_k_clone(exception)) ||
        !mlvm_k_put(result, "pending", mlvm_k_bool(0))) goto fail;
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

#endif
