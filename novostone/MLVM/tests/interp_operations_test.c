#include "MLVM/catalog.h"
#include "MLVM/ir/compiler.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

#define I mlvm_k_integer
#define S mlvm_k_string
#define B mlvm_k_bool
#define C mlvm_k_clone
#define O(...) record(__VA_ARGS__, (const char *)NULL)
#define A(...) list(__VA_ARGS__, (mlvm_k_value *)NULL)
#define E() mlvm_k_new(MLVM_K_ARRAY)
#define N() mlvm_k_new(MLVM_K_NULL)

static mlvm_k_value *record(const char *key, ...)
{
    mlvm_k_value *result = mlvm_k_new(MLVM_K_OBJECT);
    va_list arguments;
    assert(result);
    va_start(arguments, key);
    while (key) {
        assert(mlvm_k_put(result, key, va_arg(arguments, mlvm_k_value *)));
        key = va_arg(arguments, const char *);
    }
    va_end(arguments);
    return result;
}

static mlvm_k_value *list(mlvm_k_value *value, ...)
{
    mlvm_k_value *result = E();
    va_list arguments;
    assert(result);
    va_start(arguments, value);
    while (value) {
        assert(mlvm_k_push(result, value));
        value = va_arg(arguments, mlvm_k_value *);
    }
    va_end(arguments);
    return result;
}

static mlvm_k_value *run(const char *name, const char *op, mlvm_k_value *input, int success)
{
    const mlvm_catalog_entry *entry = mlvm_catalog_find(name);
    mlvm_k_value *options = O("operation", S(op)), *envelope, *value;
    const mlvm_k_value *result, *diagnostic, *status;
    assert(entry);
    envelope = mlvm_ilkern_run(name, input, options);
    assert(envelope);
    if (!strncmp(name, "langsys.", 8)) {
        mlvm_kernel kernel;
        mlvm_k_value *metadata = NULL;
        assert(mlvm_catalog_kernel(entry, NULL, NULL, &kernel, &metadata));
        mlvm_k_value *direct = mlvm_kernel_run(&kernel, input, options);
        assert(direct && mlvm_value_equal(direct, envelope));
        mlvm_k_free(direct);
        mlvm_k_free(metadata);
    }
    result = mlvm_k_get(envelope, "result");
    status = mlvm_k_get(result, "status");
    assert(status && status->kind == MLVM_K_STRING);
    if (success && strcmp(status->as.string, "ok")) {
        diagnostic = mlvm_k_get(result, "diagnostics")->as.array.items[0];
        fprintf(stderr, "%s.%s: %s\n", name, op, mlvm_k_get(diagnostic, "message")->as.string);
    }
    assert(!strcmp(status->as.string, success ? "ok" : "error"));
    if (!success) {
        diagnostic = mlvm_k_get(result, "diagnostics")->as.array.items[0];
        assert(!strcmp(mlvm_k_get(diagnostic, "code")->as.string, "invalid-input"));
    }
    value = C(mlvm_k_get(result, "value"));
    mlvm_k_free(envelope);
    mlvm_k_free(options);
    mlvm_k_free(input);
    return value;
}

static void check(mlvm_k_value *actual, mlvm_k_value *expected)
{
    assert(mlvm_value_equal(actual, expected));
    mlvm_k_free(actual);
    mlvm_k_free(expected);
}

static void field(mlvm_k_value *actual, const char *key, mlvm_k_value *expected)
{
    check(C(mlvm_k_get(actual, key)), expected);
    mlvm_k_free(actual);
}

#define RUN(family, operation, input) run("langsys." family, operation, input, 1)
#define BAD(family, operation, input) mlvm_k_free(run("langsys." family, operation, input, 0))

static mlvm_k_value *bytecode_table(void)
{
    return A(O("name", S("push"), "code", I(20), "operands", A(S("i16")), "pushes", A(S("int"))),
             O("name", S("jump"), "code", I(21), "flow", S("jump"), "operands", A(S("target"))),
             O("name", S("ret"), "code", I(22), "flow", S("return"), "pops", A(S("int"))));
}

static mlvm_k_value *bytecode_input(void)
{
    return O("opcode_table", bytecode_table(), "bytecode", A(I(20), I(254), I(255), I(21),
                                                           I(8), I(0), I(0), I(0), I(22)));
}

static mlvm_k_value *assembly_input(void)
{
    return O("opcode_table", bytecode_table(), "instructions",
        A(O("opcode", S("push"), "operands", A(I(-2))),
          O("opcode", S("jump"), "operands", A(S("exit"))),
          O("label", S("exit")), O("opcode", S("ret"))));
}

static void test_bytecode(void)
{
    mlvm_k_value *payload = bytecode_input(), *value, *rows;
    field(RUN("interp.bytecode_encoder", "assemble_unit", assembly_input()), "bytecode",
          C(mlvm_k_get(payload, "bytecode")));
    value = RUN("interp.bytecode_encoder", "resolve_labels", assembly_input());
    rows = (mlvm_k_value *)mlvm_k_get(value, "instructions");
    check(C(mlvm_k_get(rows->as.array.items[1], "operands")), A(I(8)));
    mlvm_k_free(value);
    field(RUN("interp.bytecode_encoder", "encode_instruction",
        O("opcode_table", bytecode_table(), "instruction", O("opcode", S("push"), "operands", A(I(-256))))),
        "bytecode", A(I(20), I(0), I(255)));
    field(RUN("interp.bytecode_encoder", "pack_operands",
        O("opcode_table", bytecode_table(), "instruction", O("opcode", S("push"), "operands", A(I(-256))))),
        "bytecode", A(I(0), I(255)));
    field(RUN("interp.bytecode_decoder", "decode_instruction", C(payload)), "operands", A(I(-2)));
    value = RUN("interp.bytecode_decoder", "decode_stream", C(payload));
    rows = (mlvm_k_value *)mlvm_k_get(value, "instructions");
    assert(rows->as.array.len == 3);
    check(C(mlvm_k_get(rows->as.array.items[2], "offset")), I(8));
    mlvm_k_free(value);
    field(RUN("interp.bytecode_decoder", "disassemble", C(payload)), "disassembly",
          A(S("0: push -2"), S("3: jump 8"), S("8: ret")));
    field(RUN("interp.bytecode_verifier", "check_jump_targets", C(payload)), "valid", B(1));
    field(RUN("interp.bytecode_verifier", "check_stack_depth", C(payload)), "max_stack_depth", I(1));
    field(RUN("interp.bytecode_verifier", "check_type_state", C(payload)), "max_stack_depth", I(1));
    field(RUN("interp.bytecode_verifier", "check_operand_bounds", C(payload)), "valid", B(1));
    BAD("interp.bytecode_decoder", "decode_stream", O("opcode_table", bytecode_table(), "bytecode", A(I(20))));
    BAD("interp.bytecode_verifier", "check_jump_targets", O("opcode_table", bytecode_table(), "bytecode",
        A(I(21), I(1), I(0), I(0), I(0))));
    BAD("interp.bytecode_verifier", "check_stack_depth", O("opcode_table", bytecode_table(), "bytecode", A(I(22))));
    BAD("interp.bytecode_verifier", "check_type_state",
        O("opcode_table", bytecode_table(), "bytecode", A(I(22)), "entry_types", A(S("float"))));
    BAD("interp.bytecode_verifier", "check_operand_bounds",
        O("opcode_table", A(O("name", S("load"), "code", I(42), "operands", A(S("constant")))),
          "bytecode", A(I(42), I(9), I(0), I(0), I(0)), "constant_count", I(9)));
    check(RUN("interp.dispatch", "select_strategy", O("computed_goto", B(1))), S("table"));
    field(RUN("interp.dispatch", "build_dispatch_table", C(payload)), "dispatch_table",
          A(O("code", I(20), "handler", S("push")), O("code", I(21), "handler", S("jump")),
            O("code", I(22), "handler", S("ret"))));
    value = RUN("interp.dispatch", "thread_code", C(payload));
    rows = (mlvm_k_value *)mlvm_k_get(value, "threaded");
    check(C(mlvm_k_get(rows->as.array.items[1], "handler")), S("jump"));
    mlvm_k_free(value);
    field(RUN("interp.opcode", "define_opcode", O("opcode_table", bytecode_table(), "instruction", O("name", S("nop")))),
          "opcode_table",
          A(O("name", S("push"), "code", I(20), "operands", A(S("i16")), "pushes", A(S("int"))),
            O("name", S("jump"), "code", I(21), "flow", S("jump"), "operands", A(S("target"))),
            O("name", S("ret"), "code", I(22), "flow", S("return"), "pops", A(S("int"))),
            O("name", S("nop"), "code", I(0))));
    field(RUN("interp.opcode", "assign_codes",
        O("opcode_table", A(O("name", S("push")), O("name", S("ret"), "code", I(0))))), "opcode_table",
        A(O("name", S("push"), "code", I(1)), O("name", S("ret"), "code", I(0))));
    check(RUN("interp.opcode", "layout_operands", O("operands", A(S("i16"), S("i64")))),
        A(O("kind", S("i16"), "offset", I(1), "width", I(2)),
          O("kind", S("i64"), "offset", I(3), "width", I(8))));
    value = RUN("interp.opcode", "emit_metadata", C(payload));
    rows = (mlvm_k_value *)mlvm_k_get(value, "opcode_table");
    check(C(mlvm_k_get(rows->as.array.items[1], "layout")),
          A(O("kind", S("target"), "offset", I(1), "width", I(4))));
    mlvm_k_free(value);
    value = run("ilkern.interp", "encode_bytecode", assembly_input(), 1);
    check(C(mlvm_k_get(mlvm_k_get(value, "value"), "bytecode")), C(mlvm_k_get(payload, "bytecode")));
    mlvm_k_free(value);
    field(run("ilkern.interp", "decode_bytecode", C(payload), 1), "routed_operation", S("decode_stream"));
    field(run("ilkern.interp", "verify_bytecode", C(payload), 1), "routed_operation", S("check_operand_bounds"));
    field(run("ilkern.interp", "build_dispatch_table", C(payload), 1), "routed_operation", S("build_dispatch_table"));
    mlvm_k_free(payload);
}

static void test_values_and_graphs(void)
{
    mlvm_k_value *state, *graph, *classes, *input;
    graph = RUN("support.call_graph", "build_from_ir",
        O("functions", A(O("name", S("main"), "blocks", A(O("instructions",
            A(O("opcode", S("call"), "callee", S("external")))))))));
    check(C(graph), O("main", A(S("external")), "external", E()));
    check(RUN("support.call_graph", "topological_sort", C(graph)), A(S("external"), S("main")));
    check(RUN("support.call_graph", "compute_scc", graph), A(A(S("external")), A(S("main"))));
    graph = O("a", A(S("b")), "b", A(S("a")), "self", A(S("self")), "leaf", E());
    check(RUN("support.call_graph", "detect_recursion", C(graph)), A(A(S("b"), S("a")), A(S("self"))));
    BAD("support.call_graph", "topological_sort", graph);
    check(RUN("support.lattice_ops", "enumerate_transfer",
        O("elements", A(A(S("x"), S("y")), E()), "gen", A(S("z")), "kill", A(S("x")))),
        A(O("input", A(S("x"), S("y")), "output", A(S("y"), S("z"))),
          O("input", E(), "output", A(S("z")))));
    classes = O("Child", O("base", S("Base"), "base_offset", I(24)), "Base",
                O("methods", O("f", S("field_get"))));
    check(RUN("runtime.rtti", "emit_typeid", O("classes", C(classes))), O("Base", I(1), "Child", I(2)));
    check(RUN("runtime.rtti", "emit_base_offset",
        O("classes", C(classes), "receiver", S("Child"), "target", S("Base"))), I(24));
    field(RUN("runtime.rtti", "emit_typeinfo", O("classes", C(classes), "receiver", S("Child"))),
          "base_offsets", O("Child", I(0), "Base", I(24)));
    state = run("ilkern.runtime", "emit_typeinfo", O("classes", C(classes), "receiver", S("Child")), 1);
    check(C(mlvm_k_get(mlvm_k_get(state, "value"), "base")), S("Base"));
    mlvm_k_free(state);
    state = RUN("runtime.dyn_dispatch", "emit_inline_cache", O("capacity", I(2)));
    state = RUN("runtime.dyn_dispatch", "cache_method",
        O("classes", C(classes), "method", S("f"), "receiver", S("Child"), "cache", state));
    check(RUN("runtime.dyn_dispatch", "guard_polymorphic", O("cache", state, "receiver", S("Child"))),
          S("field_get"));
    check(RUN("interp.method_dispatch", "walk_mro", O("classes", C(classes), "receiver", S("Child"))),
          A(S("Child"), S("Base")));
    check(RUN("interp.method_dispatch", "lookup_method", O("classes", C(classes), "receiver", S("Child"),
        "method", S("f"))), S("field_get"));
    state = RUN("interp.object_model", "construct_instance",
        O("type", S("Child"), "fields", O("count", I(0)), "initializers", O("count", I(9))));
    check(RUN("interp.object_model", "read_field", O("instance", C(state), "field", S("count"))), I(9));
    input = O("classes", classes, "receiver", S("Child"), "method", S("f"), "instance", state);
    state = RUN("interp.method_dispatch", "bind_method_slot", input);
    check(RUN("interp.method_dispatch", "call_bound", O("bound", state, "arguments", A(S("count")))), I(9));
    state = RUN("interp.object_model", "box_value", O("value", I(16)));
    check(RUN("interp.object_model", "unbox_value", O("boxed", state, "type", S("int"))), I(16));
    state = RUN("interp.value_tagging", "tag_immediate", O("value", I(LLONG_MIN / 4)));
    check(RUN("interp.value_tagging", "check_tag", O("tagged", C(state))), S("integer"));
    check(RUN("interp.value_tagging", "untag_value", O("tagged", state, "tag", S("integer"))), I(LLONG_MIN / 4));
    check(RUN("interp.value_tagging", "tag_pointer", O("value", I(4096))), I(4096));
    BAD("interp.value_tagging", "tag_pointer", O("value", I(3)));
}

static void test_state(void)
{
    mlvm_k_value *state, *linked, *program, *frame;
    state = RUN("interp.environment_chain", "push_scope", O("scopes", A(O("x", I(1)))));
    assert(mlvm_k_put(state, "name", S("x")) && mlvm_k_put(state, "value", I(2)));
    state = RUN("interp.environment_chain", "declare_binding", state);
    check(RUN("interp.environment_chain", "resolve_lexical", C(state)), I(2));
    BAD("interp.environment_chain", "declare_binding", C(state));
    state = RUN("interp.environment_chain", "pop_scope", state);
    check(RUN("interp.environment_chain", "resolve_lexical", state), I(1));
    state = RUN("interp.closure", "capture_upvalue", O("name", S("x"), "cells", O("cell", I(1)),
        "captures", record(NULL), "environment", O("x", S("cell"))));
    assert(mlvm_k_put(state, "name", S("y")) && mlvm_k_put(state, "cell", S("cell")));
    linked = RUN("interp.closure", "link_cell", C(state));
    assert(mlvm_k_put(state, "value", I(5)) && mlvm_k_put(state, "name", S("x")));
    state = RUN("interp.closure", "write_captured", state);
    check(RUN("interp.closure", "read_captured", C(state)), I(5));
    assert(mlvm_k_put(linked, "cells", C(mlvm_k_get(state, "cells"))));
    check(RUN("interp.closure", "read_captured", linked), I(5));
    mlvm_k_free(state);
    state = RUN("interp.frame", "push_frame", O("frames", A(O("name", S("outer"))),
        "frame", O("name", S("inner"))));
    check(RUN("interp.frame", "walk_frames", C(state)), A(O("name", S("inner")), O("name", S("outer"))));
    field(RUN("interp.frame", "restore_frame_pointer", C(state)), "frame_pointer", I(1));
    check(RUN("interp.debugger", "inspect_frame", C(state)), O("name", S("inner")));
    field(RUN("interp.frame", "pop_frame", state), "popped_frame", O("name", S("inner")));
    BAD("interp.frame", "pop_frame", O("frames", E()));
    program = A(O("operation", S("jump"), "target", I(0)), O("operation", S("guard_stack_limits")));
    state = O("program", C(program), "pc", I(0), "target", I(1), "returns", E());
    field(RUN("interp.control_flow", "patch_jump", C(state)), "program",
          A(O("operation", S("jump"), "target", I(1)), O("operation", S("guard_stack_limits"))));
    assert(mlvm_k_put(state, "condition", B(1)));
    field(RUN("interp.control_flow", "eval_branch", C(state)), "pc", I(1));
    state = RUN("interp.control_flow", "chain_calls", state);
    field(RUN("interp.control_flow", "sequence_returns", state), "returns", E());
    mlvm_k_free(program);
    frame = O("handlers", E(), "handler", O("type", S("*"), "target", I(7), "resume", I(3)));
    state = RUN("interp.exception", "push_handler", frame);
    assert(mlvm_k_put(state, "exception", O("type", S("NativeError"), "message", S("oops"))));
    state = RUN("interp.exception", "throw_error", state);
    assert(mlvm_k_get(state, "pending")->as.boolean);
    state = RUN("interp.exception", "dispatch_catch", state);
    assert(mlvm_k_get(state, "pc")->as.integer == 7 && mlvm_k_get(state, "handlers")->as.array.len == 0);
    field(RUN("interp.exception", "restore_resume_point", state), "pc", I(3));
    state = RUN("interp.call_counter", "increment_counter", O("count", I(6), "threshold", I(7)));
    check(RUN("interp.call_counter", "check_threshold", C(state)), B(1));
    field(RUN("interp.call_counter", "mark_hot", C(state)), "hot", B(1));
    state = RUN("interp.call_counter", "request_tier_up", state);
    assert(mlvm_k_get(state, "tier_up")->as.boolean);
    field(RUN("interp.call_counter", "request_tier_up", state), "tier_up", B(0));
    field(RUN("interp.constant_pool", "intern_constant",
        O("pool", A(O("a", I(1), "b", I(2))), "value", O("b", I(2), "a", I(1)))), "index", I(0));
    state = RUN("interp.constant_pool", "dedupe_constants", O("pool", A(I(7), S("hi"), I(7))));
    field(C(state), "remap", A(I(0), I(1), I(0)));
    assert(mlvm_k_put(state, "index", I(1)));
    check(RUN("interp.constant_pool", "lookup_constant", state), S("hi"));
    field(RUN("interp.constant_pool", "compact_pool", O("pool", A(I(7), S("hi"), I(8)), "live", A(I(2)))),
          "remap", A(N(), N(), I(0)));
    field(RUN("interp.resource_limits", "check_watchdog", O("now", I(9), "deadline", I(9))), "expired", B(1));
    field(RUN("interp.resource_limits", "abort_with_report", O("fuel", I(0))), "diagnostic",
          O("code", S("fuel-exhausted"), "message", S("step fuel exhausted")));
}

static mlvm_k_value *call_provider(void *context, const char *target,
                                 const mlvm_k_value *arguments, const char **error)
{
    const long long *bias = (const long long *)context;
    if (strcmp(target, "biased") || arguments->as.array.len != 1)
        return mlvm_value_error(error, "unexpected host call");
    return I(arguments->as.array.items[0]->as.integer + *bias);
}

static void test_provider_override(void)
{
    const mlvm_catalog_entry *entry = mlvm_catalog_find("langsys.interp.native_bindings");
    long long bias = 12;
    mlvm_interp_native_provider provider = {call_provider, &bias};
    mlvm_kernel kernel;
    mlvm_k_value *metadata = NULL, *envelope;
    mlvm_k_value *options = O("operation", S("invoke_native"));
    mlvm_k_value *input = O("name", S("local"), "arguments", A(I(7)), "natives",
        O("local", O("target", S("biased"), "params", A(S("int")))));
    assert(mlvm_catalog_kernel(entry, mlvm_interp_native, &provider, &kernel, &metadata));
    envelope = mlvm_kernel_run(&kernel, input, options);
    check(C(mlvm_k_get(mlvm_k_get(envelope, "result"), "value")), I(19));
    mlvm_k_free(envelope);
    mlvm_k_free(metadata);
    mlvm_k_free(options);
    mlvm_k_free(input);
}

static void test_cache_and_calls(void)
{
    mlvm_k_value *state, *binding, *call;
    state = RUN("interp.inline_cache", "fill_cache", O("shape", S("A"), "implementation", I(7)));
    check(RUN("interp.inline_cache", "guard_shape", O("cache", C(state), "shape", S("A"))), B(1));
    check(RUN("interp.inline_cache", "probe_cache", O("cache", C(state), "shape", S("B"))), N());
    field(RUN("interp.inline_cache", "handle_miss",
        O("cache", state, "shape", S("B"), "implementation", I(8))), "cache",
        O("capacity", I(1), "megamorphic", B(0), "entries", A(O("shape", S("B"), "implementation", I(8)))));
    state = RUN("interp.polymorphic_inline_cache", "record_shape",
        O("capacity", I(1), "shape", S("A"), "implementation", I(1)));
    check(RUN("interp.polymorphic_inline_cache", "guard_multi_hit", O("cache", C(state), "shape", S("A"))), I(1));
    field(RUN("interp.polymorphic_inline_cache", "evict_entry", O("cache", C(state), "shape", S("A"))),
        "entries", E());
    field(RUN("interp.polymorphic_inline_cache", "transition_megamorphic", O("cache", C(state))), "megamorphic", B(1));
    field(RUN("interp.polymorphic_inline_cache", "record_shape",
        O("cache", state, "shape", S("B"), "implementation", I(2))), "megamorphic", B(1));
    binding = O("target", S("add"), "params", A(S("int"), S("int")));
    call = RUN("interp.builtin_dispatch", "register_builtin", O("name", S("plus"), "binding", C(binding)));
    assert(mlvm_k_put(call, "name", S("plus")) && mlvm_k_put(call, "arguments", A(I(2), I(3))));
    check(RUN("interp.builtin_dispatch", "check_arity", C(call)), B(1));
    check(RUN("interp.builtin_dispatch", "dispatch_builtin", call), I(5));
    check(RUN("interp.builtin_dispatch", "fallback_slowpath",
        O("name", S("plus"), "fallback", C(binding), "arguments", A(I(4), I(5)))), I(9));
    call = RUN("interp.native_bindings", "register_native", O("name", S("plus"), "binding", binding));
    assert(mlvm_k_put(call, "name", S("plus")) && mlvm_k_put(call, "arguments", A(I(10), I(32))));
    field(RUN("interp.native_bindings", "marshal_arguments", C(call)), "arguments", A(I(10), I(32)));
    check(RUN("interp.native_bindings", "invoke_native", C(call)), I(42));
    assert(mlvm_k_put(call, "arguments", A(I(10), B(0))));
    BAD("interp.native_bindings", "invoke_native", call);
    field(RUN("interp.native_bindings", "propagate_native_error", O("error", O("message", S("failure")))),
        "type", S("NativeError"));
}

static mlvm_k_value *literal(long long value)
{
    return O("op", S("literal"), "value", I(value));
}

static mlvm_k_value *variable(const char *name)
{
    return O("op", S("var"), "name", S(name));
}

static mlvm_k_value *binary(const char *operation, mlvm_k_value *left, mlvm_k_value *right)
{
    return O("op", S("binary"), "operator", S(operation), "left", left, "right", right);
}

static void test_evaluation(void)
{
    mlvm_k_value *expression = binary("mul", variable("x"), literal(2));
    mlvm_k_value *input = O("ast", expression, "scopes", A(O("x", I(21))));
    mlvm_k_value *state, *program, *tail_data;
    check(RUN("interp.tree_eval", "eval_expression", C(input)), I(42));
    field(RUN("interp.tree_eval", "reduce_node", C(input)), "done", B(0));
    state = RUN("interp.cps_eval", "build_continuation", input);
    assert(!mlvm_k_get(state, "done")->as.boolean);
    state = RUN("interp.cps_eval", "trampoline_step", state);
    assert(!mlvm_k_get(state, "done")->as.boolean);
    field(RUN("interp.cps_eval", "run_cps", state), "value", I(42));
    field(RUN("interp.cps_eval", "apply_continuation",
        O("tasks", A(O("action", S("binary"), "op", S("add"))), "values", A(I(5)), "argument", I(2))),
        "value", I(7));
    check(RUN("interp.tree_eval", "lookup_scoped", O("scopes", A(O("x", I(1)), O("x", I(2))), "name", S("x"))), I(2));
    field(RUN("interp.tree_eval", "exec_statement", O("ast", O("op", S("sequence"), "items",
        A(O("op", S("let"), "name", S("x"), "value", literal(1)),
          O("op", S("set"), "name", S("x"), "value", literal(9)), variable("x"))))), "value", I(9));
    BAD("interp.tree_eval", "eval_expression",
        O("fuel", I(7), "ast", O("op", S("while"), "condition", literal(1), "body", literal(0))));
    program = A(O("operation", S("call"), "callee", S("count"), "arguments", A(I(1)), "result", S("r")),
                 O("operation", S("return"), "value", S("r")));
    check(RUN("interp.tail_call", "detect_tail_position", O("pc", I(0), "program", C(program))), B(1));
    state = RUN("interp.tail_call", "convert_to_loop", O("program", program));
    check(C(mlvm_k_get(mlvm_k_get(state, "program")->as.array.items[0], "operation")), S("tail_transfer"));
    mlvm_k_free(state);
    field(RUN("interp.tail_call", "reuse_caller_frame",
        O("frame", O("return", I(12), "locals", O("old", I(1))), "callee", S("count"), "entry", I(9),
          "arguments", A(I(3)))), "return", I(12));
    tail_data = O("entry", S("count"), "arguments", A(I(1000)), "fuel", I(20000), "functions",
        O("count", O("params", A(S("n")), "body",
            O("op", S("if"), "condition", binary("eq", variable("n"), literal(0)),
              "then", literal(42), "else", O("op", S("tail_call"), "callee", S("count"),
                  "items", A(binary("sub", variable("n"), literal(1))))))));
    tail_data = RUN("interp.tail_call", "convert_to_loop", tail_data);
    state = RUN("interp.tail_call", "run_tail_sequence", C(tail_data));
    field(C(state), "tail_calls", I(1000));
    field(state, "value", I(42));
    assert(mlvm_k_put(tail_data, "fuel", I(10)));
    BAD("interp.tail_call", "run_tail_sequence", tail_data);
}

static void test_debug_and_tiering(void)
{
    mlvm_k_value *state, *position1, *position2, *frame, *plan, *deopt;
    position1 = O("offset", I(0), "file", S("a.ml"), "line", I(1));
    position2 = O("offset", I(4), "file", S("a.ml"), "line", I(2), "column", I(4));
    state = RUN("interp.line_table", "record_position", O("positions", A(C(position2)), "position", C(position1)));
    assert(mlvm_k_put(state, "length", I(8)));
    check(RUN("interp.line_table", "build_ranges", C(state)),
        A(O("offset", I(0), "file", S("a.ml"), "line", I(1), "end", I(4)),
          O("offset", I(4), "file", S("a.ml"), "line", I(2), "column", I(4), "end", I(8))));
    assert(mlvm_k_put(state, "offset", I(5)));
    check(RUN("interp.line_table", "lookup_offset", C(state)), C(position2));
    check(RUN("interp.debugger", "map_source_offset", C(state)), position2);
    assert(mlvm_k_put(state, "file", S("a.ml")) && mlvm_k_put(state, "line", I(2)));
    check(RUN("interp.line_table", "reverse_lookup", state), A(I(4)));
    mlvm_k_free(position1);
    frame = O("program", A(O("operation", S("push_operand"), "value", I(7)),
                           O("operation", S("eval_binop"), "opcode", S("add"))),
              "pc", I(0), "fuel", I(4), "stack", A(I(35)), "offset", I(1));
    state = RUN("interp.debugger", "set_breakpoint", C(frame));
    state = RUN("interp.debugger", "single_step", state);
    assert(mlvm_k_get(state, "breakpoint")->as.boolean && mlvm_k_get(state, "fuel")->as.integer == 3);
    field(RUN("interp.debugger", "single_step", state), "stack", A(I(42)));
    deopt = O("compiled_frame", O("slots", O("reg", I(35))), "state_map",
        O("frame", C(frame), "stack", A(S("reg")), "locals", O("n", S("reg"))));
    state = RUN("interp.deopt", "reconstruct_frame", C(deopt));
    field(RUN("interp.deopt", "resume_interpreted", state), "stack", A(I(35), I(7)));
    state = RUN("interp.deopt", "bailout_to_interp", deopt);
    check(C(mlvm_k_get(mlvm_k_get(state, "interpreter_frame"), "tier")), S("interpreter"));
    mlvm_k_free(state);
    field(RUN("interp.deopt", "flush_caches", O("caches", O("old", I(7)))), "caches", record(NULL));
    mlvm_k_free(frame);
    plan = O("frame", O("pc", I(8), "locals", O("n", I(7))), "osr_points", A(I(8)), "state_map", O("r", S("n")),
        "compiled_entry", O("registers", A(S("r"), I(6), I(0)), "program",
            A(O("operation", S("eval_three_address"), "opcode", S("mul"), "lhs", I(0), "rhs", I(1), "dst", I(2)),
              O("operation", S("return"), "index", I(2)))));
    check(RUN("interp.osr", "check_osr_point", C(plan)), B(1));
    state = RUN("interp.osr", "transfer_frame_state", plan);
    BAD("interp.osr", "resume_compiled", C(state));
    state = RUN("interp.osr", "swap_entry", state);
    field(RUN("interp.osr", "resume_compiled", state), "value", I(42));
}

static void test_peepholes(void)
{
    mlvm_k_value *fold = A(O("operation", S("push_operand"), "value", I(5)),
                            O("operation", S("push_operand"), "value", I(7)),
                            O("operation", S("eval_binop"), "opcode", S("mul")));
    mlvm_k_value *store = A(O("operation", S("store_register"), "index", I(0), "value", I(1)),
                             O("operation", S("store_register"), "index", I(0), "value", I(2)));
    mlvm_k_value *thread = A(O("operation", S("jump"), "target", S("next")),
        O("label", S("next"), "operation", S("jump"), "target", S("exit")),
        O("label", S("exit"), "operation", S("return")));
    field(RUN("interp.peephole", "fold_adjacent", O("instructions", C(fold))), "instructions",
        A(O("operation", S("push_operand"), "value", I(35))));
    field(RUN("interp.peephole", "eliminate_redundant_store", O("instructions", store)), "instructions",
        A(O("operation", S("store_register"), "index", I(0), "value", I(2))));
    field(RUN("interp.peephole", "thread_jumps", O("instructions", thread)), "instructions",
        A(O("operation", S("jump"), "target", S("exit")),
          O("label", S("next"), "operation", S("jump"), "target", S("exit")),
          O("label", S("exit"), "operation", S("return"))));
    field(RUN("interp.peephole", "rewrite_stream", O("instructions", fold)), "rewrites", I(1));
}

int main(void)
{
    test_bytecode();
    test_values_and_graphs();
    test_state();
    test_cache_and_calls();
    test_provider_override();
    test_evaluation();
    test_debug_and_tiering();
    test_peepholes();
    return 0;
}
