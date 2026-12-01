// Umbrella integration test: one TU includes <ccamr/ccamr.hpp>, exercises the
// end-to-end source -> AST -> IR -> bytecode -> reference VM path plus the
// state/embedding, table and standard-library surfaces, and links against a
// second TU that includes the same umbrella (multi-TU ODR check).
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <ccamr/ccamr.hpp>
// The C ABI header is dual-language and deliberately outside the C++ umbrella.
// Here we only assert its frozen constants/structs are visible to a C++
// consumer; the real link-level C fixture is tests/embed_c_test.c (CTest
// `embed_c`) and the two-TU fixture is CTest `embed_two_unit`.
#include <ccamr/ccamr_c.h>

#include <cassert>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

int integration_second_tu();

namespace {

using namespace ccamr;

std::int64_t as_int(const Value& value) {
    const auto* integer = std::get_if<std::int64_t>(&value.storage());
    assert(integer != nullptr);
    return *integer;
}

std::string as_string(const Value& value) {
    const auto* text = std::get_if<std::string>(&value.storage());
    assert(text != nullptr);
    return *text;
}

bool run_throws(const std::string& source, Limits limits = {}) {
    try {
        (void)run(source, limits);
        return false;
    } catch (const std::exception&) {
        return true;
    }
}

// True only when the chunk fails with an explicit `ErrorKind::unsupported`;
// a different error is not evidence that a feature is deliberately refused.
bool run_unsupported(const std::string& source, StateOptions options = {}) {
    try {
        (void)run(source, options);
        return false;
    } catch (const StateError& error) {
        return error.kind() == ErrorKind::unsupported;
    } catch (const std::exception&) {
        return false;
    }
}

void check_language_end_to_end() {
    // Numeric semantics (wrapping integers, float division) and strings.
    assert(as_int(run("return 9223372036854775807 + 1")) ==
           std::numeric_limits<std::int64_t>::min());
    assert(std::get<double>(run("return 5 / 2").storage()) == 2.5);
    assert(as_string(run("return 'a' .. 'b' .. 'c'")) == "abc");

    // Statements, loops, locals and closures.
    assert(as_int(run("local s = 0; for i = 1, 10 do s = s + i end; return s")) == 55);
    assert(as_int(run("local i = 0; while i < 5 do i = i + 1 end; return i")) == 5);
    assert(as_int(run("local function add(x) return function(y) return x + y end end;"
                      "return add(40)(2)")) == 42);

    // Tables, indexing, length and method-free field access.
    assert(as_int(run("local t = {10, 20, 30}; return t[2]")) == 20);
    assert(as_int(run("local t = {x = 7}; return t.x")) == 7);
    assert(as_int(run("local t = {}; t.a = 9; return t.a")) == 9);
    assert(as_int(run("return #('hello')")) == 5);

    // Standard library through the VM's registered functions. Table functions
    // use the machine's `__ccamr.table.*` bridge.
    assert(as_string(run("return string.upper('abc')")) == "ABC");
    assert(as_int(run("return math.max(1, 9, 3)")) == 9);
    assert(as_string(run("return type(nil)")) == "nil");
    assert(as_int(run("return select('#', 1, 2, 3)")) == 3);
    assert(as_string(run("return table.concat({'a', 'b', 'c'}, '-')")) == "a-b-c");
    assert(as_int(run("local t = {3, 1, 2}; table.sort(t); return t[1]")) == 1);

    // Multiple results: adjustment, varargs, open call arguments and the
    // table-constructor tail.
    assert(as_int(run("local function f() return 1, 2, 3 end;"
                      "local a, b, c = f(); return a + b + c")) == 6);
    assert(as_int(run("local function f(...) return ... end;"
                      "local a, b = f(4, 5); return a * b")) == 20);
    assert(as_int(run("local function f() return 1, 2 end;"
                      "return select('#', f())")) == 2);
    assert(as_int(run("local function f() return 1, 2 end;"
                      "local t = {10, f()}; return t[2] + t[3]")) == 3);
}

void check_gradual_type_gating() {
    constexpr std::string_view mismatch = "\nlocal answer: Int64 = '42'; return answer";
    assert(as_string(run(mismatch)) == "42");
    const auto checked = compile_checked("local answer: Int64 = 42; return answer");
    assert(as_int(VM().execute(checked)) == 42);
    try {
        (void)compile_checked(parse(mismatch));
        assert(false && "compile_checked accepted a type mismatch");
    } catch (const Error& error) {
        assert(error.where().begin.line == 2);
    }

    StateOptions options;
    options.check_types = true;
    Engine engine(options);
    Program program = checked;
    const EmbedResult failure = engine.compile(mismatch, program);
    assert(failure.status == Status::compile_error);
    assert(failure.span.begin.line == 2);
    assert(as_int(engine.execute(program).value) == 42);
    // A type may be named "limit"; its diagnostic is still a compile error.
    assert(engine.compile("local n: limit = 42", program).status == Status::compile_error);

    constexpr std::string_view dynamic = R"(
        local source = "\nlocal answer: Int64 = '42'; return answer"
        local text, text_error = load(source, '@typed.lua')
        local pieces = {source}
        local reader, reader_error = load(function()
            return table.remove(pieces)
        end, '=reader')
        if text and reader then return text() == '42' and reader() == '42' end
        return text == nil and reader == nil and
               text_error:find('typed.lua:2:', 1, true) ~= nil and
               reader_error:find('reader:2:', 1, true) ~= nil
    )";
    assert(raw_equal(run(dynamic), Value(true)));
    assert(raw_equal(run_retained(dynamic, options).value(), Value(true)));

    constexpr std::string_view meta = R"(
        local ast = meta.parse("local answer: Int64 = '42'; return answer")
        local document = meta.serialize(ast)
        local ok, value = pcall(meta.run_sexpr, document)
        if ok then return value end
        return value:find('meta.run_sexpr', 1, true) ~= nil
    )";
    assert(as_string(run(meta)) == "42");
    assert(raw_equal(run(meta, options), Value(true)));
}

void check_program_pipeline() {
    // parse -> compile (which lowers IR and verifies) -> execute.
    const Chunk chunk = parse("local t = {1, 2, 3}; return t[1] + t[3]");
    const Program program = compile(chunk);
    verify(program);
    assert(!program.functions.empty());
    assert(as_int(VM().execute(program)) == 4);

    // Canonical IR text round-trip reaches the same verified program.
    const ir::Module module = ir::lower(chunk);
    ir::verify_or_throw(module);
    const std::string text = ir::format_module(module);
    const ir::TextParseResult decoded = ir::parse_module(text);
    assert(decoded.ok());
    assert(ir::format_module(decoded.module) == text);
}

void check_limits_and_spans() {
    // Every documented budget is enforced rather than ignored.
    {
        Limits limits;
        limits.source_bytes = 8;
        assert(run_throws("return 1 + 2 + 3 + 4", limits));
    }
    {
        Limits limits;
        limits.nesting = 8;
        assert(run_throws("return (((((((((((1)))))))))))", limits));
    }
    {
        Limits limits;
        limits.instructions = 1;
        assert(run_throws("return 1 + 2", limits));
    }

    // Syntax diagnostics carry exact line/column spans.
    try {
        (void)run("local x = 1;\nreturn )");
        assert(false && "syntax error was not raised");
    } catch (const Error& error) {
        const Span where = error.where();
        assert(where.begin.line == 2);
        assert(where.begin.column == 8);
        assert(std::string(error.what()).find("unexpected symbol") != std::string::npos);
    }

    // Runtime call errors start at the call operator and identify the callee.
    try {
        (void)run("return nosuchfunction()");
        assert(false && "runtime error was not raised");
    } catch (const Error& error) {
        assert(error.where().begin.line == 1);
        assert(error.where().begin.column == 22);
        assert(std::string(error.what()).find("(global 'nosuchfunction')") != std::string::npos);
    }
}

void check_state_embedding_and_stdlib() {
    // Isolated state with a registered standard library and direct dispatch.
    State state;
    const std::size_t registered = stdlib::register_library(state);
    assert(registered > 0);
    assert(state.find_function("math.abs") != nullptr);

    const std::vector<Value> args{Value(std::int64_t{-7})};
    const stdlib::ResultList results =
        stdlib::call(state, "math.abs", std::span<const Value>(args.data(), args.size()));
    assert(results.size() == 1);
    assert(as_int(results.front()) == 7);

    // Embedding facade: compile/eval/globals/limits and closed-engine safety.
    Engine engine;
    assert(engine.is_open());
    assert(as_int(engine.eval("return 6 * 7").value) == 42);
    assert(engine.set_global("answer", Value(std::int64_t{42})).ok());
    assert(engine.has_global("answer"));
    assert(as_int(engine.get_global("answer")) == 42);
    engine.close();
    assert(!engine.is_open());
    assert(engine.eval("return 1").status == Status::invalid_argument);
}

void check_tables_and_backends() {
    // Table primitives from the object-free layer.
    Table table;
    table.raw_set_int(1, Value(std::int64_t{10}));
    table.raw_set_int(2, Value(std::int64_t{20}));
    assert(raw_equal(table.raw_get_int(2), Value(std::int64_t{20})));
    assert(table.raw_len() == 2);
    table.raw_set(Value("name"), Value(std::string("ccamr")));
    assert(as_string(table.raw_get(Value("name"))) == "ccamr");

    // The native inventory reports emission; execution needs a matching triple.
    const BackendStatus reference =
        backend_status({Backend::reference_vm, Architecture::amd64, ""});
    assert(reference.available);
    const BackendStatus woven = backend_status({Backend::vmweave, Architecture::aarch64, ""});
    assert(woven.available && woven.readiness == Readiness::prototype && !woven.blockers.empty());
    assert(!backend_status({Backend::native, Architecture::riscv64, ""}).available);

    const std::string report = backend_report();
    assert(report.find("backend=native available=true") != std::string::npos);
}

// Round-2 runtime surface: multi-result native functions, the hidden iterator
// entry points, and the shared string metatable.
void check_round2_native_results_and_iterators() {
    // Every standard-library function that Lua defines as multi-result must
    // deliver its full result list through the native ABI (task-1 fix).
    assert(as_int(run("return select('#', string.find('abc', 'b'))")) == 2);
    assert(as_int(run("return select('#', string.find('abc', '(b)'))")) == 3);
    assert(as_int(run("return (select(2, 'a', 'b', 'c') == 'b') and 1 or 0")) == 1);
    assert(as_int(run("local a, b = table.unpack({7, 8}); return a + b")) == 15);
    assert(as_int(run("local function f(...) return select('#', ...) end;"
                      "return f(1, nil, 3)")) == 3);

    // A leading fixed argument must survive an adjacent open result list.
    assert(as_int(run("local function f() return 1, 2 end;"
                      "return select('#', f())")) == 2);

    // pairs/ipairs/gmatch/utf8.codes are real iterators, not refusals.
    assert(as_int(run("local n = 0; for k, v in pairs({a = 1, b = 2, c = 3}) do"
                      " n = n + v end; return n")) == 6);
    assert(as_int(run("local s = ''; for i, v in ipairs({4, 5, 6}) do"
                      " s = s .. v end; return tonumber(s)")) == 456);
    assert(as_string(run("local t = {}; for w in string.gmatch('one two three', '%a+') do"
                         " t[#t + 1] = w end; return table.concat(t, '|')")) ==
           "one|two|three");
    assert(as_int(run("local n = 0; for _, c in utf8.codes('hé') do n = n + c end;"
                      "return n")) == 104 + 233);
    assert(as_string(run("local t = {};"
                         "for k, v in string.gmatch('a=1,b=2', '(%a+)=(%d+)') do"
                         " t[#t + 1] = k .. v end; return table.concat(t, ',')")) ==
           "a1,b2");

    // Shared string metatable: Lua method syntax and getmetatable("...").
    assert(as_string(run("return ('abc'):upper()")) == "ABC");
    assert(as_string(run("return ('abc'):sub(2)")) == "bc");
    assert(as_string(run("return type(getmetatable('x'))")) == "table");
    assert(as_int(run("return (getmetatable('x').__index == string) and 1 or 0")) == 1);

    // GC controls operate on the executing VM's heap.
    const double heap_kb = std::get<double>(run("return collectgarbage('count')").storage());
    assert(heap_kb >= 0.0);
    assert(as_string(run("return collectgarbage('generational')")) == "generational");
    assert(as_string(run("return collectgarbage('incremental')")) == "generational");
}

// Host policy is one capability record; the same `run()` entry point is
// sandboxed by default and only performs host IO when the caller opts in.
void check_host_policy_through_run() {
    const std::string path = "/tmp/ccamr_integration_host_policy.txt";
    {
        std::ofstream out(path);
        out << "policy\n";
    }

    // Default `run(source)` and default `StateOptions` deny every host facility.
    assert(run_unsupported("return io.open('" + path + "', 'r')"));
    assert(run_unsupported("return os.getenv('PATH')"));
    assert(run_unsupported("return os.time()"));

    // Explicit development policy (still not a sandbox) opens the same doors.
    StateOptions development;
    development.capabilities = stdlib::HostPolicy::development("/tmp").to_capabilities();
    assert(as_string(run("return type(io.open('" + path + "', 'r'))", development)) ==
           "userdata");  // file handles are real userdata since the io-userdata task
    assert(as_string(run("return type(os.getenv('PATH'))", development)) == "string");
    assert(as_int(run("return type(os.time()) == 'number' and 1 or 0", development)) == 1);

    std::remove(path.c_str());
}

// The C ABI header is separate from the C++ umbrella; a C++ consumer must still
// see the frozen transport constants. The link-level fixtures are the CTest
// targets `embed_c` (pure C11) and `embed_two_unit` (two TUs).
void check_c_abi_surface() {
    static_assert(CCAMR_C_ABI_VERSION == 10000, "frozen C ABI version 1.0");
    static_assert(CCAMR_TAG_NIL == 0 && CCAMR_TAG_STRING == 4 && CCAMR_TAG_THREAD == 8,
                  "frozen C value tags");
    static_assert(CCAMR_STATUS_OK == 0 && CCAMR_STATUS_CLOSED == 7,
                  "frozen C status values");
    ccamr_value value{};
    value.tag = CCAMR_TAG_NIL;
    assert(value.tag == CCAMR_TAG_NIL);
    ccamr_options options{};
    assert(options.allow_io == 0 && options.heap_budget == 0);
}

}  // namespace

int main() {
    // Link-time ODR proof: the second TU includes the umbrella independently.
    assert(integration_second_tu() == 0);

    check_language_end_to_end();
    check_gradual_type_gating();
    check_program_pipeline();
    check_limits_and_spans();
    check_state_embedding_and_stdlib();
    check_tables_and_backends();
    check_round2_native_results_and_iterators();
    check_host_policy_through_run();
    check_c_abi_surface();

    std::cout << "integration tests passed\n";
    return 0;
}
