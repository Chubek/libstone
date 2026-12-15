#ifndef MLVM_INTEROP_KERNELS_H
#define MLVM_INTEROP_KERNELS_H

/*
 * Structural executors from langsys/ffi and langsys/interop.
 * These are not implementations of the advertised FFI/interop operations.
 * Values and strings are borrowed; the caller owns their storage.
 */
#include <stddef.h>
#include <string.h>

typedef enum {
    MLVM_INTEROP_MAPPING, MLVM_INTEROP_LIST, MLVM_INTEROP_TUPLE,
    MLVM_INTEROP_OTHER
} mlvm_interop_kind;

typedef struct {
    mlvm_interop_kind kind;
    const char *type_name; /* Python type name, e.g. "dict", "int" */
    const void *value;
    size_t length;
    int has_length;
} mlvm_interop_value;

typedef struct {
    const char *name;
    const char *category;
    const char *stage;
    const char *operations[4];
} mlvm_interop_kernel;

static const mlvm_interop_kernel mlvm_interop_kernels[] = {
    {"langsys.ffi.abi_lowering", "ffi", "lowering", {"classify_arguments", "assign_registers", "layout_stack", "lower_return"}},
    {"langsys.ffi.callback_bridge", "ffi", "runtime", {"emit_trampoline", "enter_runtime", "marshal_callback", "leave_runtime"}},
    {"langsys.ffi.call_marshalling", "ffi", "lowering", {"pack_arguments", "unpack_results", "convert_scalars", "convert_aggregate"}},
    {"langsys.ffi.closure_conversion", "ffi", "lowering", {"capture_environment", "emit_entry", "adapt_receiver", "release_environment"}},
    {"langsys.ffi.ffi_type_mapping", "ffi", "semantic", {"map_primitive", "map_pointer", "map_struct", "validate_compatibility"}},
    {"langsys.ffi.foreign_exception", "ffi", "runtime", {"encode_exception", "decode_error", "install_personality", "build_landing_pad"}},
    {"langsys.ffi.native_symbol", "ffi", "linking", {"lookup_symbol", "check_version", "apply_visibility", "bind_address"}},
    {"langsys.ffi.ownership_transfer", "ffi", "analysis", {"validate_input", "normalize", "summarize", NULL}},
    {"langsys.ffi.variadic_adapter", "ffi", "lowering", {"promote_arguments", "build_va_list", "read_va_arg", "validate_format"}},
    {"langsys.interop.async_bridge", "interop", "runtime", {"adapt_future", "schedule_task", "propagate_cancel", "propagate_error"}},
    {"langsys.interop.ipc_bridge", "interop", "runtime", {"encode_request", "decode_request", "encode_response", "route_call"}},
    {"langsys.interop.module_bridge", "interop", "linking", {"resolve_imports", "publish_exports", "adapt_module", "check_cycles"}},
    {"langsys.interop.object_protocol", "interop", "middle", {"adapt_layout", "resolve_method", "box_object", "unbox_object"}},
    {"langsys.interop.ownership_bridge", "interop", "runtime", {"retain", "release", "transfer", "validate_lifetime"}},
    {"langsys.interop.plugin_boundary", "interop", "linking", {"load_plugin", "negotiate_capabilities", "bind_entrypoints", "unload_plugin"}},
    {"langsys.interop.serialization_bridge", "interop", "runtime", {"encode_value", "decode_value", "register_schema", "check_version"}},
    {"langsys.interop.version_handshake", "interop", "linking", {"advertise_features", "negotiate_version", "check_compatibility", "report_mismatch"}}
};

#define MLVM_INTEROP_KERNEL_COUNT (sizeof(mlvm_interop_kernels) / sizeof(mlvm_interop_kernels[0]))

static inline const mlvm_interop_kernel *mlvm_interop_find(const char *name)
{
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < MLVM_INTEROP_KERNEL_COUNT; ++i)
        if (strcmp(name, mlvm_interop_kernels[i].name) == 0)
            return &mlvm_interop_kernels[i];
    return NULL;
}

typedef enum {
    MLVM_INTEROP_PASSTHROUGH, /* {data, operation, executed: true} */
    MLVM_INTEROP_VALIDATE,    /* {valid, type} */
    MLVM_INTEROP_NORMALIZE,  /* {data}, mapping keys sorted by caller */
    MLVM_INTEROP_SUMMARIZE,  /* {keys, count} or {count, type} */
    MLVM_INTEROP_UNSUPPORTED
} mlvm_interop_result_kind;

typedef struct {
    mlvm_interop_result_kind kind;
    const char *operation;
    mlvm_interop_value data;
    int valid;
    size_t count;
} mlvm_interop_result;

/*
 * payload is the entire mapping; data, when non-NULL, is its "data" member
 * (including an explicitly null-valued member). NULL operation selects the
 * first advertised operation, as in LangsysKernel.run.
 * Mapping summaries and normalization require caller-side key sorting.
 * Unsupported operations preserve the full payload, not the "data" member.
 */
static inline mlvm_interop_result
mlvm_interop_run(const mlvm_interop_kernel *kernel, const char *operation,
                 mlvm_interop_value payload, const mlvm_interop_value *data)
{
    mlvm_interop_result r;
    size_t i;
    int found = 0;
    r.operation = operation ? operation : (kernel ? kernel->operations[0] : NULL);
    r.data = payload;
    r.kind = MLVM_INTEROP_UNSUPPORTED;
    r.valid = 0;
    r.count = 0;
    if (!kernel || !r.operation) return r;
    for (i = 0; i < 4 && kernel->operations[i]; ++i)
        if (strcmp(r.operation, kernel->operations[i]) == 0) found = 1;
    if (!found) return r;
    if (data) r.data = *data;
    if (strstr(r.operation, "validate")) {
        r.kind = MLVM_INTEROP_VALIDATE;
        r.valid = r.data.kind == MLVM_INTEROP_MAPPING ||
                  r.data.kind == MLVM_INTEROP_LIST ||
                  r.data.kind == MLVM_INTEROP_TUPLE;
    } else if (strcmp(kernel->name, "langsys.ffi.ownership_transfer") == 0 &&
               strcmp(r.operation, "normalize") == 0) {
        r.kind = MLVM_INTEROP_NORMALIZE;
    } else if (strcmp(kernel->name, "langsys.ffi.ownership_transfer") == 0 &&
               strcmp(r.operation, "summarize") == 0) {
        r.kind = MLVM_INTEROP_SUMMARIZE;
        r.count = r.data.has_length ? r.data.length : 1;
    } else {
        r.kind = MLVM_INTEROP_PASSTHROUGH;
    }
    return r;
}

#endif
