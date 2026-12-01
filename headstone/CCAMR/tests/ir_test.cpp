// Semantic IR tests: lowering precision, canonical text round-trip, verifier
// acceptance/rejection per rule, structured lowering diagnostics, and the
// versioned binary container (round-trip, truncation, single-bit corruption).
#include "ccamr/ir.hpp"
#include "ccamr/ir_verify.hpp"
#include "ccamr/parser.hpp"
#include "ccamr/serialize.hpp"
#include <algorithm>
#include <cstdio>
#include <memory>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

using namespace ccamr::ir;
using ccamr::Chunk;
using ccamr::Limits;
using ccamr::parse;

static int failures = 0;

static void check(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

static Module compile_ok(const std::string& source) {
    const Chunk chunk = parse(source);
    LowerResult lowered = lower_checked(chunk);
    check(lowered.ok(), ("lowering failed: " + source).c_str());
    if (!lowered.ok()) {
        for (const LowerError& error : lowered.errors)
            std::fprintf(stderr, "  %s: %s\n", lower_error_name(error.kind), error.message.c_str());
        return Module{};
    }
    const VerifyReport report = verify(lowered.module);
    check(report.ok(), ("verification failed: " + source).c_str());
    for (const VerifyDiagnostic& diagnostic : report.diagnostics)
        if (diagnostic.severity == Severity::error)
            std::fprintf(stderr, "  %s: %s\n", verify_rule_name(diagnostic.rule),
                         diagnostic.message.c_str());
    return lowered.module;
}

static const Instr* find_op(const Module& module, Op op) {
    for (const Proto& proto : module.protos)
        for (const Block& block : proto.blocks)
            for (const Instr& instr : block.instructions)
                if (instr.op == op) return &instr;
    return nullptr;
}

static std::size_t count_op(const Module& module, Op op) {
    std::size_t count = 0;
    for (const Proto& proto : module.protos)
        for (const Block& block : proto.blocks)
            for (const Instr& instr : block.instructions)
                if (instr.op == op) ++count;
    return count;
}

static bool has_rule(const VerifyReport& report, VerifyRule rule, Severity severity) {
    for (const VerifyDiagnostic& diagnostic : report.diagnostics)
        if (diagnostic.rule == rule && diagnostic.severity == severity) return true;
    return false;
}

static void expect_rule(const Module& module, VerifyRule rule, const char* what,
                        const Limits& limits = {}) {
    const VerifyReport report = verify(module, limits);
    if (!has_rule(report, rule, Severity::error)) {
        std::fprintf(stderr, "FAIL: expected rule %s: %s\n", verify_rule_name(rule), what);
        ++failures;
    }
}

static void test_text_round_trip() {
    const std::vector<std::string> corpus = {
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
    };
    for (const std::string& source : corpus) {
        const Module module = compile_ok(source);
        const std::string text = format_module(module);
        const TextParseResult reparsed = parse_module(text);
        check(reparsed.ok(), "textual IR re-parses");
        if (reparsed.ok()) check(format_module(reparsed.module) == text, "text round-trip is byte-identical");
    }
}

static void test_lowering_shape() {
    {
        const Module module = compile_ok("local x = 1; return x + 2");
        check(module.format_version == kFormatVersion, "module carries format version");
        check(count_op(module, Op::loadk) == 2, "two integer constants load");
        check(count_op(module, Op::add) == 1, "addition lowers to add");
        check(count_op(module, Op::return_) == 1, "return terminator present");
        check(module.protos[0].gc_roots.size() == 1, "conservative GC root installed");
        check(find_op(module, Op::safepoint) == nullptr, "no call, no safepoint");
    }
    {
        const Module module = compile_ok("local f = function() return 1, 2 end return f()");
        const Instr* call = find_op(module, Op::call);
        check(call != nullptr && call->c == kMulti, "tail call keeps all results");
        const Instr* ret = nullptr;
        for (const Block& block : module.protos[0].blocks)
            for (const Instr& instr : block.instructions)
                if (instr.op == Op::return_) ret = &instr;
        check(ret != nullptr && ret->b == kMulti, "return passes an open result list");
        check(find_op(module, Op::closure) != nullptr, "function expression lowers to closure");
        check(find_op(module, Op::safepoint) != nullptr, "call site carries a safepoint");
    }
    {
        const Module module = compile_ok("local a, b, c = f(), g(), h()");
        const Instr* call = find_op(module, Op::call);
        check(call != nullptr && call->c == 1, "non-final call is adjusted to one result");
    }
    {
        const Module module = compile_ok("local t = {}; local k = 'x'; t[k] = 1; local v = t.x");
        check(count_op(module, Op::settable) == 1, "dynamic key store uses settable");
        check(count_op(module, Op::getfield) >= 1, "field load uses getfield");
        check(count_op(module, Op::safepoint) == 0, "plain table access has no call safepoint");
    }
    {
        const Module module = compile_ok("local t = {1, f()}; local u = {name='n'}");
        check(count_op(module, Op::newtable) == 2, "table constructor allocates");
        check(find_op(module, Op::setlist) != nullptr, "open trailing array field uses setlist");
        check(find_op(module, Op::setfieldraw) != nullptr, "named field uses raw store");
        check(find_op(module, Op::setindexraw) != nullptr, "fixed array field uses raw store");
    }
    {
        const Module module = compile_ok(
            "local o = {}; function o:m(a) return self, a end return o:m(1)");
        const Instr* field = find_op(module, Op::getfield);
        check(field != nullptr, "method call loads the method field");
        check(count_op(module, Op::closure) == 1, "method declaration creates a closure");
    }
    {
        const Module module = compile_ok("goto out; ::out:: return 1");
        const Instr* jump = find_op(module, Op::jmp);
        check(jump != nullptr && jump->aux == 1, "source goto is marked aux=1");
        check(count_op(module, Op::return_) == 1, "label block continues after target");
    }
}

static void test_verifier_rejections() {
    {
        Module module = compile_ok("return 1");
        module.format_version = 99;
        expect_rule(module, VerifyRule::version, "bad format version");
    }
    {
        Module module = compile_ok("return 1");
        module.protos[0].parent = 0;
        expect_rule(module, VerifyRule::structure, "main prototype parent");
    }
    {
        Module module = compile_ok("return function() return 1 end");
        module.main = 1;
        expect_rule(module, VerifyRule::structure, "a child cannot be the format-1 main prototype");
    }
    {
        Module module = compile_ok("return 1");
        module.protos[0].upvalues.push_back(module.protos[0].upvalues.front());
        expect_rule(module, VerifyRule::upvalue_legality, "main has duplicate host captures");
        module.protos[0].upvalues.pop_back();
        module.protos[0].upvalues.front().name = "other";
        expect_rule(module, VerifyRule::upvalue_legality, "host capture must be named _ENV");
    }
    {
        Module module = compile_ok("return 1");
        module.protos[0].blocks[0].instructions.insert(
            module.protos[0].blocks[0].instructions.begin(), Instr{Op::count, 0, 0, 0, 0, {}, 0});
        expect_rule(module, VerifyRule::structure, "an unknown opcode is not a nop");
    }
    {
        Module module = compile_ok("return 1");
        module.constants.front().kind = static_cast<ConstantKind>(255);
        expect_rule(module, VerifyRule::constant_typing, "unknown constant kind");
    }
    {
        Module module = compile_ok("return 1");
        module.protos[0].blocks[0].id = 99;
        expect_rule(module, VerifyRule::block_id, "block id mismatch");
    }
    {
        Module module = compile_ok("return 1");
        module.protos[0].blocks[0].instructions.pop_back();
        expect_rule(module, VerifyRule::terminator, "missing terminator");
    }
    {
        Module module = compile_ok("return 1");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::loadk) instr.a = 999;
        expect_rule(module, VerifyRule::register_bounds, "register out of range");
    }
    {
        Module module = compile_ok("return 1");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::loadk) instr.b = 999;
        expect_rule(module, VerifyRule::constant_bounds, "constant out of range");
    }
    {
        Module module = compile_ok("local t = {}; t.x = 1");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::setfield) {
                    Constant wrong;
                    wrong.kind = ConstantKind::integer;
                    wrong.integer = 7;
                    module.constants[static_cast<std::size_t>(instr.b)] = wrong;
                }
        expect_rule(module, VerifyRule::constant_typing, "field name must be a string");
    }
    {
        Module module = compile_ok("while false do end return 1");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::jmp) instr.a = 999;
        expect_rule(module, VerifyRule::block_bounds, "jump target out of range");
    }
    {
        Module module = compile_ok("local f = function() end");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::closure) instr.b = 999;
        expect_rule(module, VerifyRule::proto_bounds, "closure prototype out of range");
    }
    {
        Module module = compile_ok("local x = 1; local function f() return x end");
        auto& captures = module.protos[1].upvalues;
        const auto capture = std::find_if(captures.begin(), captures.end(), [](const Upvalue& up) {
            return up.name == "x";
        });
        check(capture != captures.end(), "child captures local x");
        if (capture != captures.end()) {
            capture->index = 999;
            expect_rule(module, VerifyRule::upvalue_bounds, "upvalue bound");
        }
    }
    {
        Module module = compile_ok("return 1");
        module.protos[0].upvalues[0].source = UpvalueSource::parent_register;
        expect_rule(module, VerifyRule::upvalue_legality, "main upvalue legality");
    }
    {
        Module module = compile_ok("local f = function() end; f()");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::call) instr.aux = 999;
        expect_rule(module, VerifyRule::arity, "call frame exceeds registers");
    }
    {
        Module module = compile_ok("local function f(...) return ... end");
        module.protos[1].vararg = false;
        expect_rule(module, VerifyRule::vararg_legality, "vararg in a fixed function");
    }
    {
        Module module = compile_ok("goto out; ::out:: return 1");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::jmp && instr.aux == 1) {
                    instr.c = 0;
                    module.protos[0].blocks[static_cast<std::size_t>(instr.a)].local_base = 5;
                }
        expect_rule(module, VerifyRule::goto_scope, "goto into a local scope");
    }
    {
        Module module = compile_ok("return f()");
        for (Block& block : module.protos[0].blocks)
            for (std::size_t i = 0; i < block.instructions.size(); ++i)
                if (block.instructions[i].op == Op::call) {
                    Instr nop;
                    nop.op = Op::nop;
                    block.instructions.insert(block.instructions.begin() +
                                                  static_cast<std::ptrdiff_t>(i + 1),
                                              nop);
                }
        expect_rule(module, VerifyRule::multret_context, "open results not consumed");
    }
    {
        Module module = compile_ok("local f = function() end; f()");
        for (Block& block : module.protos[0].blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::safepoint) instr.a = 99;
        expect_rule(module, VerifyRule::safepoint_root, "safepoint root out of range");
    }
    {
        Module module = compile_ok("return 1");
        Proto& proto = module.protos[0];
        proto.num_registers = 2;
        proto.gc_roots[0].count = 2;
        for (Block& block : proto.blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::return_) { instr.a = 1; instr.b = 1; }
        expect_rule(module, VerifyRule::definite_assignment, "read before assignment");
    }
    {
        Limits tight;
        tight.instructions = 0;
        expect_rule(compile_ok("return 1"), VerifyRule::size_limit, "instruction budget", tight);
    }
    {
        const Module module = compile_ok("do return 1 end return 2");
        const VerifyReport report = verify(module);
        check(report.ok(), "unreachable code is a warning, not an error");
        check(has_rule(report, VerifyRule::unreachable, Severity::warning),
              "dead continuation block is reported");
    }
}

static void test_lowering_errors() {
    for (const char* source : {
             "local x <const> = 1; x = 2",
             "local x <close> = nil; x = false",
             "local x <const> = 1; local function f() x = 2 end",
             "local x <const> = 1; local function f() function x() end end",
         }) {
        const Chunk chunk = parse(source);
        const LowerResult result = lower_checked(chunk);
        check(!result.ok(), "const assignment rejected");
        check(!result.errors.empty() && result.errors[0].kind == LowerErrorKind::const_assignment,
              "const assignment carries a structured kind");
    }
    {
        Chunk chunk;
        auto stmt = std::make_unique<ccamr::Stmt>();
        stmt->node = ccamr::BreakStmt{};
        chunk.body.statements.push_back(std::move(stmt));
        const LowerResult result = lower_checked(chunk);
        check(!result.ok(), "break outside a loop rejected");
        check(!result.errors.empty() &&
                  result.errors[0].kind == LowerErrorKind::break_outside_loop,
              "break diagnostic kind");
    }
    {
        Chunk chunk;
        auto stmt = std::make_unique<ccamr::Stmt>();
        ccamr::GotoStmt jump;
        jump.label = "missing";
        stmt->node = std::move(jump);
        chunk.body.statements.push_back(std::move(stmt));
        const LowerResult result = lower_checked(chunk);
        check(!result.ok(), "unresolved goto rejected");
        check(!result.errors.empty() &&
                  result.errors[0].kind == LowerErrorKind::unresolved_name &&
                  result.errors[0].name == "missing",
              "unresolved name is reported structurally");
    }
}

static void test_serialization() {
    const Module module = compile_ok(
        "local t = {1, 2, name='n'}; local function f(a, ...) return a + t[1], ... end "
        "goto skip; ::skip:: return f(3, 4)");
    const std::vector<std::uint8_t> bytes = serialize(module);
    check(bytes.size() > 20, "serialized bytes are produced");
    check(serialize(module) == bytes, "serialization is deterministic");
    const DeserializeResult back = deserialize(bytes);
    check(back.ok(), "serialized module decodes");
    if (back.ok())
        check(format_module(back.module) == format_module(module), "binary round-trip preserves the IR");

    int accepted = 0;
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        const DeserializeResult truncated = deserialize(bytes.data(), n);
        if (truncated.ok()) {
            std::fprintf(stderr, "FAIL: truncation at %zu accepted\n", n);
            ++accepted;
        }
    }
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        std::vector<std::uint8_t> corrupted = bytes;
        corrupted[i] ^= 0x01;
        const DeserializeResult flipped = deserialize(corrupted);
        if (flipped.ok()) {
            std::fprintf(stderr, "FAIL: bit flip at %zu accepted\n", i);
            ++accepted;
        }
    }
    check(accepted == 0, "truncation and single-bit corruption are rejected");

    {
        Module special = compile_ok("return 1.5");
        for (Constant& constant : special.constants)
            if (constant.kind == ConstantKind::floating) {
                const std::uint64_t bits = 0x7ff8000000000001ull;  // quiet NaN payload
                std::memcpy(&constant.floating, &bits, sizeof bits);
            }
        const std::string text = format_module(special);
        const TextParseResult parsed = parse_module(text);
        check(parsed.ok() && format_module(parsed.module) == text,
              "floating constants round-trip by exact bits");
    }
    bool threw = false;
    Module invalid = module;
    invalid.format_version = 99;
    try {
        (void)serialize(invalid);
    } catch (const ccamr::Error&) {
        threw = true;
    }
    check(threw, "serialize refuses an invalid module");
    check(!parse_module("not ir").ok(), "textual garbage is rejected");
}

static std::string text_after_second_pass(Module module) {
    optimize(module);
    return format_module(module);
}


// --- operand roles ---------------------------------------------------------

static void test_operand_roles() {
    // Raw integer-key access is a constant-pool operation exactly like the
    // metamethod-capable form: lowering, the verifier and bytecode lowering all
    // treat the operand as a constant index, so `op_info` must say `Role::k`.
    check(op_info(Op::getindex).c == Role::k, "getindex key operand is a constant");
    check(op_info(Op::getindexraw).c == Role::k, "getindexraw key operand is a constant");
    check(op_info(Op::setindex).b == Role::k, "setindex key operand is a constant");
    check(op_info(Op::setindexraw).b == Role::k, "setindexraw key operand is a constant");
    check(op_info(Op::getfield).c == Role::k && op_info(Op::setfield).b == Role::k,
          "field name operands are constants");
    check(op_info(Op::method).c == Role::k, "method name operand is a constant");
    check(op_info(Op::loadk).b == Role::k, "loadk operand is a constant");
    check(op_info(Op::getindexraw).a == Role::reg_d &&
              op_info(Op::getindexraw).b == Role::reg_r,
          "getindexraw destination/table roles");
    check(op_info(Op::setindexraw).a == Role::reg_r &&
              op_info(Op::setindexraw).c == Role::reg_r,
          "setindexraw table/value roles");

    Module module = compile_ok("local t = {}; t[2] = 1; return t[2]");
    for (Proto& proto : module.protos)
        for (Block& block : proto.blocks)
            for (Instr& instr : block.instructions) {
                if (instr.op == Op::getindex) instr.op = Op::getindexraw;
                if (instr.op == Op::setindex) instr.op = Op::setindexraw;
            }
    const Instr* get = find_op(module, Op::getindexraw);
    const Instr* set = find_op(module, Op::setindexraw);
    check(get != nullptr && set != nullptr, "module exercises both raw index ops");
    if (get != nullptr)
        check(get->c >= 0 && static_cast<std::size_t>(get->c) < module.constants.size() &&
                  module.constants[static_cast<std::size_t>(get->c)].kind == ConstantKind::integer,
              "getindexraw c indexes an integer constant");
    if (set != nullptr)
        check(set->b >= 0 && static_cast<std::size_t>(set->b) < module.constants.size() &&
                  module.constants[static_cast<std::size_t>(set->b)].kind == ConstantKind::integer,
              "setindexraw b indexes an integer constant");
    check(verify(module).ok(), "raw index ops verify after the role fix");

    // An out-of-range key must be reported as a constant-pool problem.
    Module broken = module;
    for (Proto& proto : broken.protos)
        for (Block& block : proto.blocks)
            for (Instr& instr : block.instructions)
                if (instr.op == Op::getindexraw) instr.c = 9999;
    expect_rule(broken, VerifyRule::constant_bounds, "getindexraw key is constant-checked");

    // Both ops survive the textual and the binary interchange forms.
    const std::string text = format_module(module);
    const TextParseResult parsed = parse_module(text);
    check(parsed.ok() && format_module(parsed.module) == text,
          "raw index ops round-trip through canonical text");
    const std::vector<std::uint8_t> bytes = serialize(module);
    const DeserializeResult restored = deserialize(bytes);
    check(restored.ok() && format_module(restored.module) == text,
          "raw index ops round-trip through the binary container");
}

// --- method lowering and metatable op coverage -----------------------------

static void test_method_lowering() {
    const Module module = compile_ok(
        "local t = {v = 41}; function t:add(x) return self.v + x end "
        "local r = t:add(1); return r");
    const Instr* method = find_op(module, Op::method);
    check(method != nullptr, "single-result method call lowers to `method`");
    if (method != nullptr) {
        check(op_info(Op::method).a == Role::reg_d && op_info(Op::method).b == Role::reg_r &&
                  op_info(Op::method).c == Role::k,
              "method roles: D R K");
        check(method->c >= 0 && static_cast<std::size_t>(method->c) < module.constants.size() &&
                  module.constants[static_cast<std::size_t>(method->c)].kind ==
                      ConstantKind::string &&
                  module.constants[static_cast<std::size_t>(method->c)].string == "add",
              "method operand names the method string constant");
        check(method->aux == 1, "method records the explicit argument count");
    }
    const std::string text = format_module(module);
    const TextParseResult parsed = parse_module(text);
    check(parsed.ok() && format_module(parsed.module) == text,
          "method modules round-trip through canonical text");
    const std::vector<std::uint8_t> bytes = serialize(module);
    const DeserializeResult restored = deserialize(bytes);
    check(restored.ok() && format_module(restored.module) == text,
          "method modules round-trip through the binary container");
    check(serialize(module) == bytes, "serialization stays deterministic with method ops");

    // A multi-result method call cannot be a 4-operand `method` (the name
    // constant and the result count would collide), so it keeps the explicit
    // getfield + call lowering. Both forms must verify.
    const Module open_module =
        compile_ok("local t = {}; function t:m() return 1, 2 end "
                   "local a, b = t:m(); return a, b");
    check(find_op(open_module, Op::method) == nullptr,
          "open multi-result method calls stay getfield + call");
    check(find_op(open_module, Op::getfield) != nullptr, "open method call keeps getfield");

    // The remaining metatable/coroutine opcodes are unreachable from source:
    // they are only valid in a hand-written module. This keeps the coverage
    // claim honest instead of pretending the VM dispatches them for us.
    for (const char* source :
         {"return 1", "local t = {}; t.x = 1; return t.x", "return (function(a) return a end)(1)",
          "for i = 1, 3 do end return 1", "local co = nil; return co"}) {
        const Module sample = compile_ok(source);
        check(count_op(sample, Op::mm) == 0 && count_op(sample, Op::mmun) == 0 &&
                  count_op(sample, Op::resume) == 0 &&
                  count_op(sample, Op::getmetatable) == 0 &&
                  count_op(sample, Op::setmetatable) == 0,
              "metatable/coroutine opcodes are not emitted by lowering");
    }
    // ...but a hand-built `mm` is verifier-checked, including the event id.
    Module hand = compile_ok("local t = {}; return t");
    {
        Block& block = hand.protos[0].blocks[0];
        Instr mm;
        mm.op = Op::mm;
        mm.a = 0;
        mm.b = 0;
        mm.c = 0;
        mm.aux = kMetamethodEventCount;  // one past the vocabulary
        block.instructions.insert(block.instructions.begin(), mm);
    }
    expect_rule(hand, VerifyRule::arity, "metamethod event id is bounded");
}

// --- open result lists -----------------------------------------------------

static void test_open_result_lists() {
    // A valid open list is a same-block, adjacent producer/consumer pair.
    const Module ok_module = compile_ok(
        "local function f() return 1, 2 end return f()");
    check(verify(ok_module).ok(), "adjacent open producer/consumer verify");

    // Producer followed by a branch target (control flow) must be rejected.
    Module crossing = compile_ok("local function f() return 1 end return f()");
    for (Proto& proto : crossing.protos)
        for (Block& block : proto.blocks)
            for (std::size_t i = 0; i < block.instructions.size(); ++i)
                if (block.instructions[i].op == Op::call && block.instructions[i].c < 0) {
                    Instr jump;
                    jump.op = Op::jmp;
                    jump.a = 0;
                    block.instructions.insert(
                        block.instructions.begin() + static_cast<std::ptrdiff_t>(i + 1), jump);
                }
    expect_rule(crossing, VerifyRule::multret_context,
                "open result list may not cross a block boundary");

    // An open consumer without a producer in its own block is rejected too.
    Module orphan = compile_ok("local function f() return 1 end return f()");
    for (Proto& proto : orphan.protos)
        for (Block& block : proto.blocks)
            for (std::size_t i = 0; i < block.instructions.size(); ++i)
                if (block.instructions[i].op == Op::call && block.instructions[i].c < 0)
                    block.instructions[i].c = 1;  // close the producer
    expect_rule(orphan, VerifyRule::multret_context, "open consumer needs an open producer");
}

// --- optimisation ----------------------------------------------------------

static std::size_t total_instructions(const Module& module) {
    std::size_t count = 0;
    for (const Proto& proto : module.protos)
        for (const Block& block : proto.blocks) count += block.instructions.size();
    return count;
}

static void test_optimize() {
    {
        // Pure folding: 2 + 3 * 4 becomes one constant load, and the dead
        // literal loads are removed.
        Module module = compile_ok("local x = 2 + 3 * 4; return x");
        const std::size_t before = total_instructions(module);
        const OptimizeStats stats = optimize(module);
        check(stats.folded == 2, "two bit-vector/number ops fold");
        check(stats.removed > 0 && total_instructions(module) < before,
              "dead constant loads are eliminated");
        check(count_op(module, Op::add) == 0 && count_op(module, Op::mul) == 0,
              "folded ops leave no arithmetic");
        bool found = false;
        for (const Constant& constant : module.constants)
            if (constant.kind == ConstantKind::integer && constant.integer == 14) found = true;
        check(found, "folded result is pooled as an integer constant");
        check(verify(module).ok(), "optimised module still verifies");
        check(format_module(module) == text_after_second_pass(module),
              "a second optimisation pass is a fixpoint");
    }
    {
        // Folding is bit-exact and Lua-exact: integer overflow wraps, shifts
        // follow luaV_shiftl and -0.0 keeps its sign.
        Module wrap = compile_ok("return 0x7fffffffffffffff + 1");
        optimize(wrap);
        bool saw_min = false;
        for (const Constant& constant : wrap.constants)
            if (constant.kind == ConstantKind::integer &&
                constant.integer == std::numeric_limits<std::int64_t>::min())
                saw_min = true;
        check(saw_min, "integer overflow folds with wrap-around semantics");

        Module shift = compile_ok("return (1 << 64) | (8 >> 1)");
        optimize(shift);
        bool saw_zero = false, saw_four = false;
        for (const Constant& constant : shift.constants) {
            if (constant.kind == ConstantKind::integer && constant.integer == 0) saw_zero = true;
            if (constant.kind == ConstantKind::integer && constant.integer == 4) saw_four = true;
        }
        check(saw_zero && saw_four, "shifts fold with Lua's >=64 / negative rules");

        Module neg_zero = compile_ok("return -(0.0)");
        optimize(neg_zero);
        bool negative = false;
        for (const Constant& constant : neg_zero.constants) {
            if (constant.kind == ConstantKind::floating && constant.floating == 0.0 &&
                std::signbit(constant.floating))
                negative = true;
        }
        check(negative, "folding keeps the sign of -0.0");
    }
    {
        // No folding across effects or errors: ops that can raise or dispatch a
        // metamethod stay, and effectful instructions are never deleted.
        Module module = compile_ok(
            "local t = {}; local x = 7 // 2; local y = 7 % 2; t[x] = y; return t[x]");
        const OptimizeStats stats = optimize(module);
        check(stats.folded == 0, "idiv/mod are never folded (they can raise)");
        check(count_op(module, Op::idiv) == 1 && count_op(module, Op::mod) == 1,
              "raises-capable arithmetic survives optimisation");
        check(count_op(module, Op::newtable) == 1 && count_op(module, Op::settable) == 1,
              "table effects survive optimisation");
    }
    {
        // Dead stores are removed, but error/yield/close/safepoints and calls
        // stay even when their results are unused.
        Module module = compile_ok(
            "local t = {}; local unused = 99; return t");
        const OptimizeStats stats = optimize(module);
        check(stats.removed > 0, "dead local stores are removed");
        check(verify(module).ok(), "DCE keeps the module valid");

        Module effect = compile_ok("local function f() end f() f()");
        const std::size_t before = total_instructions(effect);
        optimize(effect);
        check(count_op(effect, Op::call) == 2, "calls are never removed");
        check(count_op(effect, Op::safepoint) == 2, "safepoints are never removed");
        check(total_instructions(effect) == before, "an effectful block is unchanged");
        check(count_op(compile_ok("local t = {}; return t.x"), Op::getfield) == 1,
              "metamethod-capable gets stay in the stream");

        // Nothing with an effect, and no terminator, is ever deletable.
        for (Op op : {Op::error_, Op::yield, Op::close, Op::tbc, Op::safepoint,
                      Op::setupval, Op::return_, Op::jmp, Op::branch, Op::tailcall,
                      Op::call, Op::method, Op::resume, Op::mm, Op::mmun,
                      Op::settable, Op::setfield, Op::setlist, Op::add, Op::idiv,
                      Op::mod, Op::concat, Op::len, Op::gettable, Op::eq}) {
            Instr probe;
            probe.op = op;
            check(!optimize_detail::deletable(probe),
                  "effectful/raising/terminator ops are never deletable");
        }
    }
    {
        // The pass is verifier-gated and deterministic.
        Module invalid = compile_ok("return 1");
        invalid.protos[0].blocks[0].instructions.back().a = 999;
        bool threw = false;
        try {
            optimize(invalid);
        } catch (const ccamr::Error&) {
            threw = true;
        }
        check(threw, "optimize refuses an invalid module");

        Module first = compile_ok("local x = 1 + 2 * 3; return x");
        Module second = first;
        optimize(first);
        optimize(second);
        check(format_module(first) == format_module(second),
              "optimize is deterministic");
    }
}

int main() {
    test_text_round_trip();
    test_lowering_shape();
    test_verifier_rejections();
    test_lowering_errors();
    test_serialization();
    test_operand_roles();
    test_method_lowering();
    test_open_result_lists();
    test_optimize();
    if (failures != 0) {
        std::fprintf(stderr, "%d IR test failure(s)\n", failures);
        return 1;
    }
    std::printf("ir tests passed\n");
    return 0;
}
