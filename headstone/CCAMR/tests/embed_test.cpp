#if defined(CCAMR_EMBED_C_SHIM)

/* C ABI shim mode: this is the single C++ translation unit that defines
 * `CCAMR_C_IMPLEMENTATION` for tests/embed_c_test.c (compiled as C11). It
 * links the real VM seam, so the C test executes genuine Lua programs. It
 * contains no test code and no `main`.
 *
 *   cc -std=c11 -Iinclude -c tests/embed_c_test.c -o /tmp/embed_c_test_c.o
 *   g++ -std=c++17 -Iinclude -DCCAMR_EMBED_C_SHIM -c tests/embed_test.cpp -o /tmp/embed_c_test_shim.o
 *   g++ /tmp/embed_c_test_c.o /tmp/embed_c_test_shim.o -o /tmp/embed_c_test
 */
#define CCAMR_C_IMPLEMENTATION
#include "ccamr/vm.hpp"
#include "ccamr/ccamr_c.h"

#elif defined(CCAMR_EMBED_UNIT_B)

/* Second translation unit of the ODR/C ABI test: compiles the shared helpers
 * and the embedding headers again against the real VM, and proves that inline
 * definitions and per-state behaviour agree across units. */
#include "embed_helpers.hpp"
#include "ccamr/vm.hpp"

#else

/// Embedding tests (real headers, real VM, no stand-in seams).
///
/// Default single-translation-unit build:
///   g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror
///       tests/embed_test.cpp -o /tmp/embed_test && /tmp/embed_test
/// This TU also defines `CCAMR_C_IMPLEMENTATION`, so the C ABI wrappers are
/// exercised against the real VM in the same binary.
///
/// Two-translation-unit build (ODR + cross-unit agreement):
///   g++ -std=c++17 -Iinclude -DCCAMR_EMBED_TWO_UNIT -c tests/embed_test.cpp -o /tmp/embed_a.o
///   g++ -std=c++17 -Iinclude -DCCAMR_EMBED_UNIT_B -c tests/embed_test.cpp -o /tmp/embed_b.o
///   g++ /tmp/embed_a.o /tmp/embed_b.o -o /tmp/embed_test2 && /tmp/embed_test2
///
/// The C11 ABI test (tests/embed_c_test.c) links against this file compiled
/// with -DCCAMR_EMBED_C_SHIM; see docs/embedding.md and cmake/embed_abi.cmake.
#include "embed_helpers.hpp"
#include "ccamr/vm.hpp"

/* `ccamr_c.h` was already included (declarations only) by embed_helpers.hpp.
 * Defining the implementation macro and including it again pulls in the single
 * implementation block, which lives outside the header guard. */
#define CCAMR_C_IMPLEMENTATION
#include "ccamr/ccamr_c.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#endif

#if !defined(CCAMR_EMBED_C_SHIM)

namespace embed_test {

#ifndef CCAMR_EMBED_UNIT_B

namespace {

ccamr::Span make_span(std::size_t offset, std::size_t line, std::size_t column) {
    ccamr::Span span{};
    span.begin.offset = offset;
    span.begin.line = line;
    span.begin.column = column;
    span.end = span.begin;
    return span;
}

void check_isolation() {
    ccamr::Engine first;
    ccamr::Engine second;
    ccamr::StateOptions options{};
    options.limits.stack = 16;
    options.heap_budget = 8192;
    require(first.set_limits(options.limits).ok(), "set_limits on first engine");
    require(first.set_heap_budget(options.heap_budget).ok(), "set_heap_budget on first engine");
    require(first.set_global("answer", ccamr::Value(std::int64_t(42))).ok(), "set_global on first engine");
    require(first.register_function("embed_test.sum", &native_sum).ok(), "register_function on first engine");
    require(second.register_function("embed_test.sum", &native_sum).ok(),
            "the same name registers independently in a second engine");
    require(!first.register_function("embed_test.sum", &native_sum).ok(),
            "duplicate registration in one engine is rejected");

    require(first.has_global("answer"), "first engine owns its global");
    require(!second.has_global("answer"), "second engine does not see the first's global");
    require(second.get_global("answer").type() == std::string_view("nil"), "second global is nil");
    require(first.state()->registry_size() == 0, "registry values are separate from libraries");
    require(first.find_function("embed_test.sum") != nullptr, "first engine resolves its native function");
    require(second.find_function("embed_test.sum") != nullptr, "second engine resolves its own copy");
    require(first.find_function("embed_test.absent") == nullptr, "unknown names resolve to null");
    require(first.limits().stack == 16 && second.limits().stack == ccamr::Limits{}.stack,
            "limits are per engine");
    require(second.heap_budget() != first.heap_budget(), "heap budget is per engine");

    require(first.set_limits(ccamr::Limits{}).ok(), "restore first limits");
    require(second.limits().stack != 16, "changing first limits leaves second untouched");
    require(state_fingerprint(*first.state()) != state_fingerprint(*second.state()), "state fingerprints differ");
}

void check_limits() {
    ccamr::Engine tight(tight_options());
    ccamr::Engine roomy;
    ccamr::Program program;

    ccamr::EmbedResult tight_result = tight.compile("return 1", program);
    require(!tight_result.ok(), "instruction limit rejects a two-instruction program");
    require(tight_result.status == ccamr::Status::limit_exceeded, "limit status is limit_exceeded");
    require(tight_result.status_text() == std::string_view("limit_exceeded"), "limit status text");

    ccamr::Program roomy_program;
    require(roomy.compile("return 1", roomy_program).ok(), "default limits accept the same program");
    require(!roomy_program.functions.empty() &&
                !roomy_program.functions[roomy_program.main].code.empty(),
            "compiled program has code");

    ccamr::Engine tiny_budget(tight_options());
    require(tiny_budget.set_heap_budget(64).ok(), "set tiny heap budget");
    std::string long_name(60, 'g');
    ccamr::EmbedResult budgeted = tiny_budget.set_global(long_name, ccamr::Value(true));
    require(!budgeted.ok(), "heap budget rejects a large global entry");
    require(budgeted.status == ccamr::Status::limit_exceeded, "heap budget reports limit_exceeded");

    ccamr::Engine byte_limited(tight_options());
    ccamr::EmbedResult too_long = byte_limited.compile(std::string(100, 'a'), program);
    require(too_long.status == ccamr::Status::limit_exceeded, "source byte limit enforced");
    require(too_long.message.find("byte limit") != std::string::npos, "byte limit message");
}

void check_globals_and_accounting() {
    ccamr::Engine engine;
    const std::size_t baseline = engine.allocation_stats().bytes_in_use;
    require(engine.set_global("alpha", ccamr::Value(std::int64_t(1))).ok(), "set alpha");
    require(engine.set_global("beta", ccamr::Value(std::string("two"))).ok(), "set beta");
    require(engine.has_global("alpha") && engine.has_global("beta"), "both globals present");
    require(engine.allocation_stats().bytes_in_use > baseline, "globals are accounted");
    require(engine.get_global("alpha").type() == std::string_view("number"), "alpha is a number");
    require(!engine.set_global("", ccamr::Value()).ok(), "empty global name rejected");
    require(engine.clear_global("alpha").ok(), "clear alpha");
    require(!engine.has_global("alpha"), "alpha removed");
    require(engine.clear_global("beta").ok(), "clear beta");
    require(engine.allocation_stats().bytes_in_use == baseline, "accounting returns to baseline");

    require(engine.set_global("gamma", ccamr::Value(std::int64_t(3))).ok(), "set gamma");
    engine.close();
    require(!engine.is_open(), "engine closed");
    engine.close();
    require(engine.set_global("delta", ccamr::Value()).status == ccamr::Status::invalid_argument,
            "closed engine rejects writes");
    require(engine.get_global("gamma").type() == std::string_view("nil"), "closed engine reads nil");
}

void check_protected_calls() {
    ccamr::Engine engine;
    const ccamr::Span where = make_span(9, 3, 7);

    std::vector<ccamr::Value> args{ccamr::Value(std::int64_t(20)), ccamr::Value(std::int64_t(22))};
    ccamr::EmbedResult sum = ccamr::call(*engine.state(), &native_sum, args.data(), args.size(), where);
    require(sum.ok(), "native_sum succeeds");
    const auto* total = std::get_if<std::int64_t>(&sum.value.storage());
    require(total != nullptr && *total == 42, "native_sum returns 42");
    require(engine.state()->call_depth() == 0, "call depth unwinds");

    ccamr::EmbedResult boom = ccamr::call(*engine.state(), &native_boom, nullptr, 0, where);
    require(!boom.ok(), "native_boom is trapped");
    require(boom.status == ccamr::Status::unsupported, "boom status preserved");
    require(boom.message.find("native_boom") != std::string::npos, "boom message preserved");
    require(boom.span.begin.line == 3 && boom.span.begin.column == 7, "boom span preserved");
    require(engine.state()->has_error(), "state records the failure");
    require(engine.state()->error_span().begin.offset == 9, "state error span recorded");
    require(engine.state()->call_depth() == 0, "call depth unwinds after failure");
    engine.state()->clear_error();
    require(!engine.state()->has_error(), "error slot cleared");

    ccamr::Value bad(std::string("not a number"));
    ccamr::EmbedResult wrong = ccamr::call(*engine.state(), &native_sum, &bad, 1, where);
    require(!wrong.ok() && wrong.status == ccamr::Status::runtime_error, "type error is runtime_error");

    ccamr::Engine shallow(tight_options());
    ccamr::EmbedResult recursive = ccamr::call(*shallow.state(), &native_recurse, nullptr, 0, where);
    require(recursive.ok(), "recursive call unwinds instead of overflowing the C++ stack");
    require(shallow.state()->call_depth() == 0, "recursion guard restores call depth");
    require(shallow.state()->has_error(), "recursion limit recorded");
    require(shallow.state()->last_error_kind() == ccamr::ErrorKind::limit, "recursion limit kind");
}

void check_error_spans() {
    ccamr::Engine engine;
    ccamr::Program program;
    ccamr::EmbedResult failure = engine.compile("local x = 1;\nlocal", program);
    require(!failure.ok(), "malformed source fails");
    require(failure.status == ccamr::Status::compile_error, "frontend failure is compile_error");
    require(failure.span.begin.line == 2, "error span points at line 2");
    require(failure.span.begin.offset == 18, "error span offset is exact");
    require(engine.error_message() == failure.message, "engine keeps the last message");
    require(engine.last_status() == ccamr::Status::compile_error, "engine keeps the last status");

    ccamr::EmbedResult ok = engine.compile("return 1", program);
    require(ok.ok(), "valid source compiles");
    require(engine.last_status() == ccamr::Status::ok, "status resets on success");
    require(engine.error_span().begin.line == 1, "successful compile leaves a neutral span");
}

void check_c_header_surface() {
    // Compile-time surface checks: these do not odr-use the wrappers, so this
    // translation unit links without the C ABI implementation TU (the wrappers
    // forward to `ccamr_detail_*`, which forwards to the VM seam).
    static_assert(std::is_same<decltype(&ccamr_open),
                               ccamr_status (*)(const ccamr_options*, ccamr_state**)>::value,
                  "ccamr_open has the documented C signature");
    static_assert(std::is_same<decltype(&ccamr_execute),
                               ccamr_status (*)(ccamr_state*, const char*, size_t)>::value,
                  "ccamr_execute has the documented C signature");
    static_assert(std::is_same<decltype(&ccamr_execute_string),
                               ccamr_status (*)(ccamr_state*, const char*)>::value,
                  "ccamr_execute_string has the documented C signature");
    static_assert(std::is_same<decltype(&ccamr_close), ccamr_status (*)(ccamr_state*)>::value,
                  "ccamr_close has the documented C signature");
    static_assert(std::is_same<decltype(&ccamr_error),
                               const char* (*)(const ccamr_state*, size_t*, size_t*)>::value,
                  "ccamr_error has the documented C signature");
    static_assert(std::is_same<decltype(&ccamr_options_default), ccamr_status (*)(ccamr_options*)>::value,
                  "ccamr_options_default has the documented C signature");
    static_assert(CCAMR_STATUS_OK == 0, "ok is zero");
    static_assert(CCAMR_STATUS_LIMIT_EXCEEDED != CCAMR_STATUS_RUNTIME_ERROR, "statuses are distinct");
    require(std::string_view(ccamr_status_name(CCAMR_STATUS_OK)) == "ok", "C status name ok");
    require(std::string_view(ccamr_status_name(CCAMR_STATUS_LIMIT_EXCEEDED)) == "limit_exceeded",
            "C status name limit_exceeded");
    require(std::string_view(ccamr_status_name(CCAMR_STATUS_OUT_OF_MEMORY)) == "out_of_memory",
            "C status name out_of_memory");
    require(std::string_view(ccamr_status_name(CCAMR_STATUS_CLOSED)) == "closed", "C status name closed");
}

void check_c_abi_behaviour() {
    ccamr_options options;
    require(ccamr_options_default(&options) == CCAMR_STATUS_OK, "C defaults");
    require(options.instructions > 0 && options.allow_io == 0, "C defaults are bounded and closed");
    require(ccamr_options_default(nullptr) == CCAMR_STATUS_INVALID_ARGUMENT, "C defaults reject null");

    ccamr_state* first = nullptr;
    ccamr_state* second = nullptr;
    require(ccamr_open(&options, &first) == CCAMR_STATUS_OK && first != nullptr, "C open");
    require(ccamr_open(nullptr, &second) == CCAMR_STATUS_OK && second != nullptr, "C open with defaults");
    require(ccamr_open(&options, nullptr) == CCAMR_STATUS_INVALID_ARGUMENT, "C open rejects null out");

    require(ccamr_execute_string(first, "return 1") == CCAMR_STATUS_OK, "C execute a valid program");
    size_t line = 0, column = 0;
    require(ccamr_error(first, &line, &column) == nullptr, "no error after success");

    require(ccamr_execute_string(first, "local") == CCAMR_STATUS_COMPILE_ERROR, "C compile failure status");
    const char* message = ccamr_error(first, &line, &column);
    require(message != nullptr && std::string_view(message).find("expected") != std::string_view::npos,
            "C error message");
    require(line == 1 && column == 6, "C error line/column");
    require(ccamr_error(second, nullptr, nullptr) == nullptr, "second state has no error");

    require(ccamr_execute(nullptr, "return 1", 8) == CCAMR_STATUS_INVALID_ARGUMENT, "C execute rejects null state");
    require(ccamr_execute_string(first, "return @") == CCAMR_STATUS_COMPILE_ERROR, "C lexer failure status");
    require(ccamr_close(first) == CCAMR_STATUS_OK, "C close");
    require(ccamr_close(second) == CCAMR_STATUS_OK, "C close second");
    require(ccamr_close(nullptr) == CCAMR_STATUS_INVALID_ARGUMENT, "C close rejects null");

    ccamr_options small;
    require(ccamr_options_default(&small) == CCAMR_STATUS_OK, "C defaults for limits");
    small.instructions = 1;
    ccamr_state* limited = nullptr;
    require(ccamr_open(&small, &limited) == CCAMR_STATUS_OK && limited != nullptr, "C open limited");
    require(ccamr_execute_string(limited, "return 1") == CCAMR_STATUS_LIMIT_EXCEEDED, "C limit status");
    require(ccamr_error(limited, nullptr, nullptr) != nullptr, "C limit error message");
    require(ccamr_close(limited) == CCAMR_STATUS_OK, "C close limited");
}


/* ---- C ABI callbacks used by the registration and transport checks ---- */

/// Adds its integer arguments and returns two results: the total and the
/// argument count. Exercises the tagged transport and multi-result delivery.
extern "C" ccamr_status c_sum(ccamr_state*, void* userdata, const ccamr_value* args, size_t argc,
                              ccamr_value* results, size_t capacity, size_t* count) {
    if (userdata == nullptr || results == nullptr || capacity < 2 || count == nullptr)
        return CCAMR_STATUS_INVALID_ARGUMENT;
    std::int64_t total = 0;
    for (size_t i = 0; i < argc; ++i) {
        std::int64_t value = 0;
        if (ccamr_value_to_integer(&args[i], &value) != CCAMR_STATUS_OK) return CCAMR_STATUS_RUNTIME_ERROR;
        total = ccamr::wrap_add(total, value);
    }
    results[0] = ccamr_value_integer(total);
    results[1] = ccamr_value_integer(static_cast<std::int64_t>(argc));
    *count = 2;
    return CCAMR_STATUS_OK;
}

/// Fails with a recorded message, proving the error path does not leak an
/// exception across the ABI.
extern "C" ccamr_status c_fail(ccamr_state* state, void*, const ccamr_value*, size_t, ccamr_value*,
                               size_t, size_t* count) {
    if (count != nullptr) *count = 0;
    (void)ccamr_report_error(state, CCAMR_STATUS_RUNTIME_ERROR, "c_fail: deliberate failure");
    return CCAMR_STATUS_RUNTIME_ERROR;
}

/// Reports the tag it received. Object handles are valid for the duration of
/// the call, so this is where a table argument can legitimately be observed.
extern "C" ccamr_status c_probe(ccamr_state*, void*, const ccamr_value* args, size_t argc,
                                ccamr_value* results, size_t capacity, size_t* count) {
    if (results == nullptr || capacity < 1 || count == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
    const int table_with_handle =
        argc > 0 && args[0].tag == CCAMR_TAG_TABLE && args[0].as.object.handle != nullptr;
    results[0] = ccamr_value_boolean(table_with_handle);
    *count = 1;
    return CCAMR_STATUS_OK;
}

/// Throws a C++ exception from inside the C callback. The protected-call seam
/// inside the C implementation must convert it into a status: no exception may
/// cross `extern "C"`.
extern "C" ccamr_status c_throw(ccamr_state*, void*, const ccamr_value*, size_t, ccamr_value*, size_t,
                                size_t* count) {
    if (count != nullptr) *count = 0;
    throw std::runtime_error("c_throw: C++ exception from a C callback");
}

void check_c_registration_and_errors() {
    ccamr_options options;
    require(ccamr_options_default(&options) == CCAMR_STATUS_OK, "registration options");
    ccamr_state* state = nullptr;
    require(ccamr_open(&options, &state) == CCAMR_STATUS_OK && state != nullptr, "registration open");

    int userdata = 7;
    require(ccamr_register_function(state, "c_sum", &c_sum, &userdata) == CCAMR_STATUS_OK, "register c_sum");
    require(ccamr_register_function(state, "c_sum", &c_sum, &userdata) == CCAMR_STATUS_INVALID_ARGUMENT,
            "duplicate registration is rejected");
    require(ccamr_register_function(nullptr, "x", &c_sum, nullptr) == CCAMR_STATUS_INVALID_ARGUMENT,
            "registration needs a state");
    require(ccamr_register_function(state, "", &c_sum, nullptr) == CCAMR_STATUS_INVALID_ARGUMENT,
            "registration needs a name");
    require(ccamr_register_function(state, "y", nullptr, nullptr) == CCAMR_STATUS_INVALID_ARGUMENT,
            "registration needs a callback");

    ccamr_value args[2] = {ccamr_value_integer(20), ccamr_value_integer(22)};
    ccamr_value results[4];
    size_t count = 0;
    require(ccamr_call(state, "c_sum", args, 2, results, 4, &count) == CCAMR_STATUS_OK, "call c_sum");
    require(count == 2, "c_sum returns two results");
    require(results[0].tag == CCAMR_TAG_INTEGER && results[0].as.integer == 42, "c_sum total");
    require(results[1].tag == CCAMR_TAG_INTEGER && results[1].as.integer == 2, "c_sum argument count");

    // Truncation is explicit: one slot in, one result out, count updated.
    require(ccamr_call(state, "c_sum", args, 2, results, 1, &count) == CCAMR_STATUS_OK &&
                count == 1,
            "result capacity truncates explicitly");

    // The same function is visible to Lua code as a global native.
    require(ccamr_execute_string(state, "return c_sum(1, 2)") == CCAMR_STATUS_OK, "Lua calls the C function");
    ccamr_value value;
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_INTEGER &&
                value.as.integer == 3,
            "Lua sees the C function's first result");

    // A table argument is observable as a non-null opaque handle *during* the
    // call; the handle is not dereferenced by the ABI.
    require(ccamr_register_function(state, "c_probe", &c_probe, nullptr) == CCAMR_STATUS_OK,
            "register c_probe");
    require(ccamr_execute_string(state, "return c_probe({})") == CCAMR_STATUS_OK,
            "Lua passes a table to the C callback");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_BOOLEAN &&
                value.as.boolean == 1,
            "table argument arrives as a tagged handle");
    require(ccamr_call(state, "c_probe", args, 1, results, 1, &count) == CCAMR_STATUS_OK &&
                results[0].as.boolean == 0,
            "an integer argument is not a table handle");

    require(ccamr_call(state, "does_not_exist", nullptr, 0, nullptr, 0, &count) ==
                CCAMR_STATUS_INVALID_ARGUMENT,
            "unknown name is invalid_argument");
    require(ccamr_call(nullptr, "c_sum", nullptr, 0, nullptr, 0, &count) == CCAMR_STATUS_INVALID_ARGUMENT,
            "call needs a state");

    // Error path 1: the callback reports a failure with a message.
    require(ccamr_register_function(state, "c_fail", &c_fail, nullptr) == CCAMR_STATUS_OK, "register c_fail");
    require(ccamr_call(state, "c_fail", nullptr, 0, nullptr, 0, &count) == CCAMR_STATUS_RUNTIME_ERROR,
            "callback failure maps to runtime_error");
    const char* message = ccamr_error(state, nullptr, nullptr);
    require(message != nullptr && std::string_view(message) == "c_fail: deliberate failure",
            "callback error message survives the ABI");

    // Error path 2: a C++ exception inside the callback becomes a status.
    require(ccamr_register_function(state, "c_throw", &c_throw, nullptr) == CCAMR_STATUS_OK, "register c_throw");
    require(ccamr_call(state, "c_throw", nullptr, 0, nullptr, 0, &count) == CCAMR_STATUS_RUNTIME_ERROR,
            "C++ exception is converted, not propagated");
    message = ccamr_error(state, nullptr, nullptr);
    require(message != nullptr && std::string_view(message).find("c_throw") != std::string_view::npos,
            "converted exception keeps its message");

    // Error path 3: a genuine Lua runtime error, and a compile error.
    require(ccamr_execute_string(state, "local t = nil; return t.field") == CCAMR_STATUS_RUNTIME_ERROR,
            "Lua runtime error status");
    require(ccamr_execute_string(state, "local") == CCAMR_STATUS_COMPILE_ERROR, "Lua compile error status");
    size_t line = 0, column = 0;
    require(ccamr_error(state, &line, &column) != nullptr && line == 1 && column == 6,
            "compile error position crosses the ABI");

    require(ccamr_close(state) == CCAMR_STATUS_OK, "registration close");
}

void check_value_transport() {
    ccamr_options options;
    require(ccamr_options_default(&options) == CCAMR_STATUS_OK, "transport options");
    ccamr_state* state = nullptr;
    require(ccamr_open(&options, &state) == CCAMR_STATUS_OK && state != nullptr, "transport open");
    require(ccamr_abi_version() == CCAMR_C_ABI_VERSION, "runtime ABI version equals the header version");

    ccamr_value value = ccamr_value_nil();
    // integer
    require(ccamr_execute_string(state, "return 41 + 1") == CCAMR_STATUS_OK, "execute integer");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK, "result of integer program");
    require(value.tag == CCAMR_TAG_INTEGER && value.as.integer == 42, "integer transport");
    std::int64_t integer = 0;
    double number = 0.0;
    require(ccamr_value_to_integer(&value, &integer) == CCAMR_STATUS_OK && integer == 42, "to_integer");
    require(ccamr_value_to_number(&value, &number) == CCAMR_STATUS_OK && number == 42.0,
            "integer widens to number exactly");

    // number
    require(ccamr_execute_string(state, "return 1.5") == CCAMR_STATUS_OK, "execute number");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_NUMBER &&
                value.as.number == 1.5,
            "number transport");
    require(ccamr_value_to_integer(&value, &integer) == CCAMR_STATUS_INVALID_ARGUMENT,
            "non-integral number does not convert to an integer");

    // boolean / nil
    require(ccamr_execute_string(state, "return true") == CCAMR_STATUS_OK, "execute boolean");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_BOOLEAN &&
                value.as.boolean == 1,
            "boolean transport");
    require(ccamr_execute_string(state, "return nil") == CCAMR_STATUS_OK, "execute nil");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_NIL, "nil transport");
    int truth = -1;
    require(ccamr_value_to_boolean(&value, &truth) == CCAMR_STATUS_OK && truth == 0, "nil is falsy");
    const ccamr_value zero = ccamr_value_integer(0);
    require(ccamr_value_to_boolean(&zero, &truth) == CCAMR_STATUS_OK && truth == 1,
            "zero is truthy in Lua");

    // string: borrowed until the next call on the state
    require(ccamr_execute_string(state, "return 'hello'") == CCAMR_STATUS_OK, "execute string");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK, "result of string program");
    size_t size = 0;
    const char* bytes = ccamr_value_string_bytes(&value, &size);
    require(value.tag == CCAMR_TAG_STRING && bytes != nullptr && size == 5 &&
                std::string_view(bytes, size) == "hello",
            "string transport");
    require(std::string_view(ccamr_tag_name(value.tag)) == "string", "tag name");
    const ccamr_value integer_one = ccamr_value_integer(1);
    require(ccamr_value_string_bytes(&integer_one, &size) == nullptr && size == 0,
            "non-strings expose no bytes");

    // globals round-trip through the transport
    const ccamr_value hook = ccamr_value_string("abc", 3);
    require(ccamr_global_set(state, "hook", &hook) == CCAMR_STATUS_OK, "global_set string");
    require(ccamr_global_get(state, "hook", &value) == CCAMR_STATUS_OK, "global_get string status");
    const char* global_bytes = ccamr_value_string_bytes(&value, &size);
    require(value.tag == CCAMR_TAG_STRING && global_bytes != nullptr && size == 3 &&
                std::string_view(global_bytes, size) == "abc",
            "global_get string");
    require(ccamr_global_set(state, "answer", &integer_one) == CCAMR_STATUS_OK, "global_set integer");
    require(ccamr_global_get(state, "answer", &value) == CCAMR_STATUS_OK && value.as.integer == 1,
            "global_get integer");

    // two results: the C transport carries the first one, documented as such
    require(ccamr_execute_string(state, "return 1, 2") == CCAMR_STATUS_OK, "execute multiple results");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_INTEGER &&
                value.as.integer == 1,
            "single-value transport carries the first result");

    // Object identities live in the per-execution VM heap, so a result captured
    // after execution decays to nil instead of handing out a dangling handle.
    require(ccamr_execute_string(state, "return {}") == CCAMR_STATUS_OK, "execute table constructor");
    require(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_NIL,
            "object results decay to nil once the machine heap is gone");

    require(ccamr_result(state, nullptr) == CCAMR_STATUS_INVALID_ARGUMENT, "result needs storage");
    require(ccamr_value_to_integer(nullptr, &integer) == CCAMR_STATUS_INVALID_ARGUMENT, "to_integer validates");
    require(ccamr_close(state) == CCAMR_STATUS_OK, "transport close");
}

}  // namespace

int unit_a() {
    check_isolation();
    check_limits();
    check_globals_and_accounting();
    check_protected_calls();
    check_error_spans();
    check_c_header_surface();
    check_c_abi_behaviour();
    check_c_registration_and_errors();
    check_value_transport();

    ccamr::Engine engine;
    ccamr::EmbedResult valid = engine.eval("return 1");
    require(valid.ok(), "eval through the frozen state_execute seam");
    const auto* value = std::get_if<std::int64_t>(&valid.value.storage());
    require(value != nullptr && *value == 1, "eval returns the seam's value");

    ccamr::EmbedResult compiled = engine.eval("local");
    require(!compiled.ok() && compiled.status == ccamr::Status::compile_error, "eval reports compile errors");
    require(compiled.span.begin.column == 6, "eval keeps the compile span");

    ccamr::Program program;
    require(engine.compile("return 2", program).ok(), "engine.compile");
    ccamr::EmbedResult executed = engine.execute(program);
    require(executed.ok(), "engine.execute through the seam");
    const auto* two = std::get_if<std::int64_t>(&executed.value.storage());
    require(two != nullptr && *two == 2, "execute returns the last constant");

    ccamr::EmbedResult provided = engine.execute_with(program, [](const ccamr::Program& p) {
        return ccamr::Value(std::int64_t(static_cast<std::int64_t>(p.functions.size())));
    });
    require(provided.ok(), "execute_with a caller executor");
    const auto* size = std::get_if<std::int64_t>(&provided.value.storage());
    require(size != nullptr && *size > 0, "execute_with executor result");

    ccamr::Engine tight(tight_options());
    ccamr::Program too_big;
    too_big.functions.resize(8);
    for (ccamr::Prototype& prototype : too_big.functions) prototype.constants.resize(4);
    ccamr::EmbedResult rejected = tight.execute_with(too_big, [](const ccamr::Program&) {
        return ccamr::Value(std::int64_t(0));
    });
    require(rejected.status == ccamr::Status::limit_exceeded, "static program limit checked before execution");
    return 0;
}

#endif  // !CCAMR_EMBED_UNIT_B

#ifdef CCAMR_EMBED_UNIT_B
int unit_b() {
    ccamr::Engine local;
    require(local.set_global("answer", ccamr::Value(std::int64_t(42))).ok(), "unit B sets its own global");
    require(local.register_function("embed_test.sum", &native_sum).ok(), "unit B registers the shared function");

    ccamr::Engine twin;
    require(twin.set_global("answer", ccamr::Value(std::int64_t(42))).ok(), "unit B twin global");
    require(twin.register_function("embed_test.sum", &native_sum).ok(), "unit B twin function");
    require(state_fingerprint(*local.state()) == state_fingerprint(*twin.state()),
            "identical configurations fingerprint identically");

    ccamr::Engine other;
    require(state_fingerprint(*other.state()) != state_fingerprint(*local.state()), "empty state differs");

    std::vector<ccamr::Value> args{ccamr::Value(std::int64_t(1)), ccamr::Value(std::int64_t(2))};
    ccamr::EmbedResult sum = ccamr::call(*local.state(), &native_sum, args.data(), args.size(), ccamr::Span{});
    const auto* total = std::get_if<std::int64_t>(&sum.value.storage());
    require(sum.ok() && total != nullptr && *total == 3, "unit B protects calls");

    ccamr::Program program;
    require(local.compile("return 1", program).ok(), "unit B compiles");

    ccamr_options options;
    require(ccamr_options_default(&options) == CCAMR_STATUS_OK, "unit B calls C wrappers");
    require(std::string_view(ccamr_status_name(CCAMR_STATUS_CLOSED)) == "closed", "unit B C status names");
    return 0;
}

const void* unit_b_probe() {
    return probe_address();
}
#endif  // CCAMR_EMBED_UNIT_B

}  // namespace embed_test

#ifndef CCAMR_EMBED_UNIT_B
int main() {
    embed_test::unit_a();
#ifdef CCAMR_EMBED_TWO_UNIT
    embed_test::unit_b();
    embed_test::require(embed_test::probe_address() == embed_test::unit_b_probe(),
                        "inline probe has one address across translation units");
#endif
    std::printf("embed tests passed\n");
    return 0;
}
#endif

#endif  /* !CCAMR_EMBED_C_SHIM */
