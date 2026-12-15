#ifndef MLVM_TRANSFORM_LANGSYS_H
#define MLVM_TRANSFORM_LANGSYS_H

/* Executable subset of langsys' declarative transform kernels.
 * Data is borrowed and never mutated.  This API does not perform optimization. */
#include <stddef.h>
#include <string.h>

typedef struct {
    const char *name;
    const char *operations[5]; /* NULL terminated */
} mlvm_transform_kernel;

static const mlvm_transform_kernel mlvm_transform_kernels[] = {
    {"optimization.common_subexpression_elimination", {"find_common_subexpressions", "reuse_values", NULL}},
    {"optimization.constant_folding", {"fold_constants", "propagate_literals", NULL}},
    {"optimization.copy_propagation", {"propagate_copies", "collapse_moves", NULL}},
    {"optimization.dead_code_elimination", {"eliminate_dead_code", "prune_unreachable", NULL}},
    {"optimization.dead_store_elimination", {"remove_dead_stores", "trim_memory_writes", NULL}},
    {"optimization.global_value_numbering", {"number_values", "merge_equivalences", NULL}},
    {"optimization.inlining", {"inline_calls", "clone_function_body", NULL}},
    {"optimization.loop_interchange", {"interchange_loops", "reshape_iteration_space", NULL}},
    {"optimization.loop_unrolling", {"unroll_loops", "replicate_bodies", NULL}},
    {"optimization.scalar_replacement_of_aggregates", {"split_aggregates", "promote_fields", NULL}},
    {"optimization.sparse_conditional_constant_propagation", {"propagate_constants", "prune_feasible_edges", NULL}},
    {"optimization.strength_reduction", {"reduce_strength", "rewrite_inductions", NULL}},
    {"transformer.loop_unswitch", {"find_invariant_condition", "clone_loop_body", "hoist_branch_outside", NULL}},
    {"transformer.outlining", {"find_cold_region", "extract_to_function", "insert_call", "remap_returns", NULL}},
    {"transformer.scalar_replacement", {"find_aggregate_alloca", "split_into_scalars", "rewrite_accesses", "dead_aggregate_removal", NULL}}
};

typedef enum {
    MLVM_TRANSFORM_UNSUPPORTED = 0,
    MLVM_TRANSFORM_PASSTHROUGH,
    MLVM_TRANSFORM_UNCHANGED
} mlvm_transform_result_kind;

typedef struct {
    mlvm_transform_result_kind kind;
    const char *operation;
    const void *data;
    /* UNCHANGED corresponds to changed=false and an empty diagnostics list;
       PASSTHROUGH corresponds to executed=true and operation. */
} mlvm_transform_result;

static inline const mlvm_transform_kernel *
mlvm_transform_find_kernel(const char *name)
{
    size_t i;
    if (!name) return NULL;
    if (strncmp(name, "langsys.", 8) == 0) name += 8;
    for (i = 0; i < sizeof mlvm_transform_kernels / sizeof mlvm_transform_kernels[0]; ++i)
        if (strcmp(name, mlvm_transform_kernels[i].name) == 0)
            return &mlvm_transform_kernels[i];
    return NULL;
}

/* If operation is NULL, use the first advertised operation, as KERNEL.run does.
 * Pass the payload's "data" value when present, otherwise the payload itself. */
static inline mlvm_transform_result
mlvm_transform_run(const mlvm_transform_kernel *kernel, const char *operation,
                   const void *data)
{
    mlvm_transform_result r = {MLVM_TRANSFORM_UNSUPPORTED, operation, data};
    size_t i;
    if (!kernel) return r;
    if (!operation) operation = kernel->operations[0];
    r.operation = operation;
    if (!operation) return r;
    for (i = 0; i < 5 && kernel->operations[i]; ++i)
        if (strcmp(operation, kernel->operations[i]) == 0) {
            r.kind = strstr(operation, "fold") || strstr(operation, "propagat")
                ? MLVM_TRANSFORM_UNCHANGED : MLVM_TRANSFORM_PASSTHROUGH;
            return r;
        }
    return r;
}

#endif
