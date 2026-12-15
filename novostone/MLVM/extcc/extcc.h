#ifndef MLVM_EXTCC_EXTCC_H
#define MLVM_EXTCC_EXTCC_H

/* The langsys extcc and support modules use _kernelkit's declarative
 * executor, not the algorithms suggested by their operation names.
 * Values are caller-owned opaque pointers; no memory is allocated. */
#include <stddef.h>
#include <string.h>

typedef enum {
    MLVM_EXTCC_MAPPING,
    MLVM_EXTCC_LIST,
    MLVM_EXTCC_TUPLE,
    MLVM_EXTCC_OTHER
} mlvm_extcc_kind;

typedef struct {
    const void *value;
    mlvm_extcc_kind kind;
    /* Python type(data).__name__, needed for validate operations. */
    const char *type_name;
} mlvm_extcc_value;

typedef struct {
    const char *name;
    const char *category;
    const char *stage;
    const char *operations; /* space-separated, in advertised order */
} mlvm_extcc_kernel;

static const mlvm_extcc_kernel mlvm_extcc_kernels[] = {
    {"langsys.extcc.xst", "extcc", "frontend", "define_extension_node register_production compose_tree query_extension_nodes validate_extension_schema serialize_tree deserialize_tree rewrite_extension_subtree"},
    {"langsys.extcc.xpg", "extcc", "frontend", "merge_grammars resolve_extension_point inject_production compute_first_follow build_parse_table detect_ambiguities rewrite_extension_parses generate_combinator"},
    {"langsys.extcc.xtr", "extcc", "middle", "register_type_rule resolve_type check_extension_types unify_cross_extension compute_subtype_rel infer_extension_vars emit_type_diagnostics"},
    {"langsys.extcc.xcg", "extcc", "backend", "register_emission_rule dispatch_extension_emit lower_to_target optimize_extension_code compose_emission_order emit_header_preamble emit_extension_runtime validate_target_constraints"},
    {"langsys.extcc.xweave", "extcc", "middle", "register_pass resolve_pass_order weave_extension_passes detect_pass_conflicts inline_pass_sequences validate_pass_graph schedule_weave rewind_on_extension_change"},
    {"langsys.extcc.xext", "extcc", "frontend", "discover_extensions load_extension validate_extension resolve_dependencies activate_extension deactivate_extension reload_extension query_extension_capability"},
    {"langsys.extcc.xsem", "extcc", "middle", "register_semantic_rule dispatch_extension_check propagate_attributes build_symbol_table check_def_before_use check_reachability analyze_side_effects emit_semantic_diagnostics"},
    {"langsys.extcc.xphase", "extcc", "backend", "register_phase compute_phase_graph schedule_phases detect_phase_cycles parallelize_independent apply_extension_phases record_phase_timing report_phase_status"},
    {"langsys.support.call_graph", "support", "middle", "build_from_ir compute_scc topological_sort detect_recursion"},
    {"langsys.support.lattice_ops", "support", "middle", "compute_meet compute_join check_partial_order enumerate_transfer"}
};

#define MLVM_EXTCC_KERNEL_COUNT (sizeof(mlvm_extcc_kernels) / sizeof(mlvm_extcc_kernels[0]))

static inline const mlvm_extcc_kernel *mlvm_extcc_find(const char *name)
{
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < MLVM_EXTCC_KERNEL_COUNT; ++i)
        if (strcmp(name, mlvm_extcc_kernels[i].name) == 0)
            return &mlvm_extcc_kernels[i];
    return NULL;
}

static inline int mlvm_extcc_has_operation(const mlvm_extcc_kernel *kernel,
                                           const char *operation)
{
    const char *p;
    size_t n;
    if (!kernel || !operation || !*operation) return 0;
    n = strlen(operation);
    p = kernel->operations;
    while (*p) {
        size_t len = strcspn(p, " ");
        if (n == len && strncmp(p, operation, len) == 0) return 1;
        p += len;
        if (*p) ++p;
    }
    return 0;
}

typedef enum {
    MLVM_EXTCC_EXECUTED,
    MLVM_EXTCC_VALIDATION,
    MLVM_EXTCC_PROPAGATION,
    MLVM_EXTCC_UNSUPPORTED,
    MLVM_EXTCC_INVALID_ARGUMENT
} mlvm_extcc_result_kind;

typedef struct {
    mlvm_extcc_result_kind kind;
    /* NULL operation selects the first advertised operation. The default
     * operation is a span (not NUL terminated); use operation_length. */
    const char *operation;
    size_t operation_length;
    mlvm_extcc_value data;
    int valid;   /* validation result */
    int changed; /* propagation result, always false */
} mlvm_extcc_result;

/* payload represents the input mapping. If it contains a "data" key,
 * has_data must be true even when that key's value is Python None. */
static inline mlvm_extcc_result
mlvm_extcc_run(const mlvm_extcc_kernel *kernel, const char *operation,
               mlvm_extcc_value payload, int has_data, mlvm_extcc_value data)
{
    mlvm_extcc_result r = {0};
    if (!kernel || payload.kind != MLVM_EXTCC_MAPPING) {
        r.kind = MLVM_EXTCC_INVALID_ARGUMENT;
        return r;
    }
    r.operation = operation ? operation : kernel->operations;
    r.operation_length = operation ? strlen(operation) : strcspn(kernel->operations, " ");
    r.data = has_data ? data : payload;
    if (operation && !mlvm_extcc_has_operation(kernel, operation)) {
        /* Unsupported operations return the original payload, not data. */
        r.kind = MLVM_EXTCC_UNSUPPORTED;
        r.data = payload;
    } else if (operation && strstr(operation, "validate")) {
        r.kind = MLVM_EXTCC_VALIDATION;
        r.valid = r.data.kind == MLVM_EXTCC_MAPPING ||
                  r.data.kind == MLVM_EXTCC_LIST ||
                  r.data.kind == MLVM_EXTCC_TUPLE;
    } else if (operation && (strstr(operation, "fold") || strstr(operation, "propagat"))) {
        r.kind = MLVM_EXTCC_PROPAGATION;
    } else {
        /* All first advertised operations take the generic branch. */
        r.kind = MLVM_EXTCC_EXECUTED;
    }
    return r;
}

#endif
