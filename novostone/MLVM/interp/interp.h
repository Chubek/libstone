#ifndef MLVM_INTERP_INTERP_H
#define MLVM_INTERP_INTERP_H

/* Legacy borrowed views of source declarations and fallback payloads.
 * Use mlvm_catalog_kernel() and mlvm_kernel_run() with the owned value API
 * to execute the supported interpreter operations. */
#include <stddef.h>
#include <string.h>

typedef struct {
    const char *name;
    const char *stage;
    const char *operations; /* pipe-separated, in advertised order */
} mlvm_interp_kernel;

static const mlvm_interp_kernel mlvm_interp_kernels[] = {
    {"builtin_dispatch", "runtime", "register_builtin|check_arity|dispatch_builtin|fallback_slowpath"},
    {"bytecode_decoder", "lowering", "decode_instruction|decode_stream|disassemble"},
    {"bytecode_encoder", "lowering", "encode_instruction|resolve_labels|pack_operands|assemble_unit"},
    {"bytecode_verifier", "analysis", "check_stack_depth|check_jump_targets|check_type_state|check_operand_bounds"},
    {"call_counter", "runtime", "increment_counter|check_threshold|mark_hot|request_tier_up"},
    {"closure", "runtime", "capture_upvalue|link_cell|read_captured|write_captured"},
    {"constant_pool", "runtime", "intern_constant|dedupe_constants|lookup_constant|compact_pool"},
    {"control_flow", "runtime", "eval_branch|patch_jump|chain_calls|sequence_returns"},
    {"cps_eval", "runtime", "build_continuation|apply_continuation|trampoline_step|run_cps"},
    {"debugger", "runtime", "set_breakpoint|single_step|inspect_frame|map_source_offset"},
    {"deopt", "runtime", "bailout_to_interp|reconstruct_frame|flush_caches|resume_interpreted"},
    {"dispatch", "runtime", "select_strategy|build_dispatch_table|thread_code|step_frame"},
    {"environment_chain", "runtime", "push_scope|pop_scope|declare_binding|resolve_lexical"},
    {"exception", "runtime", "push_handler|throw_error|dispatch_catch|restore_resume_point"},
    {"frame", "runtime", "push_frame|pop_frame|walk_frames|restore_frame_pointer"},
    {"inline_cache", "runtime", "guard_shape|fill_cache|probe_cache|handle_miss"},
    {"instruction_trace", "analysis", "validate_input|normalize|summarize"},
    {"line_table", "lowering", "record_position|build_ranges|lookup_offset|reverse_lookup"},
    {"method_dispatch", "runtime", "lookup_method|walk_mro|bind_method_slot|call_bound"},
    {"native_bindings", "runtime", "register_native|marshal_arguments|invoke_native|propagate_native_error"},
    {"object_model", "runtime", "box_value|unbox_value|read_field|construct_instance"},
    {"opcode", "lowering", "define_opcode|assign_codes|layout_operands|emit_metadata"},
    {"osr", "runtime", "check_osr_point|transfer_frame_state|swap_entry|resume_compiled"},
    {"peephole", "transform", "fold_adjacent|eliminate_redundant_store|thread_jumps|rewrite_stream"},
    {"polymorphic_inline_cache", "runtime", "record_shape|transition_megamorphic|guard_multi_hit|evict_entry"},
    {"register_vm", "runtime", "read_register|write_register|eval_three_address|check_register_bounds"},
    {"resource_limits", "runtime", "set_step_budget|consume_fuel|check_watchdog|abort_with_report"},
    {"stack_vm", "runtime", "push_operand|pop_operand|eval_binop|guard_stack_limits"},
    {"tail_call", "runtime", "detect_tail_position|reuse_caller_frame|convert_to_loop|run_tail_sequence"},
    {"tree_eval", "runtime", "eval_expression|exec_statement|lookup_scoped|reduce_node"},
    {"value_tagging", "runtime", "tag_immediate|tag_pointer|check_tag|untag_value"}
};

#define MLVM_INTERP_KERNEL_COUNT (sizeof(mlvm_interp_kernels) / sizeof(mlvm_interp_kernels[0]))

/* `type_name` is the Python type name; length applies when has_length is set.
 * The host owns the payload representation and supplies data separately:
 * data_present distinguishes a missing "data" key from a present null. */
typedef struct {
    const void *object;
    const char *type_name;
    size_t length;
    int has_length;
    int is_mapping;
    int is_list_or_tuple;
} mlvm_interp_value;

typedef enum {
    MLVM_INTERP_UNSUPPORTED,
    MLVM_INTERP_GENERIC,
    MLVM_INTERP_UNCHANGED_FOLD,
    MLVM_INTERP_VALIDATE,
    MLVM_INTERP_NORMALIZE,
    MLVM_INTERP_SUMMARIZE
} mlvm_interp_result_kind;

typedef struct {
    mlvm_interp_result_kind kind;
    mlvm_interp_value value;
    /* For the default operation, points into kernel->operations and is not
     * NUL terminated; otherwise points to the supplied operation string. */
    const char *operation;
    size_t operation_length;
    int valid;
    size_t count;
} mlvm_interp_result;

static inline const mlvm_interp_kernel *mlvm_interp_find(const char *name)
{
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < MLVM_INTERP_KERNEL_COUNT; ++i)
        if (strcmp(name, mlvm_interp_kernels[i].name) == 0)
            return &mlvm_interp_kernels[i];
    return NULL;
}

/* Return a view of the behavior of KERNEL.run(), not an interpreter result.
 * For mapping normalize/summarize, the caller must sort stringified keys, as
 * Python's executor does. On unsupported operations value is the full payload.
 * NULL operation means the default first operation. */
static inline mlvm_interp_result
mlvm_interp_run(const mlvm_interp_kernel *kernel, const char *operation,
                mlvm_interp_value payload, int data_present,
                mlvm_interp_value data)
{
    mlvm_interp_result r = {0};
    const char *p, *end;
    size_t n;
    r.value = payload;
    if (!kernel) return r;
    if (!operation) {
        operation = kernel->operations;
        end = strchr(operation, '|');
        n = end ? (size_t)(end - operation) : strlen(operation);
    } else {
        n = strlen(operation);
    }
    r.operation = operation;
    r.operation_length = n;
    for (p = kernel->operations; *p; p = *end ? end + 1 : end) {
        end = strchr(p, '|');
        if (!end) end = p + strlen(p);
        if ((size_t)(end - p) == n && strncmp(p, operation, n) == 0)
            break;
    }
    if (!*p) return r;
    r.value = data_present ? data : payload;
    if (strcmp(kernel->name, "instruction_trace") == 0) {
        if (n == 14 && strncmp(operation, "validate_input", n) == 0) {
            r.kind = MLVM_INTERP_VALIDATE;
            r.valid = r.value.is_mapping || r.value.is_list_or_tuple;
        } else if (n == 9 && strncmp(operation, "normalize", n) == 0) {
            r.kind = MLVM_INTERP_NORMALIZE;
        } else {
            r.kind = MLVM_INTERP_SUMMARIZE;
            r.count = r.value.has_length ? r.value.length : 1;
        }
    } else if (n == 13 && strncmp(operation, "fold_adjacent", n) == 0) {
        r.kind = MLVM_INTERP_UNCHANGED_FOLD;
    } else {
        r.kind = MLVM_INTERP_GENERIC;
    }
    return r;
}

#endif
