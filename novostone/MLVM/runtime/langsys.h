#ifndef MLVM_RUNTIME_LANGSYS_H
#define MLVM_RUNTIME_LANGSYS_H

/* Structural behavior of langsys runtime and memory kernels.  Values and
 * strings are borrowed; the caller owns them and any summary key buffer.
 * This interface does not implement the algorithms named by the operations. */
#include <stddef.h>
#include <string.h>

typedef enum {
    MLVM_RT_DICT, MLVM_RT_LIST, MLVM_RT_TUPLE, MLVM_RT_STR,
    MLVM_RT_INT, MLVM_RT_FLOAT, MLVM_RT_BOOL, MLVM_RT_NONE
} mlvm_rt_kind;

typedef struct mlvm_rt_value mlvm_rt_value;
struct mlvm_rt_value {
    mlvm_rt_kind kind;
    /* Length of dict/list/tuple/str. Dict keys are strings. */
    size_t length;
    const char *const *keys;
    const mlvm_rt_value *items;
};

typedef struct {
    const char *name, *category, *stage;
    const char *const *operations;
    size_t operation_count;
    int extra;
} mlvm_rt_kernel;

#define MLVM_RT_OPS(name, ...) static const char *const name[] = { __VA_ARGS__ }
MLVM_RT_OPS(mlvm_rt_dispatch_ops, "resolve_virtual", "cache_method", "guard_polymorphic", "emit_inline_cache");
MLVM_RT_OPS(mlvm_rt_gc_ops, "walk_roots", "trace_heap", "mark_reachable", "sweep_unmarked");
MLVM_RT_OPS(mlvm_rt_rtti_ops, "emit_typeid", "emit_typeinfo", "dynamic_cast_check", "emit_base_offset");
MLVM_RT_OPS(mlvm_rt_unwind_ops, "unwind_frame", "restore_callee_saved", "find_handler", "phase1_search");
MLVM_RT_OPS(mlvm_rt_extra_ops, "validate_input", "normalize", "summarize");
MLVM_RT_OPS(mlvm_rt_allocator_ops, "select_allocator", "lower_allocate", "lower_deallocate", "size_class");
MLVM_RT_OPS(mlvm_rt_borrow_ops, "infer_borrows", "check_aliasing", "check_moves", "emit_diagnostics");
MLVM_RT_OPS(mlvm_rt_escape_ops, "collect_uses", "propagate_escape", "classify_allocation", "summarize");
MLVM_RT_OPS(mlvm_rt_barrier_ops, "identify_pointer_stores", "insert_write_barrier", "insert_read_barrier", "insert_safepoint");
MLVM_RT_OPS(mlvm_rt_layout_ops, "layout_struct", "layout_union", "layout_array", "layout_object");
MLVM_RT_OPS(mlvm_rt_lifetime_ops, "compute_liveness", "place_drops", "extend_lifetime", "check_use_after_free");
MLVM_RT_OPS(mlvm_rt_region_ops, "infer_regions", "assign_allocations", "insert_region_exit", "coalesce_regions");
MLVM_RT_OPS(mlvm_rt_sanitizer_ops, "instrument_bounds", "instrument_lifetime", "instrument_race", "emit_runtime_hooks");
#undef MLVM_RT_OPS

#define MLVM_RT_KERNEL(n,c,s,o,e) { "langsys." n, c, s, o, sizeof(o)/sizeof((o)[0]), e }
static const mlvm_rt_kernel mlvm_rt_kernels[] = {
    MLVM_RT_KERNEL("runtime.dyn_dispatch", "runtime", "middle", mlvm_rt_dispatch_ops, 0),
    MLVM_RT_KERNEL("runtime.gc_support", "runtime", "middle", mlvm_rt_gc_ops, 0),
    MLVM_RT_KERNEL("runtime.rtti", "runtime", "middle", mlvm_rt_rtti_ops, 0),
    MLVM_RT_KERNEL("runtime.stack_unwind", "runtime", "middle", mlvm_rt_unwind_ops, 0),
    MLVM_RT_KERNEL("runtime.safepoint", "runtime", "analysis", mlvm_rt_extra_ops, 1),
    MLVM_RT_KERNEL("memory.alias_summary", "memory", "analysis", mlvm_rt_extra_ops, 1),
    MLVM_RT_KERNEL("memory.allocator", "memory", "lowering", mlvm_rt_allocator_ops, 0),
    MLVM_RT_KERNEL("memory.borrow_checker", "memory", "semantic", mlvm_rt_borrow_ops, 0),
    MLVM_RT_KERNEL("memory.escape_tracking", "memory", "analysis", mlvm_rt_escape_ops, 0),
    MLVM_RT_KERNEL("memory.gc_barrier", "memory", "lowering", mlvm_rt_barrier_ops, 0),
    MLVM_RT_KERNEL("memory.layout", "memory", "semantic", mlvm_rt_layout_ops, 0),
    MLVM_RT_KERNEL("memory.lifetime", "memory", "analysis", mlvm_rt_lifetime_ops, 0),
    MLVM_RT_KERNEL("memory.region", "memory", "analysis", mlvm_rt_region_ops, 0),
    MLVM_RT_KERNEL("memory.sanitizer", "memory", "lowering", mlvm_rt_sanitizer_ops, 0),
    MLVM_RT_KERNEL("memory.stack_promotion", "memory", "analysis", mlvm_rt_extra_ops, 1)
};
#undef MLVM_RT_KERNEL
#define MLVM_RT_KERNEL_COUNT (sizeof(mlvm_rt_kernels)/sizeof(mlvm_rt_kernels[0]))

typedef enum {
    MLVM_RT_EXECUTED, MLVM_RT_VALIDATION, MLVM_RT_NORMALIZED,
    MLVM_RT_SUMMARY, MLVM_RT_UNCHANGED, MLVM_RT_UNSUPPORTED,
    MLVM_RT_INVALID_ARGUMENT, MLVM_RT_BUFFER_TOO_SMALL, MLVM_RT_UNIMPLEMENTED
} mlvm_rt_result_kind;

typedef struct {
    mlvm_rt_result_kind kind;
    const char *operation;
    const mlvm_rt_value *data;
    const char *type_name;
    size_t count;
    int valid;
    /* The default executor adds normalized=true; _extra does not. */
    int has_normalized_flag;
    /* For mapping summaries and normalization, sorted borrowed keys. */
    const char **sorted_keys;
} mlvm_rt_result;

static inline const mlvm_rt_kernel *mlvm_rt_find_kernel(const char *name) {
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < MLVM_RT_KERNEL_COUNT; ++i)
        if (strcmp(name, mlvm_rt_kernels[i].name) == 0) return &mlvm_rt_kernels[i];
    return NULL;
}

static inline const char *mlvm_rt_type_name(mlvm_rt_kind kind) {
    static const char *const names[] = {"dict", "list", "tuple", "str", "int", "float", "bool", "NoneType"};
    return (unsigned)kind < sizeof(names)/sizeof(names[0]) ? names[kind] : NULL;
}

/* payload must be a mapping with unique string keys. NULL payload is an empty
 * mapping. A NULL operation chooses the first operation. Buffer capacity is
 * required only when returning sorted keys; BUFFER_TOO_SMALL reports count. */
static inline mlvm_rt_result mlvm_rt_run(const mlvm_rt_kernel *kernel,
        const mlvm_rt_value *payload, const char *operation,
        const char **key_buffer, size_t key_capacity) {
    static const mlvm_rt_value empty = { MLVM_RT_DICT, 0, NULL, NULL };
    mlvm_rt_result r = {0};
    const mlvm_rt_value *data;
    size_t i, j;
    if (!kernel || !kernel->operation_count || !kernel->operations ||
        (payload && payload->kind != MLVM_RT_DICT)) {
        r.kind = MLVM_RT_INVALID_ARGUMENT; return r;
    }
    if (!payload) payload = &empty;
    if (payload->length && (!payload->keys || !payload->items)) {
        r.kind = MLVM_RT_INVALID_ARGUMENT; return r;
    }
    for (i = 0; i < kernel->operation_count; ++i) {
        if (!kernel->operations[i]) { r.kind = MLVM_RT_INVALID_ARGUMENT; return r; }
    }
    for (i = 0; i < payload->length; ++i) {
        if (!payload->keys[i]) { r.kind = MLVM_RT_INVALID_ARGUMENT; return r; }
        for (j = 0; j < i; ++j)
            if (!strcmp(payload->keys[i], payload->keys[j])) {
                r.kind = MLVM_RT_INVALID_ARGUMENT; return r;
            }
    }
    r.operation = operation ? operation : kernel->operations[0];
    for (i = 0; i < kernel->operation_count; ++i)
        if (!strcmp(r.operation, kernel->operations[i])) break;
    if (i == kernel->operation_count) {
        r.kind = MLVM_RT_UNSUPPORTED; r.data = payload; return r;
    }
    data = payload;
    for (i = 0; i < payload->length; ++i) {
        if (!strcmp(payload->keys[i], "data")) data = &payload->items[i];
    }
    r.data = data;
    r.type_name = mlvm_rt_type_name(data->kind);
    if (!r.type_name || (data->kind == MLVM_RT_DICT && data->length && !data->keys)) {
        r.kind = MLVM_RT_INVALID_ARGUMENT; return r;
    }
    if (data->kind == MLVM_RT_DICT) {
        for (i = 0; i < data->length; ++i) {
            if (!data->keys[i]) { r.kind = MLVM_RT_INVALID_ARGUMENT; return r; }
            for (j = 0; j < i; ++j)
                if (!strcmp(data->keys[i], data->keys[j])) {
                    r.kind = MLVM_RT_INVALID_ARGUMENT; return r;
                }
        }
    }
    if (!strcmp(r.operation, "validate_input")) {
        r.kind = MLVM_RT_VALIDATION;
        r.valid = data->kind == MLVM_RT_DICT || data->kind == MLVM_RT_LIST || data->kind == MLVM_RT_TUPLE;
    } else if (!strcmp(r.operation, "summarize")) {
        r.kind = MLVM_RT_SUMMARY;
        r.count = data->kind <= MLVM_RT_STR ? data->length : 1;
    } else if (!strcmp(r.operation, "normalize")) {
        r.kind = MLVM_RT_NORMALIZED;
        r.has_normalized_flag = !kernel->extra;
        if (data->kind == MLVM_RT_DICT) r.count = data->length;
    } else {
        r.kind = MLVM_RT_UNIMPLEMENTED;
    }
    if ((r.kind == MLVM_RT_SUMMARY || r.kind == MLVM_RT_NORMALIZED) && data->kind == MLVM_RT_DICT) {
        if (key_capacity < data->length || (data->length && !key_buffer)) {
            r.kind = MLVM_RT_BUFFER_TOO_SMALL; r.count = data->length; return r;
        }
        for (i = 0; i < data->length; ++i) {
            if (!data->keys[i]) { r.kind = MLVM_RT_INVALID_ARGUMENT; return r; }
            j = i;
            while (j && strcmp(key_buffer[j - 1], data->keys[i]) > 0) {
                key_buffer[j] = key_buffer[j - 1]; --j;
            }
            key_buffer[j] = data->keys[i];
        }
        r.sorted_keys = key_buffer;
    }
    return r;
}
#endif
