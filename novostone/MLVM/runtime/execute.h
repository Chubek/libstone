#ifndef MLVM_RUNTIME_EXECUTE_H
#define MLVM_RUNTIME_EXECUTE_H

#include "inline_cache.h"
#include "rtti.h"

static inline const mlvm_k_value *mlvm_runtime_input(const mlvm_k_value *payload)
{
    const mlvm_k_value *data = mlvm_k_get(payload, "data");
    return data ? data : payload;
}

static inline const char *mlvm_runtime_string(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_STRING && *value->as.string ? value->as.string : NULL;
}

/* GC takes "roots": [id, ...], and "heap": {id: [referent_id, ...]}.
 * The trace includes an ID once even across cycles. Sweep returns a new
 * retained heap and the IDs removed. The explicit roots array is the root map. */
static inline mlvm_k_value *mlvm_runtime_gc(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_runtime_input(payload);
    const mlvm_k_value *heap = mlvm_k_get(input, "heap");
    const mlvm_k_value *roots = mlvm_k_get(input, "roots");
    const mlvm_k_value *references;
    mlvm_k_value *seen = NULL, *queue = NULL, *result = NULL, *retained, *removed;
    const char *id;
    size_t i, child, next;
    int sweep = !strcmp(op, "sweep_unmarked");
    int roots_only = !strcmp(op, "walk_roots");
    (void)options;
    (void)ctx;
    if (!heap || heap->kind != MLVM_K_OBJECT || !roots || roots->kind != MLVM_K_ARRAY) {
        *error = "expected a heap object and roots array"; return NULL;
    }
    /* Reject dangling references even if the referencing object is dead. */
    for (i = 0; i < heap->as.object.len; ++i) {
        references = heap->as.object.values[i];
        if (!*heap->as.object.keys[i] || references->kind != MLVM_K_ARRAY) {
            *error = "heap nodes need nonempty IDs and arrays of referents"; return NULL;
        }
        for (child = 0; child < references->as.array.len; ++child) {
            id = mlvm_runtime_string(references->as.array.items[child]);
            if (!id || !mlvm_k_get(heap, id)) {
                *error = "heap contains a dangling or invalid reference"; return NULL;
            }
        }
    }
    seen = mlvm_k_new(MLVM_K_OBJECT);
    queue = mlvm_k_new(MLVM_K_ARRAY);
    if (!seen || !queue) goto fail;
    references = roots;
    next = 0;
    for (;;) {
        for (i = 0; i < references->as.array.len; ++i) {
            id = mlvm_runtime_string(references->as.array.items[i]);
            if (!id || !mlvm_k_get(heap, id)) {
                *error = "root is missing from heap"; goto fail;
            }
            if (!mlvm_k_get(seen, id) &&
                (!mlvm_k_put(seen, id, mlvm_k_bool(1)) ||
                 !mlvm_k_push(queue, mlvm_k_string(id)))) goto fail;
        }
        if (roots_only || next == queue->as.array.len) break;
        references = mlvm_k_get(heap, queue->as.array.items[next++]->as.string);
    }
    if (!sweep) {
        mlvm_k_free(seen);
        return queue;
    }
    result = mlvm_k_new(MLVM_K_OBJECT);
    if (!result ||
        !mlvm_k_put(result, "heap", mlvm_k_new(MLVM_K_OBJECT)) ||
        !mlvm_k_put(result, "removed", mlvm_k_new(MLVM_K_ARRAY))) goto fail;
    retained = (mlvm_k_value *)mlvm_k_get(result, "heap");
    removed = (mlvm_k_value *)mlvm_k_get(result, "removed");
    for (i = 0; i < heap->as.object.len; ++i) {
        id = heap->as.object.keys[i];
        if (mlvm_k_get(seen, id)) {
            if (!mlvm_k_put(retained, id, mlvm_k_clone(heap->as.object.values[i]))) goto fail;
        } else if (!mlvm_k_push(removed, mlvm_k_string(id))) goto fail;
    }
    mlvm_k_free(seen);
    mlvm_k_free(queue);
    return result;
fail:
    mlvm_k_free(seen);
    mlvm_k_free(queue);
    mlvm_k_free(result);
    return NULL;
}

/* One base per class in "classes": {type: {"base": type|null,
 * "methods": {selector: implementation}}}. resolve_virtual returns the most
 * derived implementation; dynamic_cast_check accepts identity and upcasts
 * of the supplied dynamic receiver type. Unsupported targets return false. */
static inline mlvm_k_value *mlvm_runtime_class_lookup(const char *op,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_runtime_input(payload);
    const mlvm_k_value *classes = mlvm_k_get(input, "classes");
    const char *receiver = mlvm_runtime_string(mlvm_k_get(input, "receiver"));
    int cast = !strcmp(op, "dynamic_cast_check");
    const char *target = mlvm_runtime_string(mlvm_k_get(input, cast ? "target" : "method"));
    const mlvm_k_value *entry, *base, *methods, *method = NULL;
    size_t depth = 0;
    int matches = 0;
    (void)options;
    (void)ctx;
    if (!classes || classes->kind != MLVM_K_OBJECT || !receiver || !target) {
        *error = "expected classes, receiver, and method or cast target"; return NULL;
    }
    while (receiver) {
        entry = mlvm_k_get(classes, receiver);
        if (!entry || entry->kind != MLVM_K_OBJECT || depth++ == classes->as.object.len) {
            *error = "invalid or cyclic class hierarchy"; return NULL;
        }
        if (cast && !strcmp(receiver, target)) matches = 1;
        methods = mlvm_k_get(entry, "methods");
        if (methods && methods->kind != MLVM_K_OBJECT) {
            *error = "expected a methods table"; return NULL;
        }
        if (!cast && !method) method = mlvm_k_get(methods, target);
        base = mlvm_k_get(entry, "base");
        receiver = NULL;
        if (base && base->kind != MLVM_K_NULL) {
            receiver = mlvm_runtime_string(base);
            if (!receiver) { *error = "class base must be a nonempty string or null"; return NULL; }
        }
    }
    if (cast) return mlvm_k_bool(matches);
    if (method) return mlvm_k_clone(method);
    *error = "virtual method is not defined";
    return NULL;
}

/* Frames are ordered youngest first. Each frame may contain "handler"
 * (exception type or "*") and "saved" (an object of callee-saved registers).
 * Search records the first matching frame without modifying the stack. */
static inline mlvm_k_value *mlvm_runtime_unwind(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_runtime_input(payload);
    const mlvm_k_value *frames = mlvm_k_get(input, "frames");
    const mlvm_k_value *frame, *handler, *saved;
    const char *exception = mlvm_runtime_string(mlvm_k_get(input, "exception"));
    size_t i;
    mlvm_k_value *result;
    (void)options;
    (void)ctx;
    if (!frames || frames->kind != MLVM_K_ARRAY) {
        *error = "expected a frames array"; return NULL;
    }
    for (i = 0; i < frames->as.array.len; ++i) {
        frame = frames->as.array.items[i];
        handler = mlvm_k_get(frame, "handler");
        saved = mlvm_k_get(frame, "saved");
        if (frame->kind != MLVM_K_OBJECT || (handler && !mlvm_runtime_string(handler)) ||
            (saved && saved->kind != MLVM_K_OBJECT)) {
            *error = "invalid frame, handler, or saved registers"; return NULL;
        }
    }
    if (!strcmp(op, "unwind_frame") || !strcmp(op, "restore_callee_saved")) {
        if (!frames->as.array.len) { *error = "no frame to unwind"; return NULL; }
        if (!strcmp(op, "restore_callee_saved")) {
            saved = mlvm_k_get(frames->as.array.items[0], "saved");
            return saved ? mlvm_k_clone(saved) : mlvm_k_new(MLVM_K_OBJECT);
        }
        result = mlvm_k_new(MLVM_K_ARRAY);
        if (!result) return NULL;
        for (i = 1; i < frames->as.array.len; ++i) {
            if (!mlvm_k_push(result, mlvm_k_clone(frames->as.array.items[i]))) {
                mlvm_k_free(result); return NULL;
            }
        }
        return result;
    }
    if (!exception) { *error = "expected an exception type"; return NULL; }
    for (i = 0; i < frames->as.array.len; ++i) {
        handler = mlvm_k_get(frames->as.array.items[i], "handler");
        if (handler && (!strcmp(handler->as.string, exception) || !strcmp(handler->as.string, "*")))
            return mlvm_k_integer((long long)i);
    }
    return mlvm_k_new(MLVM_K_NULL);
}

static inline mlvm_k_value *mlvm_runtime_dispatch_cache(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_runtime_input(payload);
    const mlvm_k_value *cache = mlvm_k_get(input, "cache");
    const mlvm_k_value *selector = mlvm_k_get(input, "method");
    const mlvm_k_value *cached_selector = mlvm_k_get(cache, "method");
    mlvm_k_value *resolved = NULL, *result;
    if ((selector && !mlvm_runtime_string(selector)) ||
        (cached_selector && !mlvm_runtime_string(cached_selector)))
        return mlvm_value_error(error, "invalid cache method selector");
    if (selector && cached_selector && !mlvm_value_equal(selector, cached_selector)) {
        if (!strcmp(op, "guard_polymorphic")) return mlvm_k_new(MLVM_K_NULL);
        return mlvm_value_error(error, "cache belongs to a different method");
    }
    if (!strcmp(op, "cache_method")) {
        resolved = mlvm_runtime_class_lookup("resolve_virtual", payload, options, ctx, error);
        if (!resolved) return NULL;
    }
    result = mlvm_runtime_cache_update(op, input, resolved, 1, error);
    mlvm_k_free(resolved);
    if (result && strcmp(op, "guard_polymorphic") && (selector || cached_selector) &&
        !mlvm_k_put(result, "method", mlvm_k_clone(selector ? selector : cached_selector))) {
        mlvm_k_free(result);
        return NULL;
    }
    return result;
}

static inline mlvm_k_executor mlvm_runtime_executor_for(const char *name, const char *operation)
{
    if (!name || !operation) return NULL;
    if (!strcmp(name, "langsys.runtime.gc_support") &&
        (!strcmp(operation, "walk_roots") || !strcmp(operation, "trace_heap") ||
         !strcmp(operation, "mark_reachable") || !strcmp(operation, "sweep_unmarked")))
        return mlvm_runtime_gc;
    if ((!strcmp(name, "langsys.runtime.dyn_dispatch") && !strcmp(operation, "resolve_virtual")) ||
        (!strcmp(name, "langsys.runtime.rtti") && !strcmp(operation, "dynamic_cast_check")))
        return mlvm_runtime_class_lookup;
    if (!strcmp(name, "langsys.runtime.dyn_dispatch") &&
        (!strcmp(operation, "cache_method") || !strcmp(operation, "guard_polymorphic") ||
         !strcmp(operation, "emit_inline_cache")))
        return mlvm_runtime_dispatch_cache;
    if (!strcmp(name, "langsys.runtime.rtti") &&
        (!strcmp(operation, "emit_typeid") || !strcmp(operation, "emit_typeinfo") ||
         !strcmp(operation, "emit_base_offset")))
        return mlvm_runtime_rtti;
    if (!strcmp(name, "langsys.runtime.stack_unwind") &&
        (!strcmp(operation, "unwind_frame") || !strcmp(operation, "restore_callee_saved") ||
         !strcmp(operation, "find_handler") || !strcmp(operation, "phase1_search")))
        return mlvm_runtime_unwind;
    return NULL;
}

#endif
