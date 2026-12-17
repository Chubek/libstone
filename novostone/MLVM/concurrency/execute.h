#ifndef MLVM_CONCURRENCY_EXECUTE_H
#define MLVM_CONCURRENCY_EXECUTE_H

#include "../kernel.h"
#include <limits.h>
#include <stdint.h>

static inline int mlvm_concurrency_append_pair(mlvm_k_value *result, size_t i, size_t j)
{
    mlvm_k_value *pair = mlvm_k_new(MLVM_K_ARRAY);
    if (!pair) return 0;
    if (!mlvm_k_push(pair, mlvm_k_integer((long long)i)) ||
        !mlvm_k_push(pair, mlvm_k_integer((long long)j))) {
        mlvm_k_free(pair); return 0;
    }
    return mlvm_k_push(result, pair);
}

/* Event positions are IDs. "events" is an ordered array of objects with
 * nonnegative integer "thread" IDs. Array order within a thread is program
 * order. "sync" is an optional array of explicit [from, to] event positions.
 * The trace author supplies synchronization and exact memory locations.
 * A memory access has string "location", boolean "write", and optional bool
 * "atomic". Omit all three fields for events with no memory access.
 * Returns ordered pairs (reachability or unordered races). */
static inline mlvm_k_value *mlvm_concurrency_trace(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_k_get(payload, "data");
    const mlvm_k_value *events, *sync, *event, *item, *from, *to;
    const mlvm_k_value *left, *right, *left_location, *right_location;
    const mlvm_k_value *left_write, *right_write, *left_atomic, *right_atomic;
    unsigned char *edges = NULL;
    size_t i, j, k, n;
    mlvm_k_value *result = NULL;
    int races = !strcmp(op, "detect_data_races");
    (void)options;
    (void)ctx;
    if (!input) input = payload;
    events = mlvm_k_get(input, "events");
    sync = mlvm_k_get(input, "sync");
    if (!events || events->kind != MLVM_K_ARRAY || (sync && sync->kind != MLVM_K_ARRAY)) {
        *error = "expected an events array and optional sync edges"; return NULL;
    }
    n = events->as.array.len;
    if (n > LLONG_MAX || (n && n > SIZE_MAX / n)) {
        *error = "event count is too large"; return NULL;
    }
    result = mlvm_k_new(MLVM_K_ARRAY);
    edges = (unsigned char *)calloc(n ? n * n : 1, 1);
    if (!result || !edges) goto fail;
    for (i = 0; i < n; ++i) {
        const mlvm_k_value *thread;
        event = events->as.array.items[i];
        thread = mlvm_k_get(event, "thread");
        left_location = mlvm_k_get(event, "location");
        left_write = mlvm_k_get(event, "write");
        left_atomic = mlvm_k_get(event, "atomic");
        if (!thread || thread->kind != MLVM_K_INTEGER || thread->as.integer < 0 ||
            (left_location && (left_location->kind != MLVM_K_STRING || !*left_location->as.string ||
                               !left_write || left_write->kind != MLVM_K_BOOL)) ||
            (!left_location && (left_write || left_atomic)) ||
            (left_atomic && left_atomic->kind != MLVM_K_BOOL)) {
            *error = "invalid event thread or memory access"; goto fail;
        }
        /* Link the nearest predecessor in the same thread. */
        for (j = i; j > 0; --j) {
            item = mlvm_k_get(events->as.array.items[j - 1], "thread");
            if (thread->as.integer == item->as.integer) {
                edges[(j - 1) * n + i] = 1;
                break;
            }
        }
    }
    if (sync) for (i = 0; i < sync->as.array.len; ++i) {
        item = sync->as.array.items[i];
        if (item->kind != MLVM_K_ARRAY || item->as.array.len != 2) {
            *error = "sync edge must contain two event positions"; goto fail;
        }
        from = item->as.array.items[0];
        to = item->as.array.items[1];
        if (from->kind != MLVM_K_INTEGER || to->kind != MLVM_K_INTEGER ||
            from->as.integer < 0 || to->as.integer < 0 ||
            (unsigned long long)from->as.integer >= n || (unsigned long long)to->as.integer >= n) {
            *error = "sync edge references an unknown event"; goto fail;
        }
        j = (size_t)from->as.integer;
        k = (size_t)to->as.integer;
        edges[j * n + k] = 1;
    }
    for (k = 0; k < n; ++k)
        for (i = 0; i < n; ++i)
            if (edges[i * n + k])
                for (j = 0; j < n; ++j)
                    edges[i * n + j] |= edges[k * n + j];
    for (i = 0; i < n; ++i)
        if (edges[i * n + i]) { *error = "happens-before graph contains a cycle"; goto fail; }
    for (i = 0; i < n; ++i) {
        left = events->as.array.items[i];
        left_location = mlvm_k_get(left, "location");
        left_write = mlvm_k_get(left, "write");
        left_atomic = mlvm_k_get(left, "atomic");
        for (j = races ? i + 1 : 0; j < n; ++j) {
            if (!races) {
                if (edges[i * n + j] && !mlvm_concurrency_append_pair(result, i, j)) goto fail;
                continue;
            }
            if (edges[i * n + j] || edges[j * n + i] || !left_location) continue;
            right = events->as.array.items[j];
            right_location = mlvm_k_get(right, "location");
            right_write = mlvm_k_get(right, "write");
            right_atomic = mlvm_k_get(right, "atomic");
            if (right_location && !strcmp(left_location->as.string, right_location->as.string) &&
                (left_write->as.boolean || right_write->as.boolean) &&
                !(left_atomic && left_atomic->as.boolean && right_atomic && right_atomic->as.boolean) &&
                !mlvm_concurrency_append_pair(result, i, j)) goto fail;
        }
    }
    free(edges);
    return result;
fail:
    free(edges);
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_executor mlvm_concurrency_executor_for(const char *name, const char *operation)
{
    if (!name || !operation) return NULL;
    if ((!strcmp(name, "langsys.concurrency.happens_before") && !strcmp(operation, "build_happens_before")) ||
        (!strcmp(name, "langsys.concurrency.race_detection") && !strcmp(operation, "detect_data_races")))
        return mlvm_concurrency_trace;
    return NULL;
}

#endif
