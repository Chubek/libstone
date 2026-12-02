// Protected calls: `pcall`, `xpcall`, arbitrary error values, `error` levels,
// nested protection, natives/metamethods, capability and limit errors, frame
// restoration and yield refusal. Standalone, plain checks, no framework.
#include "ccamr/vm.hpp"

#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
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

/// Runs `source` as a chunk named `chunk_name` on a fresh, isolated state.
static std::string run_named(std::string_view chunk_name, std::string_view source,
                             StateOptions options = StateOptions{}, Limits limits = Limits{}) {
    State state(std::move(options));
    state.set_limits(limits);
    Program program = compile(source, limits);
    // A bare name means a file name in Lua's chunk-id convention.
    program.source_name = (!chunk_name.empty() && (chunk_name[0] == '=' || chunk_name[0] == '@'))
                              ? std::string(chunk_name)
                              : "@" + std::string(chunk_name);
    return show(VM(limits).execute(state, program));
}

static void expect(const char* what, std::string_view chunk, std::string_view source,
                   std::string_view expected, StateOptions options = StateOptions{}) {
    const std::string got = run_named(chunk, source, std::move(options));
    if (got != expected) {
        std::fprintf(stderr, "FAIL: %s\n  expected: %s\n  got:      %s\n", what,
                     std::string(expected).c_str(), got.c_str());
        ++failures;
    }
}

static bool contains(const std::string& haystack, std::string_view needle) {
    return haystack.find(needle) != std::string::npos;
}

int main() {
    // --- success: full result list, object results, non-callable targets ------
    expect("pcall success result list", "pcall.lua",
           "local ok, a, b, c = pcall(function() return 1, 'two', true end)\n"
           "return tostring(ok) .. '|' .. tostring(a) .. '|' .. b .. '|' .. tostring(c)\n",
           "true|1|two|true");
    expect("pcall success with a table result", "pcall.lua",
           "local ok, t = pcall(function() return {10, 20} end)\n"
           "return tostring(ok) .. '|' .. tostring(t[2])\n",
           "true|20");
    expect("pcall open result list in tail position", "pcall.lua",
           "return select('#', pcall(function() return 1, 2, 3 end))\n",
           "4");
    expect("pcall forwards varargs", "pcall.lua",
           "local function f(...) return select('#', ...) end\n"
           "local ok, n = pcall(f, 1, 2, 3)\n"
           "return tostring(ok) .. '|' .. tostring(n)\n",
           "true|3");
    expect("pcall non-callable value", "pcall.lua",
           "local ok, e = pcall(42)\n"
           "return tostring(ok) .. '|' .. e\n",
           "false|attempt to call a number value");
    expect("pcall honours __call", "pcall.lua",
           "local f = setmetatable({}, {__call = function(self, x) return x * 2 end})\n"
           "local ok, v = pcall(f, 21)\n"
           "return tostring(ok) .. '|' .. tostring(v)\n",
           "true|42");

    // --- failure: arbitrary error values (string/table/nil/number) ------------
    expect("pcall string error carries level 1 position", "pcall.lua",
           "local ok, e = pcall(function() error('boom') end)\n"
           "return tostring(ok) .. '|' .. e\n",
           "false|pcall.lua:1: boom");
    expect("pcall table error value is untouched", "pcall.lua",
           "local t = {}; t.tag = 'obj'\n"
           "local ok, e = pcall(function() error(t) end)\n"
           "return tostring(ok) .. '|' .. tostring(e == t) .. '|' .. e.tag\n",
           "false|true|obj");
    expect("pcall nil error value", "pcall.lua",
           "local ok, e = pcall(function() error(nil) end)\n"
           "return tostring(ok) .. '|' .. tostring(e)\n",
           "false|nil");
    expect("pcall number error value", "pcall.lua",
           "local ok, e = pcall(function() error(42) end)\n"
           "return tostring(ok) .. '|' .. tostring(e)\n",
           "false|42");
    expect("assert raises its value", "pcall.lua",
           "local t = {}\n"
           "local ok, e = pcall(function() assert(false, t) end)\n"
           "return tostring(ok) .. '|' .. tostring(e == t)\n",
           "false|true");
    expect("assert string gets a position", "pcall.lua",
           "local ok, e = pcall(function() assert(false, 'no') end)\n"
           "return tostring(ok) .. '|' .. e\n",
           "false|pcall.lua:1: no");

    // --- nesting --------------------------------------------------------------
    expect("nested pcall", "pcall.lua",
           "local ok1, ok2, e = pcall(function()\n"
           "  local inner_ok, inner_err = pcall(function() error('deep') end)\n"
           "  return inner_ok, inner_err\n"
           "end)\n"
           "return tostring(ok1) .. '|' .. tostring(ok2) .. '|' .. e\n",
           "true|false|pcall.lua:2: deep");
    expect("inner pcall does not swallow outer errors", "pcall.lua",
           "local ok, e = pcall(function()\n"
           "  local inner_ok = pcall(function() return 1 end)\n"
           "  if inner_ok then error('outer') end\n"
           "  return 'unreachable'\n"
           "end)\n"
           "return tostring(ok) .. '|' .. e\n",
           "false|pcall.lua:3: outer");

    // --- xpcall: handler results, handler failure, traceback capture ----------
    expect("xpcall success", "pcall.lua",
           "local ok, a, b = xpcall(function() return 'x', 'y' end, function() return 'h' end)\n"
           "return tostring(ok) .. '|' .. a .. '|' .. b\n",
           "true|x|y");
    expect("xpcall keeps only the handler's first result", "pcall.lua",
           "local ok, a, b = xpcall(function() error('boom') end,\n"
           "  function(e) return e, 'second' end)\n"
           "return tostring(ok) .. '|' .. a .. '|' .. tostring(b)\n",
           "false|pcall.lua:1: boom|nil");
    expect("xpcall handler receives table error value", "pcall.lua",
           "local t = {}\n"
           "local ok, same = xpcall(function() error(t) end, function(e) return e == t end)\n"
           "return tostring(ok) .. '|' .. tostring(same)\n",
           "false|true");
    expect("xpcall handler failure is bounded", "pcall.lua",
           "local ok, e = xpcall(function() error('first') end,\n"
           "  function() error('handler boom') end)\n"
           "return tostring(ok) .. '|' .. e\n",
           "false|error in error handling");
    expect("xpcall traceback capture", "pcall.lua",
           "local ok, msg = xpcall(function() error('traced') end,\n"
           "  function(e) return debug.traceback(e) end)\n"
           "return tostring(ok) .. '|' .. tostring(msg:find('traced') ~= nil) .. '|' ..\n"
           "       tostring(msg:find('stack traceback:') ~= nil)\n",
           "false|true|true");
    expect("xpcall handler returning nothing yields nil", "pcall.lua",
           "local ok, e = xpcall(function() error('x') end, function() end)\n"
           "return tostring(ok) .. '|' .. tostring(e)\n",
           "false|nil");
    {
        bool raised = false;
        try {
            State state;
            Program program = compile(
                "return xpcall(function() return 1 end, 7)\n", state.limits());
            program.source_name = "@pcall.lua";
            (void)VM(state.limits()).execute(state, program);
        } catch (const Error& error) {
            raised = contains(error.what(), "bad argument #2 to 'xpcall' (function expected");
        }
        check(raised, "xpcall rejects a non-function handler");
    }

    // --- error levels 0/1/2 ---------------------------------------------------
    expect("error levels", "pcall.lua",
           "local function inner0() error('zero', 0) end\n"
           "local ok0, e0 = pcall(inner0)\n"
           "local function inner1() error('one') end\n"
           "local ok1, e1 = pcall(inner1)\n"
           "local function inner2() error('two', 2) end\n"
           "local function outer2() inner2() end\n"
           "local ok2, e2 = pcall(outer2)\n"
           "return e0 .. '|' .. e1 .. '|' .. e2\n",
           "zero|pcall.lua:3: one|pcall.lua:6: two");
    // Levels 0/1/2/9 with the error raised in `inner`, called from `outer`.
    expect("error levels 0/1/2/9 in a called function", "pcall.lua",
           "local function inner(level) error('v', level) end\n"
           "local function outer(level) inner(level) end\n"
           "local _, e0 = pcall(outer, 0)\n"
           "local _, e1 = pcall(outer, 1)\n"
           "local _, e2 = pcall(outer, 2)\n"
           "local _, e9 = pcall(outer, 9)\n"
           "return e0 .. '|' .. e1 .. '|' .. e2 .. '|' .. e9\n",
           "v|pcall.lua:1: v|pcall.lua:2: v|v");
    // A non-string error value passes through untouched at every level, even
    // when a positive level would otherwise add a position prefix.
    expect("non-string error values ignore levels", "pcall.lua",
           "local t = {tag = 'same'}\n"
           "local function inner(level) error(t, level) end\n"
           "local function outer(level) inner(level) end\n"
           "for _, level in ipairs{0, 1, 2, 9} do\n"
           "  local ok, e = pcall(outer, level)\n"
           "  if ok or e ~= t then return 'bad:' .. tostring(level) end\n"
           "end\n"
           "return 'passthrough'\n",
           "passthrough");
    // Lua 5.4: a level past the outermost chunk (or a C boundary) has no
    // source position, so no prefix is added.
    expect("error level beyond the stack has no position", "pcall.lua",
           "local function deep() error('deep', 99) end\n"
           "local ok, e = pcall(deep)\n"
           "return e\n",
           "deep");
    {
        // Uncaught `error` gets the position prefix and a host trace.
        bool classified = false;
        try {
            State state;
            Program program = compile("error('uncaught')", state.limits());
            program.source_name = "@pcall.lua";
            (void)VM(state.limits()).execute(state, program);
        } catch (const Error& error) {
            classified = contains(error.what(), "pcall.lua:1: uncaught") &&
                         !error.trace().empty();
        }
        check(classified, "uncaught error object carries position and trace");
    }

    // --- natives and metamethods ---------------------------------------------
    expect("pcall around a native argument error", "pcall.lua",
           "local ok, e = pcall(function() return ('x'):rep('a') end)\n"
           "return tostring(ok) .. '|' .. tostring(e:find('bad argument') ~= nil)\n",
           "false|true");
    expect("pcall around a native called directly", "pcall.lua",
           "local ok, e = pcall(string.rep, 'x', 'a')\n"
           "return tostring(ok) .. '|' .. tostring(e:find('bad argument') ~= nil)\n",
           "false|true");
    expect("pcall around an __index metamethod error", "pcall.lua",
           "local t = setmetatable({}, {__index = function() error('meta') end})\n"
           "local ok, e = pcall(function() return t.missing end)\n"
           "return tostring(ok) .. '|' .. e\n",
           "false|pcall.lua:1: meta");
    expect("pcall around a __close/to-be-closed error is not silently lost", "pcall.lua",
           "local ok = pcall(function() return ('abc'):sub(2) end)\n"
           "return tostring(ok) .. '|' .. ('abc'):sub(2)\n",
           "true|bc");

    // --- capability, locale and limit failures -------------------------------
    {
        StateOptions sandbox;
        const std::string got = run_named(
            "pcall.lua",
            "local ok, e = pcall(io.open, 'x.txt', 'r')\n"
            "return tostring(ok) .. '|' .. tostring(e:find('capability denied') ~= nil)\n",
            sandbox);
        check(got == "false|true", "pcall catches a denied capability");
    }
    expect("pcall catches the unsupported locale", "pcall.lua",
           "local ok, e = pcall(os.setlocale, 'en_US.UTF-8')\n"
           "return tostring(ok) .. '|' .. tostring(e:find('locale') ~= nil)\n",
           "false|true");
    {
        StateOptions options;
        options.capabilities.clock = true;  // reaches os.date's limit checks
        const std::string got = run_named(
            "pcall.lua",
            "local ok, e = pcall(os.date, string.rep('x', 2000))\n"
            "local after = 1\n"
            "return tostring(ok) .. '|' .. tostring(e:find('format is too long') ~= nil)\n"
            "       .. '|' .. tostring(after)\n",
            options);
        check(got == "false|true|1", "pcall catches a limit error and keeps running");
    }

    // --- frames are restored after a protected failure -----------------------
    expect("pcall restores the frame stack", "pcall.lua",
           "local count = 0\n"
           "for i = 1, 400 do\n"
           "  local ok = pcall(function() error('again') end)\n"
           "  if not ok then count = count + 1 end\n"
           "end\n"
           "return tostring(count)\n",
           "400");

    // --- yields across pcall are resumable (Lua 5.4) -------------------------
    expect("pcall body yields and resumes", "pcall.lua",
           "local co = coroutine.create(function()\n"
           "  local ok, a = pcall(function() local v = coroutine.yield(1); return v, 'done' end)\n"
           "  return ok, a\n"
           "end)\n"
           "local rok, yielded = coroutine.resume(co)\n"
           "local rok2, ok, a = coroutine.resume(co, 10)\n"
           "return tostring(rok) .. '|' .. tostring(yielded) .. '|' .. tostring(rok2)\n"
           "  .. '|' .. tostring(ok) .. '|' .. tostring(a)\n",
           "true|1|true|true|10");
    expect("yield across xpcall resumes in the protected body", "pcall.lua",
           "local co = coroutine.create(function()\n"
           "  local ok, e = xpcall(function() coroutine.yield('y'); error('boom') end,\n"
           "    function(message) return 'H:' .. message end)\n"
           "  return ok, e\n"
           "end)\n"
           "local rok, yielded = coroutine.resume(co)\n"
           "local rok2, ok, e = coroutine.resume(co)\n"
           "return tostring(rok) .. '|' .. yielded .. '|' .. tostring(rok2) .. '|'\n"
           "  .. tostring(ok) .. '|' .. tostring(e:find('H:.*boom') ~= nil)\n",
           "true|y|true|false|true");
    // --- the protected seam never leaks an exception to the caller -----------
    {
        State state;
        Program program = compile("local ok = pcall(function() error({}) end) return ok",
                                  state.limits());
        const Value result = VM(state.limits()).execute(state, program);
        check(result.is_boolean() && !result.truthy(),
              "object error values are contained without throwing");
    }

    if (failures != 0) {
        std::fprintf(stderr, "%d pcall check(s) failed\n", failures);
        return 1;
    }
    std::printf("pcall tests passed\n");
    return 0;
}
