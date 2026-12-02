// Reference interpreter tests: frames, closures/upvalues, varargs and
// multi-results, tail calls beyond the host stack, errors with spans/traces,
// budget enforcement, malformed-program rejection and a coroutine round trip.
#include "ccamr/vm.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace ccamr;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

static std::string show(const Value& value) {
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}
static std::int64_t as_int(const Value& value) {
    const std::int64_t* i = value.as_integer();
    return i == nullptr ? -999999 : *i;
}

static Instruction ins(ccamr_opcode op, std::uint32_t a = 0, std::uint32_t b = 0,
                       std::uint32_t c = 0, std::uint32_t aux = 0,
                       std::uint32_t d = 0) {
    Instruction out;
    out.op = op; out.a = a; out.b = b; out.c = c; out.aux = aux; out.d = d;
    return out;
}

static Prototype proto(std::string name, std::uint32_t slots, std::uint32_t params,
                       std::vector<Instruction> code, std::vector<Value> constants = {},
                       std::vector<UpvalueDesc> upvalues = {}, bool vararg = false,
                       std::uint32_t parent = kNoParent) {
    Prototype p;
    p.name = std::move(name);
    p.parent = parent;
    p.num_params = params;
    p.num_slots = slots;
    p.max_stack = slots;
    p.vararg = vararg;
    p.code = std::move(code);
    p.constants = std::move(constants);
    p.upvalues = std::move(upvalues);
    p.slots.assign(slots, SlotInfo{0, 0, false});
    for (std::uint32_t i = 0; i < params && i < slots; ++i) p.slots[i].parameter = true;
    p.spans.assign(p.code.size(), Span{});
    return p;
}

static Program program_of(std::vector<Prototype> functions, std::uint32_t main = 0) {
    Program program;
    program.main = main;
    program.functions = std::move(functions);
    return program;
}

static void test_existing_subset() {
    check(show(run("return 1")) == "1", "return integer");
    check(show(run("local a,b=2,3; return a*b+1")) == "7", "locals and arithmetic");
    check(show(run("local a,b=1,2; a,b=b,a; return a*10+b")) == "21", "multiple assignment");
    check(show(run("local t={1,2,3}; t.x=4; return t[1]+t[2]+t[3]+t.x")) == "10",
          "table constructor and field store");
    check(show(run("return 'a'..'b'..1")) == "ab1", "concatenation");
    check(show(run("local function f(n) if n<=1 then return 1 end return n*f(n-1) end return f(10)"))
              == "3628800",
          "recursive locals and calls");
    check(show(run("local t={x=1}; function t:get() return self.x end; return t:get()")) == "1",
          "self/method syntax lowers to a call");
    check(show(run("local x=1; do local y=2; goto out end; ::out:: return x")) == "1",
          "goto and branches");
}

static void test_upvalues() {
    check(show(run("local function counter() local n=0; return function() n=n+1; return n end end "
                   "local c=counter(); c(); c(); return c()")) == "3",
          "shared upvalue cell survives its frame");
    check(show(run("local function counter() local n=0; return function() n=n+1; return n end end "
                   "local a=counter(); local b=counter(); a(); a(); return b()")) == "1",
          "separate closures have independent upvalue cells");
    check(show(run("local function f() local a=1; local g=function() return a end; a=2; return g() "
                   "end return f()")) == "2",
          "writes to a captured local are visible through the cell");
}

static void test_varargs_and_open_results() {
    // f(a, ...) copies two varargs into fixed slots and adds them.
    Prototype vararg_child = proto(
        "vararg", 4, 1,
        {ins(CCAMR_OP_VARARG, 1, 2), ins(CCAMR_OP_ADD, 3, 1, 2),
         ins(CCAMR_OP_RETURN, 3, 1)},
        {}, {}, true, 0);
    Prototype vararg_main = proto(
        "main", 5, 0,
        {ins(CCAMR_OP_CLOSURE, 0, 1), ins(CCAMR_OP_LOADK, 1, 0),
         ins(CCAMR_OP_LOADK, 2, 1), ins(CCAMR_OP_LOADK, 3, 2),
         ins(CCAMR_OP_CALL, 4, 0, 1, 3), ins(CCAMR_OP_RETURN, 4, 1)},
        {Value(10), Value(20), Value(30)});
    vararg_main.parent = kNoParent;
    Program program = program_of({vararg_main, vararg_child});
    check(as_int(VM{}.execute(program)) == 50, "varargs copy into fixed slots");

    // A function returns three values; CALL c=2 adjusts to two, CALL c=0
    // discards, and CALL c=kOpen feeds a following RETURN.
    const std::vector<UpvalueDesc> no_upvalues;
    Prototype callee = proto(
        "three", 3, 0,
        {ins(CCAMR_OP_LOADK, 0, 0), ins(CCAMR_OP_LOADK, 1, 1), ins(CCAMR_OP_LOADK, 2, 2),
         ins(CCAMR_OP_RETURN, 0, 3)},
        {Value(1), Value(2), Value(3)});
    Prototype main_fixed = proto(
        "main", 5, 0,
        {ins(CCAMR_OP_CLOSURE, 0, 1), ins(CCAMR_OP_CALL, 1, 0, 2, 0),
         ins(CCAMR_OP_ADD, 3, 1, 2), ins(CCAMR_OP_RETURN, 3, 1)});
    main_fixed.parent = kNoParent;
    Program fixed = program_of({main_fixed, callee});
    check(as_int(VM{}.execute(fixed)) == 3, "CALL with a fixed result count adjusts");

    Prototype open_main = proto(
        "main", 5, 0,
        {ins(CCAMR_OP_CLOSURE, 0, 1), ins(CCAMR_OP_CALL, 1, 0, kOpen, 0),
         ins(CCAMR_OP_RETURN, 1, kOpen)});
    open_main.parent = kNoParent;
    Program open = program_of({open_main, callee});
    check(as_int(VM{}.execute(open)) == 1, "CALL kOpen then RETURN kOpen forwards all results");

    Prototype discard_main = proto(
        "main", 5, 0,
        {ins(CCAMR_OP_CLOSURE, 0, 1), ins(CCAMR_OP_CALL, 1, 0, 0, 0),
         ins(CCAMR_OP_LOADK, 2, 0), ins(CCAMR_OP_RETURN, 2, 1)},
        {Value(9)});
    discard_main.parent = kNoParent;
    Program discard = program_of({discard_main, callee});
    check(as_int(VM{}.execute(discard)) == 9, "CALL with zero results discards them");
}

static void test_close_on_scope_exit() {
    // CLOSE must detach the cell from the slot; reusing the slot afterwards
    // cannot change the value a closure already captured.
    Prototype child = proto(
        "captured", 1, 0,
        {ins(CCAMR_OP_GETUPVAL, 0, 0), ins(CCAMR_OP_RETURN, 0, 1)},
        {}, {UpvalueDesc{"y", UpvalueSource::parent_slot, 1}}, false, 0);
    Prototype main = proto(
        "main", 4, 0,
        {ins(CCAMR_OP_LOADK, 1, 0), ins(CCAMR_OP_CLOSURE, 2, 1),
         ins(CCAMR_OP_MOVE, 0, 2), ins(CCAMR_OP_CLOSE, 1),
         ins(CCAMR_OP_LOADK, 1, 1), ins(CCAMR_OP_CALL, 3, 0, 1, 0),
         ins(CCAMR_OP_RETURN, 3, 1)},
        {Value(7), Value(99)});
    main.parent = kNoParent;
    Program program = program_of({main, child});
    check(as_int(VM{}.execute(program)) == 7, "CLOSE detaches captured slots from reuse");
}

static void test_tailcall_depth() {
    // f(n) = if n == 0 then 0 else f(n-1) with TAILCALL: the frame count stays
    // at two, so 100000 tail calls cannot exhaust the host C++ stack.
    Prototype child = proto(
        "loop", 5, 1,
        {ins(CCAMR_OP_GETUPVAL, 3, 0), ins(CCAMR_OP_LOADK, 4, 0),
         ins(CCAMR_OP_EQ, 2, 0, 4), ins(CCAMR_OP_BRANCH, 2, 7, 4),
         ins(CCAMR_OP_LOADK, 1, 1), ins(CCAMR_OP_SUB, 4, 0, 1),
         ins(CCAMR_OP_TAILCALL, 0, 3, 0, 1), ins(CCAMR_OP_RETURN, 0, 1)},
        {Value(0), Value(1)},
        {UpvalueDesc{"self", UpvalueSource::parent_slot, 0}}, false, 0);
    Prototype main = proto(
        "main", 3, 0,
        {ins(CCAMR_OP_CLOSURE, 0, 1), ins(CCAMR_OP_LOADK, 1, 0),
         ins(CCAMR_OP_CALL, 2, 0, 1, 1), ins(CCAMR_OP_RETURN, 2, 1)},
        {Value(100000)});
    main.parent = kNoParent;
    Program program = program_of({main, child});
    Limits limits;
    limits.instructions = 2000000;
    limits.stack = 16;
    VM vm(limits);
    check(as_int(vm.execute(program)) == 0, "100000 tail calls do not grow the frame stack");
    const auto source = compile(R"(
local function loop(n, acc)
    if n == 0 then return acc end
    return loop(n - 1, acc + 1)
end
return loop(30000, 0)
)", "=source-tail");
    check(as_int(vm.execute(source)) == 30000, "source recursion fits a 16-frame budget");
}

static void test_errors_and_budgets() {
    try {
        (void)run("local x=nil; return x+1");
        check(false, "arithmetic on nil must throw");
    } catch (const Error& error) {
        check(error.category() == ErrorCategory::runtime, "nil arithmetic is a runtime error");
        check(std::string(error.what()).find("arithmetic") != std::string::npos,
              "runtime error text");
        check(!error.trace().empty(), "runtime error carries a call trace");
    }
    try {
        (void)run("error('boom')");
        check(false, "error() must throw");
    } catch (const Error& error) {
        check(std::string(error.what()).find("boom") != std::string::npos, "error object text");
        check(!error.trace().empty(), "error() carries a traceback");
    }
    // Handcrafted infinite loop: instruction budget must stop it.
    Prototype loop = proto("main", 1, 0,
                           {ins(CCAMR_OP_JMP, 0, 0), ins(CCAMR_OP_RETURN, 0, 0)});
    Program program = program_of({loop});
    Limits limits;
    limits.instructions = 50;
    try {
        (void)VM(limits).execute(program);
        check(false, "instruction budget must throw");
    } catch (const Error& error) {
        check(error.category() == ErrorCategory::limit, "instruction budget error category");
    }
    // Defensive rejection: the VM verifies before executing anything.
    Program bad = program_of({proto("main", 1, 0,
                                    {ins(CCAMR_OP_LOADK, 0, 99), ins(CCAMR_OP_RETURN, 0, 0)})});
    try {
        (void)VM{}.execute(bad);
        check(false, "malformed program must be rejected");
    } catch (const Error& error) {
        check(error.category() == ErrorCategory::internal, "malformed program category");
    }
}

static void test_coroutine_round_trip() {
    // main: co = coroutine.create(function() yield(5); return 7 end)
    //       a = resume(co); b = resume(co); return a*10+b
    // The function's only global is coroutine.yield, reached through _ENV.
    Prototype child = proto(
        "co_body", 5, 0,
        {ins(CCAMR_OP_GETUPVAL, 0, 0), ins(CCAMR_OP_GETFIELD, 1, 0, 0),
         ins(CCAMR_OP_GETFIELD, 2, 1, 1), ins(CCAMR_OP_LOADK, 3, 2),
         ins(CCAMR_OP_CALL, 0, 2, 0, 1), ins(CCAMR_OP_LOADK, 4, 3),
         ins(CCAMR_OP_RETURN, 4, 1)},
        {Value("coroutine"), Value("yield"), Value(5), Value(7)},
        {UpvalueDesc{"_ENV", UpvalueSource::parent_upvalue, 0}}, false, 0);
    Prototype main = proto(
        "main", 11, 0,
        {ins(CCAMR_OP_GETUPVAL, 0, 0), ins(CCAMR_OP_GETFIELD, 1, 0, 0),
         ins(CCAMR_OP_GETFIELD, 2, 1, 1), ins(CCAMR_OP_CLOSURE, 3, 1),
         ins(CCAMR_OP_CALL, 4, 2, 1, 1), ins(CCAMR_OP_GETUPVAL, 5, 0),
         ins(CCAMR_OP_GETFIELD, 6, 5, 2), ins(CCAMR_OP_MOVE, 7, 4),
         ins(CCAMR_OP_CALL, 8, 6, 1, 1), ins(CCAMR_OP_CALL, 9, 6, 1, 1),
         ins(CCAMR_OP_LOADK, 10, 3), ins(CCAMR_OP_MUL, 10, 8, 10),
         ins(CCAMR_OP_ADD, 10, 10, 9), ins(CCAMR_OP_RETURN, 10, 1)},
        {Value("coroutine"), Value("create"), Value("resume"), Value(10)},
        {UpvalueDesc{"_ENV", UpvalueSource::parent_upvalue, 0}});
    main.parent = kNoParent;
    Program program = program_of({main, child});

    State state;
    state.register_function("resume", [](State& st, std::span<const Value> args, Span where) {
        (void)where;
        return coroutine_resume(st, args[0], args.data() + 1, args.size() - 1);
    });
    try {
        Value result = state_execute(state, program);
        check(as_int(result) == 57, "coroutine resume/yield round trip through the seams");
    } catch (const Error& error) {
        std::fprintf(stderr, "coroutine error: %s\n", error.what());
        check(false, "coroutine round trip must not throw");
    }
}

static void test_seam_surface() {
    // state_execute and VM::execute must agree, and run() stays callable.
    Program program = program_of({proto("main", 1, 0,
                                        {ins(CCAMR_OP_LOADK, 0, 0), ins(CCAMR_OP_RETURN, 0, 1)},
                                        {Value(42)})});
    State state;
    check(as_int(state_execute(state, program)) == 42, "state_execute seam");
    check(as_int(VM{}.execute(program)) == 42, "VM::execute facade");
    check(as_int(run("return 42")) == 42, "run(string_view, Limits)");
}

int main() {
    test_existing_subset();
    test_upvalues();
    test_close_on_scope_exit();
    test_varargs_and_open_results();
    test_tailcall_depth();
    test_errors_and_budgets();
    test_coroutine_round_trip();
    test_seam_surface();
    if (failures != 0) {
        std::fprintf(stderr, "%d vm test(s) failed\n", failures);
        return 1;
    }
    std::printf("vm tests passed\n");
    return 0;
}
