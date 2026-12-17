#undef NDEBUG
#include <assert.h>
#include <limits.h>
#include "MLVM/catalog.h"

static mlvm_k_value *make(mlvm_k_kind kind)
{
    mlvm_k_value *value = mlvm_k_new(kind);
    assert(value);
    return value;
}

static mlvm_k_value *put(mlvm_k_value *object, const char *key, mlvm_k_value *value)
{
    assert(mlvm_k_put(object, key, value));
    return value;
}

static mlvm_k_value *run(const char *name, const char *operation, const mlvm_k_value *payload)
{
    mlvm_k_value *options = make(MLVM_K_OBJECT), *metadata = NULL, *result;
    mlvm_kernel kernel;
    assert(mlvm_catalog_kernel(mlvm_catalog_find(name), NULL, NULL, &kernel, &metadata));
    if (operation) put(options, "operation", mlvm_k_string(operation));
    result = mlvm_kernel_run(&kernel, payload, options);
    assert(result);
    mlvm_k_free(metadata);
    mlvm_k_free(options);
    return result;
}

static mlvm_k_value *take_value(mlvm_k_value *envelope)
{
    const mlvm_k_value *result = mlvm_k_get(envelope, "result");
    mlvm_k_value *value = mlvm_k_clone(mlvm_k_get(result, "value"));
    assert(!strcmp(mlvm_k_get(result, "status")->as.string, "ok") && value);
    mlvm_k_free(envelope);
    return value;
}

static void check_failure(mlvm_k_value *envelope, const char *code)
{
    const mlvm_k_value *result = mlvm_k_get(envelope, "result");
    const mlvm_k_value *diagnostics = mlvm_k_get(result, "diagnostics");
    assert(!strcmp(mlvm_k_get(result, "status")->as.string, "error"));
    assert(diagnostics->as.array.len == 1);
    assert(!strcmp(mlvm_k_get(diagnostics->as.array.items[0], "code")->as.string, code));
    mlvm_k_free(envelope);
}

static void interpreter(void)
{
    const char *stack_name = "langsys.interp.stack_vm";
    const char *register_name = "langsys.interp.register_vm";
    const char *dispatch_name = "langsys.interp.dispatch";
    mlvm_k_value *p = make(MLVM_K_OBJECT), *stack = put(p, "stack", make(MLVM_K_ARRAY));
    mlvm_k_value *value, *next, *program, *instruction, *regs;
    check_failure(run(stack_name, "pop_operand", p), "invalid-input");
    put(p, "value", mlvm_k_integer(7));
    put(p, "limit", mlvm_k_integer(1));
    value = take_value(run(stack_name, NULL, p));
    assert(mlvm_k_get(value, "stack")->as.array.items[0]->as.integer == 7);
    assert(stack->as.array.len == 0);
    check_failure(run(stack_name, "push_operand", value), "invalid-input");
    next = take_value(run(stack_name, "pop_operand", value));
    assert(mlvm_k_get(next, "popped")->as.integer == 7);
    mlvm_k_free(value);
    mlvm_k_free(next);
    put(p, "limit", mlvm_k_integer(2));
    assert(mlvm_k_push(stack, mlvm_k_integer(LLONG_MAX)));
    assert(mlvm_k_push(stack, mlvm_k_integer(1)));
    put(p, "opcode", mlvm_k_string("add"));
    check_failure(run(stack_name, "eval_binop", p), "invalid-input");
    put(p, "opcode", mlvm_k_string("sub"));
    value = take_value(run(stack_name, "eval_binop", p));
    assert(mlvm_k_get(value, "stack")->as.array.items[0]->as.integer == LLONG_MAX - 1);
    mlvm_k_free(value);
    regs = put(p, "registers", mlvm_k_clone(stack));
    put(p, "dst", mlvm_k_integer(1));
    put(p, "lhs", mlvm_k_integer(0));
    put(p, "rhs", mlvm_k_integer(1));
    value = take_value(run(register_name, "eval_three_address", p));
    assert(mlvm_k_get(value, "registers")->as.array.items[1]->as.integer == LLONG_MAX - 1);
    assert(regs->as.array.items[1]->as.integer == 1);
    mlvm_k_free(value);
    put(p, "index", mlvm_k_integer(2));
    check_failure(run(register_name, "read_register", p), "invalid-input");

    program = put(p, "program", make(MLVM_K_ARRAY));
    instruction = make(MLVM_K_OBJECT);
    put(instruction, "operation", mlvm_k_string("pop_operand"));
    assert(mlvm_k_push(program, instruction));
    put(p, "pc", mlvm_k_integer(0));
    put(p, "fuel", mlvm_k_integer(0));
    check_failure(run(dispatch_name, "step_frame", p), "invalid-input");
    put(p, "budget", mlvm_k_integer(1));
    value = take_value(run("langsys.interp.resource_limits", "set_step_budget", p));
    next = take_value(run(dispatch_name, "step_frame", value));
    assert(mlvm_k_get(next, "halted")->as.boolean && !mlvm_k_get(next, "fuel")->as.integer);
    assert(mlvm_k_get(next, "popped")->as.integer == 1);
    check_failure(run("langsys.interp.resource_limits", "consume_fuel", next), "invalid-input");
    check_failure(run(dispatch_name, "thread_code", p), "unimplemented-operation");
    mlvm_k_free(p);
    mlvm_k_free(value);
    mlvm_k_free(next);
}

static void runtime(void)
{
    mlvm_k_value *payload = make(MLVM_K_OBJECT), *value;
    mlvm_k_value *p = put(payload, "data", make(MLVM_K_OBJECT));
    mlvm_k_value *heap = put(p, "heap", make(MLVM_K_OBJECT));
    mlvm_k_value *a = put(heap, "a", make(MLVM_K_ARRAY));
    mlvm_k_value *b = put(heap, "b", make(MLVM_K_ARRAY));
    mlvm_k_value *dead = put(heap, "dead", make(MLVM_K_ARRAY));
    mlvm_k_value *roots = put(p, "roots", make(MLVM_K_ARRAY));
    mlvm_k_value *classes = put(p, "classes", make(MLVM_K_OBJECT));
    mlvm_k_value *derived = put(classes, "Derived", make(MLVM_K_OBJECT));
    mlvm_k_value *base = put(classes, "Base", make(MLVM_K_OBJECT));
    mlvm_k_value *frames = put(p, "frames", make(MLVM_K_ARRAY));
    mlvm_k_value *inner = make(MLVM_K_OBJECT), *outer = make(MLVM_K_OBJECT);
    const char *gc_name = "langsys.runtime.gc_support";
    const char *unwind_name = "langsys.runtime.stack_unwind";
    assert(mlvm_k_push(a, mlvm_k_string("b")));
    assert(mlvm_k_push(b, mlvm_k_string("a")));
    assert(mlvm_k_push(roots, mlvm_k_string("a")));
    value = take_value(run(gc_name, "mark_reachable", payload));
    assert(value->as.array.len == 2);
    assert(!strcmp(value->as.array.items[1]->as.string, "b"));
    mlvm_k_free(value);
    value = take_value(run(gc_name, "sweep_unmarked", payload));
    assert(mlvm_k_get(mlvm_k_get(value, "heap"), "a"));
    assert(!mlvm_k_get(mlvm_k_get(value, "heap"), "dead"));
    assert(!strcmp(mlvm_k_get(value, "removed")->as.array.items[0]->as.string, "dead"));
    mlvm_k_free(value);
    assert(mlvm_k_push(dead, mlvm_k_string("dangling")));
    check_failure(run(gc_name, "trace_heap", payload), "invalid-input");

    put(derived, "base", mlvm_k_string("Base"));
    put(put(base, "methods", make(MLVM_K_OBJECT)), "f", mlvm_k_string("base_f"));
    put(p, "receiver", mlvm_k_string("Derived"));
    put(p, "method", mlvm_k_string("f"));
    put(p, "target", mlvm_k_string("Base"));
    value = take_value(run("langsys.runtime.dyn_dispatch", "resolve_virtual", payload));
    assert(!strcmp(value->as.string, "base_f"));
    mlvm_k_free(value);
    value = take_value(run("langsys.runtime.rtti", "dynamic_cast_check", payload));
    assert(value->as.boolean);
    mlvm_k_free(value);
    put(base, "base", mlvm_k_string("Derived"));
    check_failure(run("langsys.runtime.rtti", "dynamic_cast_check", payload), "invalid-input");

    put(put(inner, "saved", make(MLVM_K_OBJECT)), "r4", mlvm_k_integer(12));
    put(outer, "handler", mlvm_k_string("Failure"));
    assert(mlvm_k_push(frames, inner) && mlvm_k_push(frames, outer));
    put(p, "exception", mlvm_k_string("Failure"));
    value = take_value(run(unwind_name, "phase1_search", payload));
    assert(value->as.integer == 1);
    mlvm_k_free(value);
    value = take_value(run(unwind_name, "restore_callee_saved", payload));
    assert(mlvm_k_get(value, "r4")->as.integer == 12);
    mlvm_k_free(value);
    value = take_value(run(unwind_name, "unwind_frame", payload));
    assert(value->as.array.len == 1 && mlvm_k_get(value->as.array.items[0], "handler"));
    mlvm_k_free(value);
    mlvm_k_free(payload);
}

static mlvm_k_value *pair(long long a, long long b)
{
    mlvm_k_value *value = make(MLVM_K_ARRAY);
    assert(mlvm_k_push(value, mlvm_k_integer(a)));
    assert(mlvm_k_push(value, mlvm_k_integer(b)));
    return value;
}

static mlvm_k_value *event(long long thread, int write)
{
    mlvm_k_value *value = make(MLVM_K_OBJECT);
    put(value, "thread", mlvm_k_integer(thread));
    put(value, "location", mlvm_k_string("x"));
    put(value, "write", mlvm_k_bool(write));
    return value;
}

static void trace(void)
{
    const char *hb = "langsys.concurrency.happens_before";
    const char *race = "langsys.concurrency.race_detection";
    mlvm_k_value *p = make(MLVM_K_OBJECT), *value;
    mlvm_k_value *events = put(p, "events", make(MLVM_K_ARRAY));
    mlvm_k_value *sync = put(p, "sync", make(MLVM_K_ARRAY));
    assert(mlvm_k_push(events, event(0, 1)));
    assert(mlvm_k_push(events, event(0, 0)));
    assert(mlvm_k_push(events, event(1, 0)));
    value = take_value(run(race, "detect_data_races", p));
    assert(value->as.array.len == 1);
    assert(value->as.array.items[0]->as.array.items[1]->as.integer == 2);
    mlvm_k_free(value);
    assert(mlvm_k_push(sync, pair(1, 2)));
    value = take_value(run(hb, "build_happens_before", p));
    assert(value->as.array.len == 3);
    assert(value->as.array.items[1]->as.array.items[0]->as.integer == 0);
    assert(value->as.array.items[1]->as.array.items[1]->as.integer == 2);
    mlvm_k_free(value);
    value = take_value(run(race, "detect_data_races", p));
    assert(!value->as.array.len);
    mlvm_k_free(value);
    assert(mlvm_k_push(sync, pair(2, 0)));
    check_failure(run(hb, "build_happens_before", p), "invalid-input");
    mlvm_k_free(p);
}

int main(void)
{
    interpreter();
    runtime();
    trace();
    return 0;
}
