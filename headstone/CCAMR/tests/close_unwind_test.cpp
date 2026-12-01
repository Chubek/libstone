// To-be-closed variables (`<close>`): nesting and reverse order, unwinding on
// error, error replacement by a failing handler, protected calls, returns and
// coroutine.close. Standalone; plain checks, no framework.
#include "ccamr/vm.hpp"

#include <cstdio>
#include <string>
#include <string_view>

using namespace ccamr;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

static std::string eval(std::string_view source) {
    try {
        const Value value = run(source);
        std::string text;
        if (value_tostring(value, text)) return text;
        return std::string("<") + value.type() + ">";
    } catch (const Error& error) {
        return std::string("ERR:") + error.what();
    }
}

static void expect(const char* what, std::string_view source, std::string_view expected) {
    const std::string got = eval(source);
    if (got == expected) return;
    std::fprintf(stderr, "FAIL: %s\n  expected: %s\n  got:      %s\n", what,
                 std::string(expected).c_str(), got.c_str());
    ++failures;
}

static bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

int main() {
    // Nested blocks close inside-out on normal scope exit.
    expect("nested <close> runs in reverse order",
           "local log = {}\n"
           "do\n"
           "  local outer <close> = setmetatable({}, {__close = function() log[#log + 1] = 'outer' end})\n"
           "  do\n"
           "    local inner <close> = setmetatable({}, {__close = function() log[#log + 1] = 'inner' end})\n"
           "    log[#log + 1] = 'body'\n"
           "  end\n"
           "end\n"
           "return table.concat(log, ',')\n",
           "body,inner,outer");

    // Declaration order is reversed, not lexical order: `c` closes before `b`
    // before `a` even though all live in one block.
    expect("same-block <close> reverse declaration order",
           "local log = {}\n"
           "do\n"
           "  local a <close> = setmetatable({}, {__close = function() log[#log + 1] = 'a' end})\n"
           "  local b <close> = setmetatable({}, {__close = function() log[#log + 1] = 'b' end})\n"
           "  local c <close> = setmetatable({}, {__close = function() log[#log + 1] = 'c' end})\n"
           "end\n"
           "return table.concat(log, ',')\n",
           "c,b,a");

    // A `return` evaluates its expression list before closing the scopes.
    expect("return closes after evaluating results",
           "local log = {}\n"
           "local function f()\n"
           "  local a <close> = setmetatable({}, {__close = function() log[#log + 1] = 'a' end})\n"
           "  return 'value'\n"
           "end\n"
           "local value = f()\n"
           "return value .. '|' .. table.concat(log, ',')\n",
           "value|a");

    // Unwinding on error runs every handler, reverse order, and a handler
    // failure replaces the body error with the newest failure.
    expect("error unwinds every <close> and replaces the error",
           "local log = {}\n"
           "local ok, e = pcall(function()\n"
           "  local a <close> = setmetatable({}, {__close = function() log[#log + 1] = 'a' end})\n"
           "  local b <close> = setmetatable({}, {__close = function() log[#log + 1] = 'b'; error('mid') end})\n"
           "  local c <close> = setmetatable({}, {__close = function() log[#log + 1] = 'c' end})\n"
           "  error('body')\n"
           "end)\n"
           "return table.concat(log, ',') .. '|' .. tostring(ok) .. '|' .. (tostring(e):gsub('.*: ', ''))\n",
           "c,b,a|false|mid");

    expect("a failing scope-exit handler leaves earlier handlers pending",
           "local seen, calls\n"
           "calls = 0\n"
           "local ok, err = pcall(function()\n"
           "  do\n"
           "    local a <close> = setmetatable({}, {__close = function(_, e) seen = e end})\n"
           "    local b <close> = setmetatable({}, {__close = function()\n"
           "      calls = calls + 1; error('close-fail', 0)\n"
           "    end})\n"
           "  end\n"
           "end)\n"
           "return tostring(ok) .. '|' .. err .. '|' .. seen .. '|' .. calls\n",
           "false|close-fail|close-fail|1");

    // A close handler sees the error value being unwound (any Lua value).
    expect("__close receives the error value",
           "local seen\n"
           "local ok = pcall(function()\n"
           "  local a <close> = setmetatable({}, {__close = function(_, err) seen = err end})\n"
           "  error('body-error')\n"
           "end)\n"
           "return tostring(ok) .. '|' .. (tostring(seen):gsub('.*: ', ''))\n",
           "false|body-error");
    expect("__close receives a table error value",
           "local t = {tag = 'obj'}\n"
           "local same = false\n"
           "pcall(function()\n"
           "  local a <close> = setmetatable({}, {__close = function(_, err) same = err == t end})\n"
           "  error(t)\n"
           "end)\n"
           "return tostring(same)\n",
           "true");

    // A non-closable value is refused explicitly at declaration time.
    {
        const std::string text = eval(
            "local ok, e = pcall(function()\n"
            "  local x <close> = 42\n"
            "end)\n"
            "return tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(text, "false|"));
        CHECK(contains(text, "non-closable"));
    }

    // Protected call restores its frames; the closers run before pcall returns
    // and the caller's own to-be-closed variable is unaffected.
    expect("close inside a protected call leaves the caller intact",
           "local log = {}\n"
           "local caller <close> = setmetatable({}, {__close = function() log[#log + 1] = 'caller' end})\n"
           "local ok, e = pcall(function()\n"
           "  local inner <close> = setmetatable({}, {__close = function() log[#log + 1] = 'inner' end})\n"
           "  error('protected')\n"
           "end)\n"
           "return tostring(ok) .. '|' .. (tostring(e):gsub('.*: ', '')) .. '|' .. table.concat(log, ',')\n",
           "false|protected|inner");

    // coroutine.close runs the suspended coroutine's pending handlers in
    // reverse order and reports success.
    expect("coroutine.close runs pending <close> handlers",
           "local log = {}\n"
           "local co = coroutine.create(function()\n"
           "  local a <close> = setmetatable({}, {__close = function() log[#log + 1] = 'a' end})\n"
           "  local b <close> = setmetatable({}, {__close = function() log[#log + 1] = 'b' end})\n"
           "  coroutine.yield('suspended')\n"
           "end)\n"
           "coroutine.resume(co)\n"
           "local ok, e = coroutine.close(co)\n"
           "return table.concat(log, ',') .. '|' .. tostring(ok) .. '|' .. tostring(e)\n",
           "b,a|true|nil");

    // A failing handler during coroutine.close is reported as the close error.
    expect("failing __close is reported by coroutine.close",
           "local log = {}\n"
           "local co = coroutine.create(function()\n"
           "  local a <close> = setmetatable({}, {__close = function() log[#log + 1] = 'a'; error('close-fail') end})\n"
           "  local b <close> = setmetatable({}, {__close = function() log[#log + 1] = 'b' end})\n"
           "  coroutine.yield('suspended')\n"
           "end)\n"
           "coroutine.resume(co)\n"
           "local ok, e = coroutine.close(co)\n"
           "return table.concat(log, ',') .. '|' .. tostring(ok) .. '|' .. (tostring(e):gsub('.*: ', ''))\n",
           "b,a|false|close-fail");

    // Nil and false are the documented no-op closable values.
    expect("nil and false need no __close",
           "local ok = pcall(function()\n"
           "  local a <close> = nil\n"
           "  local b <close> = false\n"
           "end)\n"
           "return tostring(ok)\n",
           "true");

    {
        State state;
        std::string log;
        state.register_function("record", [](State& st, std::span<const Value> args, Span) {
            st.set_global("recorded", args.front());
            return Value();
        });
        auto retained = run_retained(state, R"(
            keep = setmetatable({}, {__gc = function()
                record(tostring(collectgarbage() == nil))
            end})
            return keep
        )");
        auto other = run_retained(state, "return function() return type({}) end");
        CHECK(state.get_global("recorded").is_nil());
        retained.reset();
        CHECK(value_tostring(state.get_global("recorded"), log) && log == "true");
        CHECK(value_tostring(other.call(), log) && log == "table");
        other.reset();
        try {
            run(state, R"(
                local log = ''
                keep = setmetatable({}, {__gc = function() record(log .. 'gc') end})
                local guard <close> = setmetatable({}, {
                    __close = function(_, err) log = err.tag .. ':' end
                })
                error({tag = 'error'})
            )");
            CHECK(false);
        } catch (const Error&) {
            CHECK(value_tostring(state.get_global("recorded"), log) && log == "error:gc");
        }
    }

    if (failures != 0) {
        std::fprintf(stderr, "%d close-unwind check(s) failed\n", failures);
        return 1;
    }
    std::printf("close_unwind tests passed\n");
    return 0;
}
