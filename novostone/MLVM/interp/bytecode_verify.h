#ifndef MLVM_INTERP_BYTECODE_VERIFY_H
#define MLVM_INTERP_BYTECODE_VERIFY_H

#include "bytecode.h"

typedef struct {
    size_t depth;
    const char **types;
    int reached;
} mlvm_bytecode_stack_state;

/* Find a bytecode boundary without interpreting operand bytes as opcodes. */
static inline size_t mlvm_bytecode_boundary(const mlvm_k_value *instructions, long long offset)
{
    size_t lo = 0, hi = instructions->as.array.len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        long long found = mlvm_k_get(instructions->as.array.items[mid], "offset")->as.integer;
        if (found == offset) return mid;
        if (found < offset) lo = mid + 1;
        else hi = mid;
    }
    return instructions->as.array.len;
}

static inline int mlvm_bytecode_merge(mlvm_bytecode_stack_state *state,
    const mlvm_bytecode_stack_state *parent, size_t retained, const mlvm_k_value *pushes,
    int typed, size_t *type_slots, const char **error)
{
    size_t count = pushes ? pushes->as.array.len : 0, depth = retained + count, i;
    const char *type;
    if (state->reached) {
        if (state->depth != depth) {
            *error = "inconsistent stack depth at control-flow merge";
            return 0;
        }
        if (typed) {
            for (i = 0; i < depth; ++i) {
                type = i < retained ? parent->types[i] : pushes->as.array.items[i - retained]->as.string;
                if (strcmp(state->types[i], type)) {
                    *error = "inconsistent stack types at control-flow merge";
                    return 0;
                }
            }
        }
        return 1;
    }
    if (typed && depth) {
        if (depth > MLVM_BYTECODE_MAX_LENGTH - *type_slots) {
            *error = "verification stack-state resource limit exceeded";
            return 0;
        }
        state->types = (const char **)malloc(depth * sizeof(*state->types));
        if (!state->types) return 0;
        *type_slots += depth;
        for (i = 0; i < depth; ++i)
            state->types[i] = i < retained ? parent->types[i] : pushes->as.array.items[i - retained]->as.string;
    }
    state->depth = depth;
    state->reached = 1;
    return 1;
}

static inline mlvm_k_value *mlvm_bytecode_verify(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *inst, *operands, *layout, *row, *pops, *pushes;
    const mlvm_k_value *entry_types = mlvm_k_get(input, "entry_types");
    const mlvm_k_value *pool = mlvm_k_get(input, "pool"), *register_file = mlvm_k_get(input, "registers");
    const char *flow, *expected;
    mlvm_bytecode_table table;
    mlvm_bytecode_layout operand;
    mlvm_bytecode_stack_state *states = NULL;
    mlvm_k_value *instructions, *result = NULL;
    size_t count, i, j, code, target, pops_count, pushes_count, depth, peak = 0, next = 0, queued = 0;
    size_t successors[2], successor_count, *targets = NULL, *queue = NULL, type_slots = 0;
    long long value, constants, registers, limit;
    int bounds = !strcmp(op, "check_operand_bounds"), stack = strcmp(op, "check_jump_targets") != 0;
    int typed = bounds || !strcmp(op, "check_type_state");
    (void)options;
    (void)ctx;
    if (!mlvm_bytecode_parse_table(input, &table) ||
        (pool && (!mlvm_value_kind(pool, MLVM_K_ARRAY) || pool->as.array.len > LLONG_MAX)) ||
        (register_file && (!mlvm_value_kind(register_file, MLVM_K_ARRAY) || register_file->as.array.len > LLONG_MAX)) ||
        !mlvm_value_optional_nat(input, "constant_count", pool ? (long long)pool->as.array.len : 0, &constants) ||
        !mlvm_value_optional_nat(input, "register_count", register_file ? (long long)register_file->as.array.len : 0, &registers) ||
        (pool && (unsigned long long)constants != pool->as.array.len) ||
        (register_file && (unsigned long long)registers != register_file->as.array.len) ||
        !mlvm_value_optional_nat(input, "stack_limit", MLVM_BYTECODE_MAX_LENGTH, &limit))
        return mlvm_value_error(error, "invalid opcode table or verification limits");
    instructions = mlvm_bytecode_decode_stream(mlvm_k_get(input, "bytecode"), &table, "", error);
    if (!instructions) return NULL;
    count = instructions->as.array.len;
    targets = (size_t *)calloc(count + 1, sizeof(*targets));
    if (!targets) goto done;
    for (i = 0; i < count; ++i) {
        inst = instructions->as.array.items[i];
        code = mlvm_bytecode_find(&table, mlvm_value_name(mlvm_k_get(inst, "opcode")));
        layout = mlvm_k_get(table.records[code], "operands");
        operands = mlvm_k_get(inst, "operands");
        targets[i] = count;
        for (j = 0; j < operands->as.array.len; ++j) {
            if (!mlvm_bytecode_operand_layout(layout->as.array.items[j], &operand)) goto done;
            value = operands->as.array.items[j]->as.integer;
            if (!strcmp(operand.role, "target")) {
                target = mlvm_bytecode_boundary(instructions, value);
                if (target == count) {
                    *error = "jump target is not an instruction boundary";
                    goto done;
                }
                targets[i] = target;
            }
            if (bounds && ((!strcmp(operand.role, "constant") && value >= constants) ||
                           (!strcmp(operand.role, "register") && value >= registers))) {
                *error = "constant or register operand out of bounds";
                goto done;
            }
        }
    }
    if (!stack) goto success;
    if (entry_types && (!mlvm_value_kind(entry_types, MLVM_K_ARRAY) ||
                        entry_types->as.array.len > MLVM_BYTECODE_MAX_LENGTH)) {
        *error = "entry_types must be a bounded array of types";
        goto done;
    }
    if (entry_types) {
        for (i = 0; i < entry_types->as.array.len; ++i) {
            if (!mlvm_value_name(entry_types->as.array.items[i])) {
                *error = "invalid entry stack type";
                goto done;
            }
        }
    }
    peak = entry_types ? entry_types->as.array.len : 0;
    if (peak > (unsigned long long)limit) {
        *error = "entry stack exceeds stack limit";
        goto done;
    }
    if (!count) goto success;
    states = (mlvm_bytecode_stack_state *)calloc(count, sizeof(*states));
    queue = (size_t *)calloc(count, sizeof(*queue));
    if (!states || !queue) goto done;
    if (!mlvm_bytecode_merge(&states[0], NULL, 0, entry_types, typed, &type_slots, error)) goto done;
    queue[queued++] = 0;
    while (next < queued) {
        i = queue[next++];
        inst = instructions->as.array.items[i];
        code = mlvm_bytecode_find(&table, mlvm_value_name(mlvm_k_get(inst, "opcode")));
        row = table.records[code];
        flow = mlvm_value_name(mlvm_k_get(row, "flow"));
        pops = mlvm_k_get(row, "pops");
        pushes = mlvm_k_get(row, "pushes");
        pops_count = pops ? pops->as.array.len : 0;
        pushes_count = pushes ? pushes->as.array.len : 0;
        if (pops_count > states[i].depth) {
            *error = "reachable operand stack underflow";
            goto done;
        }
        depth = states[i].depth - pops_count;
        if (depth + pushes_count > (unsigned long long)limit) {
            *error = "reachable operand stack overflow";
            goto done;
        }
        if (peak < depth + pushes_count) peak = depth + pushes_count;
        for (j = 0; typed && j < pops_count; ++j) {
            expected = pops->as.array.items[j]->as.string;
            if (strcmp(expected, "*") && strcmp(expected, states[i].types[depth + j])) {
                *error = "operand stack type does not match opcode";
                goto done;
            }
        }
        successor_count = 0;
        if (flow && (!strcmp(flow, "branch") || !strcmp(flow, "jump")))
            successors[successor_count++] = targets[i];
        if ((!flow || (strcmp(flow, "jump") && strcmp(flow, "return"))) && i + 1 < count)
            successors[successor_count++] = i + 1;
        for (j = 0; j < successor_count; ++j) {
            target = successors[j];
            if (!states[target].reached) queue[queued++] = target;
            if (!mlvm_bytecode_merge(&states[target], &states[i], depth, pushes, typed, &type_slots, error))
                goto done;
        }
    }
success:
    result = mlvm_value_object_field("valid", mlvm_k_bool(1));
    if (!mlvm_k_put(result, "instruction_count", mlvm_k_integer((long long)count)) ||
        (stack && (!mlvm_k_put(result, "max_stack_depth", mlvm_k_integer((long long)peak)) ||
                   !mlvm_k_put(result, "reachable_count", mlvm_k_integer((long long)queued))))) {
        mlvm_k_free(result);
        result = NULL;
    }
done:
    for (i = 0; states && i < count; ++i) free(states[i].types);
    free(states);
    free(queue);
    free(targets);
    mlvm_k_free(instructions);
    return result;
}

#endif
