// Executable bytecode layer tests: lowering/verification, malformed streams,
// call/vararg/multi-result conventions and Limits enforcement.
#include "ccamr/bytecode.hpp"
#include "ccamr/vm.hpp"
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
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

static Prototype one_return() {
    Prototype fn;
    fn.name = "main";
    fn.num_slots = 1;
    fn.max_stack = 1;
    fn.slots.assign(1, SlotInfo{0, 0, false});
    fn.code.push_back(Instruction{CCAMR_OP_RETURN, 0, 0, 0, 0, 0});
    fn.spans.push_back(Span{});
    return fn;
}

static Program one_program() {
    Program program;
    program.functions.push_back(one_return());
    program.main = 0;
    return program;
}

// Insert a malformed instruction before the final RETURN so the last-opcode
// terminator rule does not mask the specific verifier rule under test.
static Program with_body(Instruction bad) {
    Program program = one_program();
    program.functions[0].code.insert(program.functions[0].code.begin(), bad);
    program.functions[0].spans.insert(program.functions[0].spans.begin(), Span{});
    return program;
}

static void expect_reject(Program program, const char* needle, const char* what) {
    try {
        verify(program);
    } catch (const Error& error) {
        if (std::string(error.what()).find(needle) == std::string::npos) {
            std::fprintf(stderr, "FAIL: %s (got: %s)\n", what, error.what());
            ++failures;
        }
        return;
    }
    std::fprintf(stderr, "FAIL: %s (accepted)\n", what);
    ++failures;
}

static const Instruction* find_op(const Prototype& fn, ccamr_opcode op) {
    for (const Instruction& in : fn.code)
        if (in.op == op) return &in;
    return nullptr;
}

static void test_opcode_inventory() {
    static_assert(CCAMR_OP_NOP == static_cast<int>(ir::Op::nop), "nop parity");
    static_assert(CCAMR_OP_RETURN == static_cast<int>(ir::Op::return_), "return parity");
    static_assert(CCAMR_OP_METHOD == static_cast<int>(ir::Op::method), "method parity");
    static_assert(CCAMR_OP_MM == static_cast<int>(ir::Op::mm), "mm parity");
    static_assert(CCAMR_OP_MMUN == static_cast<int>(ir::Op::mmun), "mmun parity");
    static_assert(CCAMR_OP_GETMETATABLE == static_cast<int>(ir::Op::getmetatable),
                  "getmetatable parity");
    static_assert(CCAMR_OP_SETMETATABLE == static_cast<int>(ir::Op::setmetatable),
                  "setmetatable parity");
    static_assert(CCAMR_OP_RESUME == static_cast<int>(ir::Op::resume), "resume parity");
    static_assert(CCAMR_OP_FORPREP == static_cast<int>(ir::Op::forprep), "forprep parity");
    static_assert(CCAMR_OP_FORLOOP == static_cast<int>(ir::Op::forloop), "forloop parity");
    static_assert(CCAMR_OP_COUNT == static_cast<int>(ir::Op::count), "opcode count parity");
    check(static_cast<int>(CCAMR_MM_COUNT) == ir::kMetamethodEventCount,
          "metamethod event vocabulary matches the IR bound");
    check(static_cast<int>(CCAMR_MM_COUNT) > static_cast<int>(CCAMR_MM_NAME),
          "metamethod event vocabulary is complete");
    // Every IR opcode name must round-trip through the textual parser.
    for (int i = 0; i < static_cast<int>(ir::Op::count); ++i) {
        const ir::Op op = static_cast<ir::Op>(i);
        ir::Op back = ir::Op::nop;
        check(ir::op_from_name(ir::op_name(op), back) && back == op,
              "IR opcode names are unique and parse back");
    }
}

static void test_corpus_lowers_and_verifies() {
    const char* corpus[] = {
        "return 1",
        "local x = 1.5; local y = 0x1p-3; return x + y",
        "local a, b = 1, 2; a, b = b, a; return a, b",
        "local t = {x=1, [2]=3, 4, 5}; t.x = t[2] + t.x; return #t",
        "local function fact(n) if n <= 1 then return 1 else return n * fact(n-1) end end return fact(5)",
        "local f = function(a, ...) local b = ...; return a, b end return f(1,2)",
        "local i = 0; while i < 10 do i = i + 1; if i == 5 then break end end return i",
        "local i = 0; repeat local x = i; i = i + 1 until x > 3; return i",
        "local s = 0; for k, v in pairs({1,2,3}) do s = s + v end return s",
        "local x = 1; do local y = 2; goto out end; ::out:: return x",
        "local obj = {} function obj:m(a) return self, a end return obj:m(1)",
        "local f = function() return 1, 2 end return f()",
        "local a, b, c = f(), g(), h()",
        "local t = {}; local k = 'x'; t[k] = 1; local v = t.x",
        "local t = {1, f()}; local u = {name='n'}",
        "goto out; ::out:: return 1",
    };
    for (const char* source : corpus) {
        try {
            const Program program = compile(source, Limits{});
            verify(program);
            check(program.format_version == kBytecodeVersion, "container version");
            check(program.main < program.functions.size(), "main index");
            for (const Prototype& fn : program.functions) {
                check(fn.code.size() == fn.spans.size(), "parallel span table");
                check(fn.slots.size() == fn.num_slots, "parallel slot table");
                check(fn.max_stack >= 1 && fn.max_stack <= fn.num_slots, "max_stack bound");
            }
        } catch (const Error& error) {
            std::fprintf(stderr, "FAIL: corpus lowering: %s :: %s\n", source, error.what());
            ++failures;
        }
    }
}

static void test_call_vararg_multiret() {
    const Program open = compile("local f = function() return 1, 2 end return 0, f()", Limits{});
    const Prototype& main = open.functions[open.main];
    const Instruction* call = find_op(main, CCAMR_OP_CALL);
    const Instruction* ret = find_op(main, CCAMR_OP_RETURN);
    check(call != nullptr && is_open_count(call->c), "final call keeps an open result list");
    check(ret != nullptr && is_open_count(ret->b), "return forwards the open result list");

    const Program vararg = compile("local function f(a, ...) return a, ... end return f(1,2,3)", Limits{});
    bool saw_vararg = false, saw_open_return = false;
    for (const Prototype& fn : vararg.functions) {
        if (const Instruction* va = find_op(fn, CCAMR_OP_VARARG)) {
            saw_vararg = true;
            check(va->b == 1 || is_open_count(va->b), "vararg count is explicit or open");
        }
        if (const Instruction* r = find_op(fn, CCAMR_OP_RETURN))
            saw_open_return = saw_open_return || is_open_count(r->b);
    }
    check(saw_vararg, "vararg function has a vararg instruction");
    check(saw_open_return, "vararg return forwards an open list");

    const Program adjusted = compile("local a, b, c = f(), g(), h()", Limits{});
    const Instruction* first = find_op(adjusted.functions[adjusted.main], CCAMR_OP_CALL);
    check(first != nullptr && first->c == 1, "non-final call is adjusted to one result");

    const ir::Module module = ir::lower(parse("local x = 1; return x", Limits{}), Limits{});
    const Program reparsed = compile_ir_text(ir::format_module(module), Limits{});
    verify(reparsed);
    check(reparsed.functions.size() == module.protos.size(), "IR text round-trip keeps prototypes");
}

static void test_limits() {
    {
        Limits limits;
        limits.instructions = 0;
        bool threw = false;
        try { compile("return 1", limits); } catch (const Error&) { threw = true; }
        check(threw, "instruction Limit enforced");
    }
    {
        Limits limits;
        limits.locals = 0;
        bool threw = false;
        try { compile("return 1", limits); } catch (const Error&) { threw = true; }
        check(threw, "slot Limit enforced");
    }
    {
        Program program = with_body(Instruction{CCAMR_OP_LOADK, 0, 0, 0, 0, 0});
        program.functions[0].constants.push_back(Value(std::int64_t(1)));
        Limits limits;
        limits.tokens = 0;
        bool threw = false;
        try { verify(program, limits); } catch (const Error& e) {
            threw = std::string(e.what()).find("constant limit") != std::string::npos;
        }
        check(threw, "constant Limit enforced");
    }
    {
        Program program = one_program();
        program.functions[0].slots.assign(2, SlotInfo{0, 0, false});
        program.functions[0].num_slots = 2;
        program.functions[0].max_stack = 2;
        program.functions[0].spans.push_back(Span{});
        program.functions[0].code.insert(program.functions[0].code.begin(),
                                         Instruction{CCAMR_OP_MOVE, 0, 1, 0, 0, 0});
        expect_reject(program, "stack underflow", "read-before-assignment rejected");
    }
}

static void test_malformed() {
    {
        Program program = one_program();
        program.format_version = 99;
        expect_reject(program, "version", "bad container version");
    }
    {
        Program program = one_program();
        program.main = 7;
        expect_reject(program, "main", "bad main index");
    }
    expect_reject(with_body(Instruction{static_cast<ccamr_opcode>(CCAMR_OP_COUNT), 0, 0, 0, 0, 0}),
                  "opcode", "invalid opcode");
    expect_reject(with_body(Instruction{CCAMR_OP_LOADK, 0, 3, 0, 0, 0}),
                  "constant index", "constant index out of range");
    expect_reject(with_body(Instruction{CCAMR_OP_MOVE, 0, 5, 0, 0, 0}),
                  "slot index", "slot index out of range");
    expect_reject(with_body(Instruction{CCAMR_OP_JMP, 99, 0, 0, 0, 0}),
                  "jump target", "jump target out of range");
    expect_reject(with_body(Instruction{CCAMR_OP_BRANCH, 0, 3, 4, 0, 0}),
                  "branch target", "branch target out of range");
    expect_reject(with_body(Instruction{CCAMR_OP_CALL, 0, 0, 0, 0, 9}),
                  "slot range", "call arity violates the frame");
    {
        Program program = one_program();
        program.functions[0].code[0] = Instruction{CCAMR_OP_RETURN, 0, 9, 0, 0, 0};
        expect_reject(program, "slot range", "return count violates the frame");
    }
    expect_reject(with_body(Instruction{CCAMR_OP_GETUPVAL, 0, 4, 0, 0, 0}),
                  "upvalue index", "upvalue index out of range");
    expect_reject(with_body(Instruction{CCAMR_OP_CLOSURE, 0, 4, 0, 0, 0}),
                  "prototype index", "closure prototype out of range");
    expect_reject(with_body(Instruction{CCAMR_OP_SAFEPOINT, 0, 0, 0, 0, 0}),
                  "safepoint index", "safepoint index out of range");
    {
        Program program = one_program();
        program.functions[0].spans.clear();
        expect_reject(program, "span table", "span table mismatch");
    }
    {
        Program program = one_program();
        program.functions[0].slots.clear();
        expect_reject(program, "slot lifetime", "slot table mismatch");
    }
    {
        Program program = one_program();
        program.functions[0].regions.push_back(
            Region{RegionKind::error_region, 2, 1, 0});
        expect_reject(program, "region", "region range out of order");
    }
    {
        Program program = with_body(Instruction{CCAMR_OP_LOADNIL, 0, 0, 0, 0, 0});
        program.functions[0].code.insert(
            program.functions[0].code.begin() + 1,
            Instruction{CCAMR_OP_CALL, 0, 0, kOpen, 0, 0});
        program.functions[0].spans.insert(program.functions[0].spans.begin() + 1, Span{});
        program.functions[0].code.insert(program.functions[0].code.begin() + 2,
                                         Instruction{CCAMR_OP_LOADNIL, 0, 0, 0, 0, 0});
        program.functions[0].spans.insert(program.functions[0].spans.begin() + 2, Span{});
        expect_reject(program, "open multi-result", "unconsumed open result list");
    }
    {
        Program program = one_program();
        program.functions[0].code.clear();
        program.functions[0].spans.clear();
        expect_reject(program, "no instructions", "empty function");
    }
    {
        Program program = one_program();
        program.functions[0].code.back() =
            Instruction{CCAMR_OP_LOADNIL, 0, 0, 0, 0, 0};
        expect_reject(program, "terminator", "implicit fall-off-end rejected");
    }
    expect_reject(with_body(Instruction{CCAMR_OP_LOADBOOL, 0, 2, 0, 0, 0}),
                  "loadbool", "loadbool immediate restricted");
    expect_reject(with_body(Instruction{CCAMR_OP_VARARG, 0, 0, 0, 0, 0}),
                  "VARARG", "vararg in a fixed function rejected");
    expect_reject(with_body(Instruction{CCAMR_OP_FORPREP, 0, 0, 0, 0, 0}),
                  "slot range", "numeric for needs three state slots");
    {
        Program program = compile("for i = 1, 3 do end");
        for (auto& in : program.functions[program.main].code)
            if (in.op == CCAMR_OP_FORLOOP) in.a = in.b + 2;
        expect_reject(program, "separate result", "numeric for result cannot overlap state");
    }
}

// --- metatable-aware lowering ---------------------------------------------

static void test_method_lowering() {
    const Program program =
        compile("local t = {v = 41}; function t:add(x) return self.v + x end "
                "local r = t:add(1); return r",
                Limits{});
    const Instruction* method = find_op(program.functions[program.main], CCAMR_OP_METHOD);
    check(method != nullptr, "single-result method call lowers to METHOD");
    if (method != nullptr) {
        check(method->c == 1, "METHOD delivers one result");
        check(method->aux == 1, "METHOD records the explicit argument count");
        check(method->d < program.functions[program.main].constants.size() &&
                  program.functions[program.main].constants[method->d].is_string() &&
                  *program.functions[program.main].constants[method->d].as_string() == "add",
              "METHOD name constant is the method string");
    }
    // Execution parity: the METHOD form runs the same as the call form.
    VM vm;
    const Value value = vm.execute(program);
    check(value.as_integer() != nullptr && *value.as_integer() == 42,
          "METHOD executes through the reference VM");

    // A METHOD whose name constant is not a string is rejected.
    {
        Program bad = program;
        Prototype& fn = bad.functions[bad.main];
        Instruction* target = nullptr;
        for (Instruction& in : fn.code)
            if (in.op == CCAMR_OP_METHOD) target = &in;
        if (target != nullptr) {
            for (std::size_t i = 0; i < fn.constants.size(); ++i)
                if (!fn.constants[i].is_string()) target->d = static_cast<std::uint32_t>(i);
        }
        check(target != nullptr, "method instruction available for corruption");
        expect_reject(bad, "method name is not a string", "METHOD name typing");
    }
    // RESUME cannot take an open argument list (the VM cannot read it).
    expect_reject(with_body(Instruction{CCAMR_OP_RESUME, 0, 0, kOpen, 0, kOpen}),
                  "RESUME argument list", "open resume argument list rejected");
    expect_reject(with_body(Instruction{CCAMR_OP_MM, 0, 0, 0, 0, CCAMR_MM_COUNT}),
                  "metamethod event", "metamethod event id bounded");
}

// --- optimisation parity ---------------------------------------------------

static bool same_value(const Value& a, const Value& b) {
    if (a.is_integer() && b.is_integer()) return *a.as_integer() == *b.as_integer();
    if (a.is_number() && b.is_number()) {
        const double x = a.is_integer() ? static_cast<double>(*a.as_integer()) : *a.as_float();
        const double y = b.is_integer() ? static_cast<double>(*b.as_integer()) : *b.as_float();
        return std::memcmp(&x, &y, sizeof x) == 0;
    }
    if (a.is_string() && b.is_string()) return *a.as_string() == *b.as_string();
    if (a.is_boolean() && b.is_boolean()) return *a.as_boolean() == *b.as_boolean();
    return a.is_nil() && b.is_nil();
}

static void test_optimize_parity() {
    const char* corpus[] = {
        "return 1 + 2 * 3",
        "local x = 2 + 3 * 4; return x",
        "return 0x7fffffffffffffff + 1",
        "return (1 << 64) | (8 >> 1) | (7 & 3) | (7 ~ 3)",
        "return -(0.0), 1 / 0, 2 ^ 10",
        "local x = 7 // 2; local y = 7 % 2; return x + y",
        "local t = {}; t.x = 2 + 3; return t.x",
        "local function f(a) return a + 1 end return f(1 + 1)",
        "local a, b = 1, 2; a, b = b, a; return a * 10 + b",
        "local s = 0; for i = 1, 4 do s = s + i end return s",
        "local s = 0; for i = '1', 2, 0.5 do s = s + i end return s",
        "local t = {1, 2, 3}; local u = {}; local i = 0; while i < 3 do i = i + 1 end return t[1] + i",
        "local obj = {}; function obj:m(a) return self, a end local r = obj:m(1); return r ~= nil",
        "local x = 5; do local y = 2 + 2; x = x + y end return x",
    };
    VM vm;
    for (const char* source : corpus) {
        try {
            const Program plain = compile(source, Limits{});
            ir::Module module = ir::lower(parse(source, Limits{}), Limits{});
            ir::optimize(module);
            const Program optimised = compile_module(module, Limits{});
            verify(optimised);
            const Value expected = vm.execute(plain);
            const Value actual = vm.execute(optimised);
            if (!same_value(expected, actual)) {
                std::fprintf(stderr, "FAIL: optimisation changed the result of: %s\n", source);
                ++failures;
            }
        } catch (const Error& error) {
            std::fprintf(stderr, "FAIL: optimisation parity: %s :: %s\n", source, error.what());
            ++failures;
        }
    }
    // Errors survive optimisation with the same message and category.
    {
        const char* erroring[] = {"return 1 + nil", "local t = nil; return t.x",
                                  "return (nil)()", "for i = 2, 1, 0 do end"};
        for (const char* source : erroring) {
            std::string plain_error, optimised_error;
            try {
                vm.execute(compile(source, Limits{}));
            } catch (const Error& error) {
                plain_error = error.what();
            }
            try {
                ir::Module module = ir::lower(parse(source, Limits{}), Limits{});
                ir::optimize(module);
                vm.execute(compile_module(module, Limits{}));
            } catch (const Error& error) {
                optimised_error = error.what();
            }
            if (plain_error.empty() || plain_error != optimised_error) {
                std::fprintf(stderr, "FAIL: optimisation changed the error of: %s\n", source);
                ++failures;
            }
        }
    }
    // Constant folding is visible in the executable form and removes the work.
    {
        ir::Module module = ir::lower(parse("local x = 2 + 3 * 4; return x", Limits{}), Limits{});
        const ir::OptimizeStats stats = ir::optimize(module);
        check(stats.folded == 2 && stats.removed > 0, "folding and DCE report their work");
        const Program program = compile_module(module, Limits{});
        verify(program);
        check(compile_ir_text(ir::format_module(module), Limits{}).functions.size() ==
                  program.functions.size(),
              "optimised IR text round-trips");
    }
}

int main() {
    test_opcode_inventory();
    test_corpus_lowers_and_verifies();
    test_call_vararg_multiret();
    test_limits();
    test_malformed();
    test_method_lowering();
    test_optimize_parity();
    if (failures != 0) {
        std::fprintf(stderr, "%d bytecode test(s) failed\n", failures);
        return 1;
    }
    std::printf("bytecode tests passed\n");
    return 0;
}
