#ifndef MLVM_INTERP_DEBUG_H
#define MLVM_INTERP_DEBUG_H

#include "../support/value_ops.h"

/* A line table is an ordered list of {offset,file,line,column?}. Its
 * half-open ranges end at the next offset or the supplied bytecode length. */
static inline int mlvm_interp_line_valid(const mlvm_k_value *row, long long *offset)
{
    long long line, column;
    return mlvm_value_nat(mlvm_k_get(row, "offset"), offset) &&
           mlvm_value_name(mlvm_k_get(row, "file")) &&
           mlvm_value_nat(mlvm_k_get(row, "line"), &line) && line > 0 &&
           mlvm_value_optional_nat(row, "column", 1, &column) && column > 0;
}

static inline mlvm_k_value *mlvm_interp_line_table(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *positions = mlvm_k_get(input, "positions"), *row, *found = NULL;
    const mlvm_k_value *position = mlvm_k_get(input, "position");
    const char *file = mlvm_value_name(mlvm_k_get(input, "file")), *candidate;
    mlvm_k_value *result, *copy = NULL;
    long long offset, last = -1, length, key, column;
    size_t i;
    int record = !strcmp(op, "record_position"), ranges = !strcmp(op, "build_ranges");
    int reverse = !strcmp(op, "reverse_lookup");
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(positions, MLVM_K_ARRAY) ||
        !mlvm_value_optional_nat(input, "length", LLONG_MAX, &length))
        return mlvm_value_error(error, "expected a positions array and optional length");
    for (i = 0; i < positions->as.array.len; ++i) {
        row = positions->as.array.items[i];
        if (!mlvm_interp_line_valid(row, &offset) || offset <= last || offset >= length)
            return mlvm_value_error(error, "invalid or unordered source position");
        last = offset;
    }
    if (record) {
        if (!mlvm_interp_line_valid(position, &key) || key >= length)
            return mlvm_value_error(error, "invalid new source position");
    } else if (ranges) {
        if (!mlvm_k_get(input, "length"))
            return mlvm_value_error(error, "range construction requires the bytecode length");
        key = 0;
    } else if (reverse) {
        if (!file || !mlvm_value_nat(mlvm_k_get(input, "line"), &key) || !key ||
            !mlvm_value_optional_nat(input, "column", 0, &column))
            return mlvm_value_error(error, "reverse lookup requires file and positive line");
    } else if (!mlvm_value_nat(mlvm_k_get(input, "offset"), &key) || key >= length) {
        return mlvm_value_error(error, "source lookup offset is out of bounds");
    }
    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!result) return NULL;
    for (i = 0; i < positions->as.array.len; ++i) {
        row = positions->as.array.items[i];
        offset = mlvm_k_get(row, "offset")->as.integer;
        if (record) {
            if (position && offset >= key) {
                if (!mlvm_k_push(result, mlvm_k_clone(position))) goto fail;
                position = NULL;
            }
            if (offset != key && !mlvm_k_push(result, mlvm_k_clone(row))) goto fail;
        } else if (ranges) {
            long long end = i + 1 == positions->as.array.len ? length :
                mlvm_k_get(positions->as.array.items[i + 1], "offset")->as.integer;
            copy = mlvm_k_clone(row);
            if (!mlvm_k_put(copy, "end", mlvm_k_integer(end)) || !mlvm_k_array_append(result, copy))
                goto fail;
            copy = NULL;
        } else if (reverse) {
            long long candidate_column;
            candidate = mlvm_value_name(mlvm_k_get(row, "file"));
            if (!mlvm_value_optional_nat(row, "column", 1, &candidate_column)) goto fail;
            if (!strcmp(candidate, file) && key == mlvm_k_get(row, "line")->as.integer &&
                (!column || column == candidate_column) && !mlvm_k_push(result, mlvm_k_integer(offset)))
                goto fail;
        } else if (offset <= key) {
            found = row;
        }
    }
    if (record && position && !mlvm_k_push(result, mlvm_k_clone(position))) goto fail;
    if (record) return mlvm_value_object_field("positions", result);
    if (ranges || reverse) return result;
    mlvm_k_free(result);
    return found ? mlvm_k_clone(found) : mlvm_k_new(MLVM_K_NULL);
fail:
    mlvm_k_free(copy);
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_value *mlvm_interp_debugger(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload), *frames = mlvm_k_get(input, "frames");
    const mlvm_k_value *program = mlvm_k_get(input, "program"), *breakpoints = mlvm_k_get(input, "breakpoints");
    mlvm_k_value *result, *points;
    long long requested, position;
    int set = !strcmp(op, "set_breakpoint"), hit = 0;
    size_t i, length;
    if (!strcmp(op, "map_source_offset"))
        return mlvm_interp_line_table("lookup_offset", payload, options, ctx, error);
    if (!strcmp(op, "inspect_frame")) {
        const mlvm_k_value *selected;
        if (!mlvm_value_kind(frames, MLVM_K_ARRAY) ||
            !mlvm_value_optional_nat(input, "depth", 0, &requested) ||
            (unsigned long long)requested >= frames->as.array.len)
            return mlvm_value_error(error, "debug frame depth out of bounds");
        selected = frames->as.array.items[frames->as.array.len - (size_t)requested - 1];
        if (!mlvm_value_kind(selected, MLVM_K_OBJECT))
            return mlvm_value_error(error, "debug frame is not an activation record");
        return mlvm_k_clone(selected);
    }
    if (!mlvm_value_kind(program, MLVM_K_ARRAY) ||
        (breakpoints && !mlvm_value_kind(breakpoints, MLVM_K_ARRAY)))
        return mlvm_value_error(error, "debugger requires a program and optional breakpoints array");
    length = program->as.array.len;
    if (set) {
        if (!mlvm_value_nat(mlvm_k_get(input, "offset"), &requested) ||
            (unsigned long long)requested >= length)
            return mlvm_value_error(error, "breakpoint offset out of bounds");
    } else {
        if (!mlvm_value_nat(mlvm_k_get(input, "pc"), &requested) ||
            (unsigned long long)requested > length)
            return mlvm_value_error(error, "debug program counter out of bounds");
        if ((unsigned long long)requested < length) ++requested;
    }
    for (i = 0; breakpoints && i < breakpoints->as.array.len; ++i) {
        if (!mlvm_value_nat(breakpoints->as.array.items[i], &position) || (unsigned long long)position >= length)
            return mlvm_value_error(error, "invalid breakpoint");
        if (position == requested) hit = 1;
    }
    if (!set) {
        result = mlvm_interp_stack_execute("step_frame", payload, options, ctx, error);
        if (!result) return NULL;
        if (mlvm_k_put(result, "breakpoint", mlvm_k_bool(hit))) return result;
        goto fail;
    }
    result = mlvm_k_clone(input);
    points = breakpoints ? mlvm_k_clone(breakpoints) : mlvm_k_new(MLVM_K_ARRAY);
    if (!mlvm_k_put(result, "breakpoints", points) ||
        (!hit && !mlvm_k_push(points, mlvm_k_integer(requested)))) goto fail;
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

#endif
