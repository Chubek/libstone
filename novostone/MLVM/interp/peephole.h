#ifndef MLVM_INTERP_PEEPHOLE_H
#define MLVM_INTERP_PEEPHOLE_H

/* Transforms symbolic instructions before byte offsets are assigned. Numeric
 * jump targets require preserving instruction positions (threading only). */
static inline const char *mlvm_interp_instruction_op(const mlvm_k_value *row)
{
    const char *opcode = mlvm_value_name(mlvm_k_get(row, "operation"));
    return opcode ? opcode : mlvm_value_name(mlvm_k_get(row, "opcode"));
}

static inline int mlvm_interp_is_push(const mlvm_k_value *row, const mlvm_k_value **value)
{
    const char *opcode = mlvm_interp_instruction_op(row);
    *value = mlvm_k_get(row, "value");
    return opcode && !strcmp(opcode, "push_operand") && mlvm_value_kind(*value, MLVM_K_INTEGER);
}

static inline mlvm_k_value *mlvm_interp_peephole(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *rows = mlvm_k_get(input, "instructions"), *row, *after, *lhs, *rhs, *destination;
    const mlvm_k_value *target, *next;
    const char *opcode, *after_op, *label, *arithmetic;
    mlvm_k_value *result = NULL, *index = NULL, *copy = NULL;
    size_t i, n, j, count, rewrites = 0;
    long long value, slot;
    int fold = !strcmp(op, "fold_adjacent"), eliminate = !strcmp(op, "eliminate_redundant_store");
    int thread = !strcmp(op, "thread_jumps"), all = !strcmp(op, "rewrite_stream"), numeric = 0;
    const char *arithmetic_error = NULL;
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(rows, MLVM_K_ARRAY) || rows->as.array.len > 65536)
        return mlvm_value_error(error, "expected a bounded symbolic instruction array");
    count = rows->as.array.len;
    index = mlvm_k_new(MLVM_K_OBJECT);
    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!index || !result) goto fail;
    for (i = 0; i < count; ++i) {
        row = rows->as.array.items[i];
        label = mlvm_value_name(mlvm_k_get(row, "label"));
        opcode = mlvm_interp_instruction_op(row);
        if ((!label && !opcode) || (!label && mlvm_k_get(row, "label")) ||
            (label && mlvm_k_get(index, label))) goto invalid;
        if (label && !mlvm_k_put(index, label, mlvm_k_integer((long long)i))) goto fail;
        if (opcode && (!strcmp(opcode, "jump") || !strcmp(opcode, "branch"))) {
            target = mlvm_k_get(row, "target");
            if (mlvm_value_nat(target, &slot) && (unsigned long long)slot < count) numeric = 1;
            else if (!mlvm_value_name(target)) goto invalid;
        }
    }
    for (i = 0; i < count; ++i) {
        row = rows->as.array.items[i];
        opcode = mlvm_interp_instruction_op(row);
        copy = mlvm_k_clone(row);
        if (!copy) goto fail;
        if ((fold || all) && !numeric && i + 2 < count &&
            mlvm_interp_is_push(row, &lhs) && mlvm_interp_is_push(rows->as.array.items[i + 1], &rhs) &&
            !mlvm_k_get(rows->as.array.items[i + 1], "label") && !mlvm_k_get(rows->as.array.items[i + 2], "label")) {
            after = rows->as.array.items[i + 2];
            after_op = mlvm_interp_instruction_op(after);
            arithmetic = mlvm_value_name(mlvm_k_get(after, "opcode"));
            if (after_op && !strcmp(after_op, "eval_binop") && arithmetic &&
                mlvm_interp_binary(arithmetic, lhs->as.integer, rhs->as.integer, &value, &arithmetic_error)) {
                if (!mlvm_k_put(copy, "value", mlvm_k_integer(value))) goto fail;
                i += 2;
                ++rewrites;
            }
        }
        if ((eliminate || all) && !numeric && i + 1 < count && opcode && !strcmp(opcode, "store_register") &&
            !mlvm_k_get(row, "label") && !mlvm_k_get(row, "volatile")) {
            after = rows->as.array.items[i + 1];
            after_op = mlvm_interp_instruction_op(after);
            destination = mlvm_k_get(row, "index");
            if (after_op && !strcmp(after_op, opcode) && !mlvm_k_get(after, "label") &&
                !mlvm_k_get(after, "volatile") && mlvm_value_nat(destination, &slot) &&
                mlvm_value_equal(destination, mlvm_k_get(after, "index")) &&
                mlvm_value_kind(mlvm_k_get(row, "value"), MLVM_K_INTEGER) &&
                mlvm_value_kind(mlvm_k_get(after, "value"), MLVM_K_INTEGER)) {
                ++rewrites;
                mlvm_k_free(copy);
                copy = NULL;
                continue;
            }
        }
        if ((thread || all) && opcode && (!strcmp(opcode, "jump") || !strcmp(opcode, "branch"))) {
            target = mlvm_k_get(row, "target");
            next = target;
            for (j = 0; j < count; ++j) {
                const mlvm_k_value *position = next->kind == MLVM_K_STRING ?
                    mlvm_k_get(index, next->as.string) : next;
                if (!mlvm_value_nat(position, &slot) || (unsigned long long)slot >= count) goto invalid;
                n = (size_t)slot;
                while (n < count && !mlvm_interp_instruction_op(rows->as.array.items[n])) ++n;
                if (n == count) goto invalid;
                after = rows->as.array.items[n];
                after_op = mlvm_interp_instruction_op(after);
                if (strcmp(after_op, "jump")) break;
                next = mlvm_k_get(after, "target");
            }
            if (j < count && !mlvm_value_equal(target, next)) {
                if (!mlvm_k_put(copy, "target", mlvm_k_clone(next))) goto fail;
                ++rewrites;
            }
        }
        if (!mlvm_k_array_append(result, copy)) goto fail;
        copy = NULL;
    }
    mlvm_k_free(index);
    index = mlvm_value_object_field("instructions", result);
    if (mlvm_k_put(index, "rewrites", mlvm_k_integer((long long)rewrites))) return index;
    mlvm_k_free(index);
    return NULL;
invalid:
    *error = "malformed instruction, duplicate label, or invalid jump target";
fail:
    mlvm_k_free(copy);
    mlvm_k_free(result);
    mlvm_k_free(index);
    return NULL;
}

#endif
