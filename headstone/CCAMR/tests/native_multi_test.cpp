// Multi-result native ABI: a native may return 0..N values and the VM adjusts
// them exactly like a Lua closure's result list (select('#', f()), assignment
// lists, table constructors, parentheses, tail position, `return f()`). The
// legacy single-value `NativeFn` stays usable. Zero-value natives, the spill
// path beyond the inline capacity and error propagation are covered too.
#include "ccamr/vm.hpp"

#include <cstdio>
#include <cstdint>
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

// --- natives under test ----------------------------------------------------
static ValueList triple_multi(State&, std::span<const Value>, Span) {
    return ValueList{Value(std::int64_t(1)), Value(std::int64_t(2)), Value(std::int64_t(3))};
}
static Value triple_single(State&, std::span<const Value>, Span) { return Value(std::int64_t(1)); }

static ValueList six_multi(State&, std::span<const Value>, Span) {
    ValueList out;
    for (std::int64_t i = 1; i <= 6; ++i) out.push_back(Value(i));
    return out;
}
static Value six_single(State&, std::span<const Value>, Span) { return Value(std::int64_t(1)); }

static ValueList nothing_multi(State&, std::span<const Value>, Span) { return ValueList{}; }
static Value nothing_single(State&, std::span<const Value>, Span) { return Value(); }

static ValueList echo_multi(State&, std::span<const Value> args, Span) {
    return ValueList(std::vector<Value>(args.begin(), args.end()));
}
static Value echo_single(State&, std::span<const Value> args, Span) {
    return args.empty() ? Value() : args[0];
}

static ValueList boom_multi(State&, std::span<const Value>, Span where) {
    throw Error(where, "boom from a multi native");
}
static Value boom_single(State&, std::span<const Value>, Span where) {
    throw Error(where, "boom from a single native");
}

// --- helpers ---------------------------------------------------------------
static void setup(State& state) {
    state.register_function("triple", &triple_single);
    state.register_multi_function("triple", &triple_multi);
    state.register_function("six", &six_single);
    state.register_multi_function("six", &six_multi);
    state.register_function("nothing", &nothing_single);
    state.register_multi_function("nothing", &nothing_multi);
    state.register_function("echo", &echo_single);
    state.register_multi_function("echo", &echo_multi);
    state.register_function("boom", &boom_single);
    state.register_multi_function("boom", &boom_multi);
}

static Value run_in(State& state, const char* source) {
    const Program program = compile(source, state.limits());
    return state_execute(state, program);
}

static std::string show(Value value) {
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}

static std::string text_of(State& state, const char* source) {
    try {
        return show(run_in(state, source));
    } catch (const std::exception& error) {
        return std::string("<error: ") + error.what() + ">";
    }
}

static std::string error_of(State& state, const char* source) {
    try {
        run_in(state, source);
    } catch (const Error& error) {
        return error.what();
    } catch (const std::exception& error) {
        return error.what();
    }
    return "<no error>";
}

int main() {
    State state;
    setup(state);

    // --- full result lists ------------------------------------------------
    check(text_of(state, "return select('#', triple())") == "3", "triple returns 3 values");
    check(text_of(state, "local a,b,c = triple() return a*100 + b*10 + c") == "123",
          "assignment list takes every value");
    check(text_of(state, "local t = {triple()} return #t") == "3",
          "table constructor final field expands");
    check(text_of(state, "local t = {triple(), 9} return #t") == "2",
          "non-final call is adjusted to one value");
    check(text_of(state, "return (triple())") == "1", "parentheses truncate to one value");
    check(text_of(state, "return triple()") == "1", "return keeps the whole list (run sees 1)");
    check(text_of(state, "local a,b,c,d = triple() return d == nil") == "true",
          "missing results are padded with nil");
    check(text_of(state, "local function g() return triple() end return select('#', g())") == "3",
          "Lua closure tail-calling a native keeps the list");
    check(text_of(state, "local a,b = select(2, triple()) return a*10 + b") == "23",
          "select forwards the tail of a native result list");
    check(text_of(state, "return select('#', six())") == "6", "six values survive the spill path");
    check(text_of(state, "local t = {six()} return #t") == "6", "spilled values fill a constructor");
    check(text_of(state, "return select('#', echo(1,2,3,4,5,6))") == "6",
          "open argument list into an open result list");
    check(text_of(state, "local t = {1, string.find('abc','b')} return #t") == "3",
          "stdlib native expands in a constructor");

    // --- zero-value natives ----------------------------------------------
    check(text_of(state, "return select('#', nothing())") == "0", "zero-value native counts 0");
    check(text_of(state, "local t = {nothing()} return #t") == "0",
          "zero-value native adds nothing to a constructor");
    check(text_of(state, "local a = nothing() return a == nil") == "true",
          "zero results read back as nil");
    check(text_of(state, "local t = {nothing(), 1} return t[2]") == "1",
          "zero results before a final value");
    check(text_of(state, "local t = {nothing(), 1} return t[1] == nil") == "true",
          "a non-final zero-result call contributes one nil");

    // --- standard library natives become multi-result in the VM ----------
    check(text_of(state, "return select('#', string.find('abc','b'))") == "2",
          "string.find returns start and end");
    check(text_of(state, "local a,b,c = string.find('abc','(b)') return c") == "b",
          "string.find capture reaches a local");
    check(text_of(state, "local a,b = math.modf(3.5) return b") == "0.5",
          "math.modf second result");
    check(text_of(state, "return select('#', table.unpack({1,2,3}))") == "3",
          "table.unpack result list");

    // --- error propagation ------------------------------------------------
    check(error_of(state, "boom()").find("boom from a multi native") != std::string::npos,
          "multi native error propagates as a Lua error");
    check(text_of(state, "return 2 + 2") == "4", "state stays usable after a native error");

    // --- the legacy single-value ABI still works --------------------------
    const NativeFn* single = state.find_function("triple");
    check(single != nullptr, "single-value adapter is registered");
    if (single != nullptr) {
        ProtectedResult result = run_protected(state, *single, nullptr, 0, Span{});
        check(result.ok, "run_protected accepts the single-value entry point");
        check(show(result.value) == "1", "single-value adapter returns the first result");
    }
    const NativeMultiFn* multi = state.find_multi_function("triple");
    check(multi != nullptr, "multi-value entry point is registered");
    if (multi != nullptr) {
        const ValueList values = (*multi)(state, std::span<const Value>(), Span{});
        check(values.size() == 3, "multi entry point returns the whole list");
        check(values[2].as_integer() != nullptr && *values[2].as_integer() == 3,
              "multi entry point keeps order");
    }

    // A native that is only registered as multi is not callable without the
    // VM-facing globals entry, which is exactly the documented adapter split.
    check(text_of(state, "return type(boom)") == "function", "native is a function value");
    check(text_of(state, "return type(triple)") == "function", "multi native is a function value");

    if (failures != 0) {
        std::fprintf(stderr, "native_multi tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("native_multi tests passed\n");
    return 0;
}
