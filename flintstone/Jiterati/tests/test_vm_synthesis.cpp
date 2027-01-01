#include "Jiterati-VM.hpp"

#include <sol/sol.hpp>

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL: %s at line %d\n", #cond, __LINE__); \
        std::exit(1); \
    } \
} while (0)

using jiterati::vm::synthesize_lua;
using jiterati::vm::Word;

template <typename Error, typename Run>
void expect_error(Run run, std::string_view message) {
    try {
        run();
    } catch (const Error& error) {
        if (std::string_view(error.what()).find(message) != std::string_view::npos) return;
        std::fprintf(stderr, "Unexpected error: %s\n", error.what());
        std::exit(1);
    }
    std::fprintf(stderr, "Expected error containing: %.*s\n",
                 static_cast<int>(message.size()), message.data());
    std::exit(1);
}

void reject(std::string_view body, std::string_view message) {
    expect_error<std::invalid_argument>([&] {
        synthesize_lua("return {version=1, name='test', " + std::string(body) + "}");
    }, message);
}

void test_validation() {
    reject("opcodes = {['1'] = {'ret'}}", "opcodes key");
    reject("opcodes = {[256] = {'ret'}}", "expected 0 to 255");
    reject("opcodes = {{}}", "expected 1 to 64 primitives");
    reject("opcodes = {{'made_up'}}", "unknown primitive");
    reject("opcodes = {{'load', 'push'}}", "incompatible operand kinds");
    reject("opcodes = {{'jump', 'push'}}", "control flow must end");
    reject("opcodes = {{[2] = 'ret'}}", "expected a dense array");
    reject("opcodes = {{'push', 'ret'}}, program = {[2] = {1, 0}}", "expected a dense array");
    reject("opcodes = {{'push', 'ret'}}, program = {{1, 0, label = 'entry'}}", "program[1]");
    reject("opcodes = {{'push', 'ret'}}, program = {{1, 0}, {2}}", "undefined opcode");
    reject("opcodes = {{'push', 'ret'}}, program = {{1}}", "incorrect operand count");
    reject("opcodes = {{'push', 'ret'}}, program = {{1, 0.0}}", "expected an integer");
    reject("opcodes = {{'push', 'ret'}}, program = {{1, '0'}}", "expected an integer");
    reject("opcodes = {{'arg', 'ret'}}, program = {{1, 1}}", "argument index out of range");
    reject("opcodes = {{'load', 'ret'}}, program = {{1, -1}}", "local index out of range");
    reject("opcodes = {{'jump'}}, program = {{1, 2}}", "branch target out of range");
    reject("opcodes = {{'jump'}}, program = {{1, 1}}", "no reachable return");
    reject("opcodes = {{'push'}}, program = {{1, 0}}", "fall off");
    reject("opcodes = {{'add', 'ret'}}, program = {{1}}", "stack underflow");
    reject("opcodes = {{'push', 'dup', 'ret'}}, program = {{1, 1}}", "exactly one word");
    reject("opcodes = {{'push'}, {'jnz'}, {'jump'}, {'ret'}}, "
           "program = {{1, 0}, {2, 4}, {3, 5}, {1, 1}, {1, 9}, {4}}",
           "inconsistent stack depth at join");
    reject("local_count = 1", "unknown field");
    reject("arguments = 65536", "expected 0 to 65535");

    expect_error<std::invalid_argument>([] { synthesize_lua("return { version = 2 }"); },
                                        "expected version 1");
    expect_error<std::invalid_argument>([] { synthesize_lua("return 3"); }, "expected a table");
    expect_error<std::runtime_error>([] { synthesize_lua("return {"); }, "VM Lua chunk");
    expect_error<std::runtime_error>([] { synthesize_lua("missing()"); }, "VM Lua chunk");
    expect_error<std::runtime_error>([] { jiterati::vm::synthesize_file(""); }, "VM Lua chunk");
}

void test_execution(const char* example_path) {
    const auto machine = jiterati::vm::synthesize_file(example_path);
    CHECK(machine.name() == "sum_to_n");
    CHECK(machine.argument_count() == 1);
    CHECK(machine.run({10}) == 55);
    CHECK(machine.run({0}) == 0);
    CHECK(machine.run({3}) == 6);
    expect_error<std::invalid_argument>([&] { machine.run(); }, "argument count mismatch");
    expect_error<std::runtime_error>([&] { machine.run({-1}, 100); }, "step limit exceeded");
    CHECK(machine.run({2}) == 3);

    const auto square = synthesize_lua(R"lua(
        return {
            version=1, name="square", arguments=1,
            opcodes = {[7] = {"arg", "arg", "mul", "ret"}},
            program = {{7, 1}},
        }
    )lua");
    CHECK(square.run({-5}, 4) == 25);
    CHECK(square.run({std::numeric_limits<Word>::max()}) == 1);
    expect_error<std::runtime_error>([&] { square.run({5}, 3); }, "step limit exceeded");
    expect_error<std::runtime_error>([&] { square.run({5}, 0); }, "step limit exceeded");

    const auto div = synthesize_lua(R"lua(
        return {
            version=1, name="div", arguments=2,
            opcodes={{"arg"}, {"div", "ret"}},
            program={{1, 1}, {1, 2}, {2}},
        }
    )lua");
    CHECK(div.run({-7, 3}) == -2);
    expect_error<std::runtime_error>([&] { div.run({42, 0}); }, "division by zero");
    expect_error<std::runtime_error>(
        [&] { div.run({std::numeric_limits<Word>::min(), -1}); }, "division overflow");

    const auto min = synthesize_lua(R"lua(
        return {
            version=1, name="min", arguments=2,
            opcodes={{"arg"}, {"lt", "jnz"}, {"arg", "dup", "drop", "ret"}},
            program={{1, 1}, {1, 2}, {2, 5}, {3, 2}, {3, 1}},
        }
    )lua");
    CHECK(min.run({3, 5}) == 3);
    CHECK(min.run({3, -5}) == -5);

    const auto eq = synthesize_lua(R"lua(
        return {
            version=1, name="eq", arguments=2,
            opcodes={{"arg"}, {"eq", "ret"}},
            program={{1, 1}, {1, 2}, {2}},
        }
    )lua");
    CHECK(eq.run({-4, -4}) == 1);
    CHECK(eq.run({-4, 4}) == 0);
}

void test_lua_api() {
    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::string);
    lua.script("ljiterati = { marker = true }");
    jiterati::vm::register_lua_api(lua.lua_state());
    lua.script(R"lua(
        assert(ljiterati.marker)
        local spec = {
            version = 1, name = "wrapping_add", arguments = 2,
            opcodes = {{ "arg" }, { "add", "ret" }},
            program = {{ 1, 1 }, { 1, 2 }, { 2 }},
        }
        setmetatable(spec, { __index = function() error("unexpected __index") end })
        local machine = ljiterati.vm.synthesize(spec)
        spec.program[1][2] = 2
        assert(machine.name == "wrapping_add" and machine.argument_count == 2)
        assert(machine:run({2, 4}) == 6)
        assert(machine:run({0x7fffffffffffffff, 1}) == -0x7fffffffffffffff - 1)
        assert(machine:run({2, 4}, 4) == 6)

        local ok, err = pcall(machine.run, machine, {2, 4}, 3)
        assert(not ok and string.find(err, "step limit exceeded", 1, true))
        assert(not pcall(machine.run, machine, {2, 4}, "4"))
        assert(not pcall(machine.run, machine, {2, 4}, -1))
        assert(not pcall(machine.run, machine, {"2", 4}))
        assert(not pcall(machine.run, machine, {[2] = 4}))
        assert(not pcall(machine.run, machine))
        assert(not pcall(machine.run, {}, {2, 4}))
        assert(not pcall(ljiterati.vm.synthesize, {}))
        assert(not pcall(ljiterati.vm.synthesize))
    )lua");

    auto* state = lua.lua_state();
    CHECK(luaL_dostring(state, "return {version=1, name='constant', "
                               "opcodes={{'push', 'ret'}}, program={{1, 123}}}") == LUA_OK);
    const auto machine = jiterati::vm::synthesize(state, -1);
    CHECK(lua_istable(state, -1));
    lua_pop(state, 1);
    CHECK(machine.run() == 123);

    lua_newtable(state);
    lua_pushinteger(state, 42);
    const int top = lua_gettop(state);
    expect_error<std::invalid_argument>([&] { jiterati::vm::synthesize(state, -2); }, "version");
    CHECK(lua_gettop(state) == top);
    CHECK(lua_tointeger(state, -1) == 42);
    lua_pop(state, 2);
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    test_validation();
    test_execution(argv[1]);
    test_lua_api();
    std::puts("test_vm_synthesis passed");
    return 0;
}
