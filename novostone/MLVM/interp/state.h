#ifndef MLVM_INTERP_STATE_H
#define MLVM_INTERP_STATE_H

#include "../support/value_ops.h"

/* State stacks use oldest-first order. Nested operations work on copies and
 * return a new state that can be used as the next input. */
static inline mlvm_k_value *mlvm_interp_stack_record(const mlvm_k_value *input, const char *key,
    const mlvm_k_value *sequence, size_t count)
{
    mlvm_k_value *result = mlvm_k_clone(input);
    if (!mlvm_k_put(result, key, mlvm_value_array_copy(sequence, 0, count))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

static inline const mlvm_k_value *mlvm_interp_scope_find(const mlvm_k_value *scopes, const char *name)
{
    size_t i = scopes->as.array.len;
    const mlvm_k_value *found;
    while (i) {
        found = mlvm_k_get(scopes->as.array.items[--i], name);
        if (found) return found;
    }
    return NULL;
}

static inline mlvm_k_value *mlvm_interp_environment(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *scopes = mlvm_k_get(input, "scopes"), *value = mlvm_k_get(input, "value");
    const mlvm_k_value *scope = mlvm_k_get(input, "scope");
    const char *name = mlvm_value_name(mlvm_k_get(input, "name"));
    mlvm_k_value *result, *copy;
    size_t count, i;
    int push_scope = !strcmp(op, "push_scope"), pop_scope = !strcmp(op, "pop_scope");
    long long limit;
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(scopes, MLVM_K_ARRAY) ||
        !mlvm_value_optional_nat(input, "scope_limit", 4096, &limit))
        return mlvm_value_error(error, "expected scopes array and valid scope limit");
    count = scopes->as.array.len;
    for (i = 0; i < count; ++i)
        if (!mlvm_value_kind(scopes->as.array.items[i], MLVM_K_OBJECT))
            return mlvm_value_error(error, "each scope must be a bindings object");
    if (count > (unsigned long long)limit || (push_scope && count == (unsigned long long)limit))
        return mlvm_value_error(error, "scope limit exceeded");
    if (!push_scope && !count) return mlvm_value_error(error, "scope chain is empty");
    if (pop_scope) return mlvm_interp_stack_record(input, "scopes", scopes, count - 1);
    if (!strcmp(op, "resolve_lexical")) {
        value = name ? mlvm_interp_scope_find(scopes, name) : NULL;
        if (!value) return mlvm_value_error(error, "lexical name is not bound");
        return mlvm_k_clone(value);
    }
    if (push_scope && scope && !mlvm_value_kind(scope, MLVM_K_OBJECT))
        return mlvm_value_error(error, "pushed scope must be a bindings object");
    if (!push_scope && (!name || !value || mlvm_k_get(scopes->as.array.items[count - 1], name)))
        return mlvm_value_error(error, "declaration requires a name and value not already bound in this scope");
    result = mlvm_k_clone(input);
    if (!result) return NULL;
    copy = (mlvm_k_value *)mlvm_k_get(result, "scopes");
    if (push_scope ? !mlvm_k_push(copy, scope ? mlvm_k_clone(scope) : mlvm_k_new(MLVM_K_OBJECT)) :
        !mlvm_k_put(copy->as.array.items[count - 1], name, mlvm_k_clone(value))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

static inline mlvm_k_value *mlvm_interp_frames(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *frames = mlvm_k_get(input, "frames"), *frame = mlvm_k_get(input, "frame");
    mlvm_k_value *result;
    size_t count, i;
    long long limit;
    int push_frame = !strcmp(op, "push_frame"), pop_frame = !strcmp(op, "pop_frame");
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(frames, MLVM_K_ARRAY) ||
        !mlvm_value_optional_nat(input, "frame_limit", 4096, &limit))
        return mlvm_value_error(error, "expected frames array and valid frame limit");
    count = frames->as.array.len;
    for (i = 0; i < count; ++i)
        if (!mlvm_value_kind(frames->as.array.items[i], MLVM_K_OBJECT))
            return mlvm_value_error(error, "each frame must be an object");
    if (count > (unsigned long long)limit || (push_frame && count == (unsigned long long)limit))
        return mlvm_value_error(error, "frame limit exceeded");
    if (push_frame && !mlvm_value_kind(frame, MLVM_K_OBJECT))
        return mlvm_value_error(error, "frame to push must be an object");
    if (pop_frame && !count) return mlvm_value_error(error, "frame stack is empty");
    if (!strcmp(op, "walk_frames")) {
        result = mlvm_k_new(MLVM_K_ARRAY);
        if (!result) return NULL;
        for (i = count; i; --i) {
            if (!mlvm_k_push(result, mlvm_k_clone(frames->as.array.items[i - 1]))) {
                mlvm_k_free(result);
                return NULL;
            }
        }
        return result;
    }
    result = pop_frame ? mlvm_interp_stack_record(input, "frames", frames, count - 1) : mlvm_k_clone(input);
    if (!result) return NULL;
    if (push_frame && !mlvm_k_push((mlvm_k_value *)mlvm_k_get(result, "frames"), mlvm_k_clone(frame)))
        goto fail;
    if (pop_frame && !mlvm_k_put(result, "popped_frame", mlvm_k_clone(frames->as.array.items[count - 1])))
        goto fail;
    if (!mlvm_k_put(result, "frame_pointer", mlvm_k_integer((long long)count - 1 + push_frame - pop_frame)))
        goto fail;
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

/* Environments map variable names to stable cell IDs; closures copy those
 * links, while reads/writes go through the shared cells table in each state. */
static inline mlvm_k_value *mlvm_interp_closure(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload), *cells = mlvm_k_get(input, "cells");
    const mlvm_k_value *captures = mlvm_k_get(input, "captures"), *value = mlvm_k_get(input, "value");
    const mlvm_k_value *scope = mlvm_k_get(input, "environment");
    const char *name = mlvm_value_name(mlvm_k_get(input, "name")), *cell;
    mlvm_k_value *result, *destination;
    int capture = !strcmp(op, "capture_upvalue"), link = !strcmp(op, "link_cell");
    (void)options;
    (void)ctx;
    if (!name || !mlvm_value_kind(cells, MLVM_K_OBJECT) ||
        !mlvm_value_kind(captures, MLVM_K_OBJECT))
        return mlvm_value_error(error, "expected a name, cells and captures");
    cell = mlvm_value_name(capture ? mlvm_k_get(scope, name) :
        link ? mlvm_k_get(input, "cell") : mlvm_k_get(captures, name));
    if (!cell || !mlvm_k_get(cells, cell)) return mlvm_value_error(error, "unknown or expired captured cell");
    if (!strcmp(op, "read_captured")) return mlvm_k_clone(mlvm_k_get(cells, cell));
    if (!capture && !link && !value) return mlvm_value_error(error, "captured-cell write requires a value");
    result = mlvm_k_clone(input);
    if (!result) return NULL;
    destination = (mlvm_k_value *)mlvm_k_get(result, capture || link ? "captures" : "cells");
    if (!mlvm_k_put(destination, capture || link ? name : cell,
                    capture || link ? mlvm_k_string(cell) : mlvm_k_clone(value))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

static inline mlvm_k_value *mlvm_interp_constant_pool(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload), *pool = mlvm_k_get(input, "pool");
    const mlvm_k_value *value = mlvm_k_get(input, "value"), *live = mlvm_k_get(input, "live");
    mlvm_k_value *result, *new_pool, *remap;
    size_t count, i, j;
    long long index, limit;
    int intern = !strcmp(op, "intern_constant"), compact = !strcmp(op, "compact_pool");
    unsigned char *retained = NULL;
    (void)options;
    (void)ctx;
    if (!mlvm_value_kind(pool, MLVM_K_ARRAY) ||
        !mlvm_value_optional_nat(input, "pool_limit", 65536, &limit))
        return mlvm_value_error(error, "expected a constant pool and optional limit");
    count = pool->as.array.len;
    if (count > (unsigned long long)limit)
        return mlvm_value_error(error, "constant pool limit exceeded");
    if (!strcmp(op, "lookup_constant")) {
        if (!mlvm_value_nat(mlvm_k_get(input, "index"), &index) || (unsigned long long)index >= count)
            return mlvm_value_error(error, "constant pool index out of bounds");
        return mlvm_k_clone(pool->as.array.items[index]);
    }
    if (intern) {
        if (!value) return mlvm_value_error(error, "interning requires a value");
        for (i = 0; i < count && !mlvm_value_equal(value, pool->as.array.items[i]); ++i) {}
        if (i == count && i == (unsigned long long)limit)
            return mlvm_value_error(error, "constant pool limit exceeded");
        new_pool = mlvm_k_clone(pool);
        if (i == count && !mlvm_k_push(new_pool, mlvm_k_clone(value))) {
            mlvm_k_free(new_pool);
            return NULL;
        }
        result = mlvm_value_object_field("pool", new_pool);
        if (!mlvm_k_put(result, "index", mlvm_k_integer((long long)i))) goto fail;
        return result;
    }
    if (compact) {
        if (!mlvm_value_kind(live, MLVM_K_ARRAY))
            return mlvm_value_error(error, "compaction requires live constant indices");
        retained = (unsigned char *)calloc(count + 1, 1);
        if (!retained) return NULL;
        for (i = 0; i < live->as.array.len; ++i) {
            if (!mlvm_value_nat(live->as.array.items[i], &index) || (unsigned long long)index >= count) {
                free(retained);
                return mlvm_value_error(error, "live constant index out of bounds");
            }
            retained[index] = 1;
        }
    }
    new_pool = mlvm_k_new(MLVM_K_ARRAY);
    result = mlvm_value_object_field("pool", new_pool);
    remap = mlvm_k_new(MLVM_K_ARRAY);
    if (!mlvm_k_put(result, "remap", remap)) goto fail;
    for (i = 0; i < count; ++i) {
        if (compact && !retained[i]) {
            if (!mlvm_k_push(remap, mlvm_k_new(MLVM_K_NULL))) goto fail;
            continue;
        }
        value = pool->as.array.items[i];
        j = 0;
        if (compact) j = new_pool->as.array.len;
        else while (j < new_pool->as.array.len && !mlvm_value_equal(value, new_pool->as.array.items[j])) ++j;
        if (j == new_pool->as.array.len && !mlvm_k_push(new_pool, mlvm_k_clone(value))) goto fail;
        if (!mlvm_k_push(remap, mlvm_k_integer((long long)j))) goto fail;
    }
    free(retained);
    return result;
fail:
    free(retained);
    mlvm_k_free(result);
    return NULL;
}

/* A watchdog consumes monotonic timestamps supplied by the embedding host.
 * The abort report is an inspectable state rather than a process termination. */
static inline mlvm_k_value *mlvm_interp_watchdog(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *reason = mlvm_k_get(input, "reason"), *deadline = mlvm_k_get(input, "deadline");
    const mlvm_k_value *fuel = mlvm_k_get(input, "fuel");
    long long now, end, remaining;
    mlvm_k_value *report = NULL, *result;
    int abort = !strcmp(op, "abort_with_report"), expired = 0;
    (void)options;
    (void)ctx;
    if (deadline || !abort) {
        if (!mlvm_value_nat(deadline, &end) || !mlvm_value_nat(mlvm_k_get(input, "now"), &now))
            return mlvm_value_error(error, "expected nonnegative monotonic now and deadline");
        expired = now >= end;
    }
    if (fuel && !mlvm_value_nat(fuel, &remaining)) return mlvm_value_error(error, "invalid fuel");
    if (reason && !mlvm_value_name(reason)) return mlvm_value_error(error, "abort reason must be a string");
    result = mlvm_value_object_field("expired", mlvm_k_bool(expired));
    if (!mlvm_k_put(result, "aborted", mlvm_k_bool(abort))) goto fail;
    if (!abort) return result;
    report = mlvm_value_object_field("code", mlvm_k_string(expired ? "watchdog-expired" :
        fuel && !remaining ? "fuel-exhausted" : "aborted"));
    if (!mlvm_k_put(report, "message", reason ? mlvm_k_clone(reason) : mlvm_k_string(
        expired ? "watchdog deadline reached" : fuel && !remaining ? "step fuel exhausted" : "execution aborted")))
        goto fail;
    if (!mlvm_k_object_set(result, "diagnostic", report)) goto fail;
    return result;
fail:
    mlvm_k_free(report);
    mlvm_k_free(result);
    return NULL;
}

/* One signed counter per call site or backedge. Tier requests latch once and
 * remain visible until the owner replaces the counter record. */
static inline mlvm_k_value *mlvm_interp_call_counter(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *hot = mlvm_k_get(input, "hot"), *requested = mlvm_k_get(input, "tier_requested");
    long long count, threshold, increment;
    int inc = !strcmp(op, "increment_counter"), qualifies, request = !strcmp(op, "request_tier_up");
    mlvm_k_value *result;
    (void)options;
    (void)ctx;
    if (!mlvm_value_optional_nat(input, "count", 0, &count) ||
        !mlvm_value_optional_nat(input, "threshold", 100, &threshold) ||
        !mlvm_value_optional_nat(input, "increment", 1, &increment) ||
        (hot && !mlvm_value_kind(hot, MLVM_K_BOOL)) ||
        (requested && !mlvm_value_kind(requested, MLVM_K_BOOL)))
        return mlvm_value_error(error, "invalid call-site counter or threshold");
    if (inc && increment > LLONG_MAX - count) return mlvm_value_error(error, "call counter overflow");
    if (inc) count += increment;
    qualifies = count >= threshold;
    if (!strcmp(op, "check_threshold")) return mlvm_k_bool(qualifies);
    result = mlvm_k_clone(input);
    if (!mlvm_k_put(result, "count", mlvm_k_integer(count)) ||
        !mlvm_k_put(result, "hot", mlvm_k_bool(qualifies || (hot && hot->as.boolean))) ||
        !mlvm_k_put(result, "tier_requested", mlvm_k_bool((request && qualifies) ||
                                                         (requested && requested->as.boolean))) ||
        (request && !mlvm_k_put(result, "tier_up", mlvm_k_bool(qualifies &&
                                            (!requested || !requested->as.boolean))))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

#endif
