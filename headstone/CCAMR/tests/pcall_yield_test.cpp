// Yieldable protected calls: a Lua body runs inside `pcall`/`xpcall` and may
// yield any number of times. The protected record survives each suspension, so
// resume ordering, values in both directions and a later error/catch are all
// exercised here. Standalone; plain checks, no framework.
#include "ccamr/vm.hpp"

#include <cstdio>
#include <string>
#include <string_view>

using namespace ccamr;

static int failures = 0;

static std::string eval(std::string_view source) {
    const Value value = run(source);
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}

static void expect(const char* what, std::string_view source, std::string_view expected) {
    const std::string got = eval(source);
    if (got == expected) return;
    std::fprintf(stderr, "FAIL: %s\n  expected: %s\n  got:      %s\n", what,
                 std::string(expected).c_str(), got.c_str());
    ++failures;
}

int main() {
    // One yield: the resume argument becomes the body's value and the pcall
    // result arrives only on the second resume.
    expect("pcall body yields once",
           "local co = coroutine.create(function()\n"
           "  local ok, v = pcall(function() local x = coroutine.yield('first'); return x * 2 end)\n"
           "  return ok, v\n"
           "end)\n"
           "local a, b = coroutine.resume(co)\n"
           "local c, d, e = coroutine.resume(co, 21)\n"
           "return table.concat({tostring(a), tostring(b), tostring(c), tostring(d), tostring(e)}, '|')\n",
           "true|first|true|true|42");

    // Multiple yields in one protected body keep their order and their own
    // resume values.
    expect("pcall body yields repeatedly",
           "local co = coroutine.create(function()\n"
           "  local ok, total = pcall(function()\n"
           "    local a = coroutine.yield('y1')\n"
           "    local b = coroutine.yield('y2')\n"
           "    local c = coroutine.yield('y3')\n"
           "    return a + b + c\n"
           "  end)\n"
           "  return ok, total\n"
           "end)\n"
           "local r1, v1 = coroutine.resume(co)\n"
           "local r2, v2 = coroutine.resume(co, 1)\n"
           "local r3, v3 = coroutine.resume(co, 2)\n"
           "local r4, ok, total = coroutine.resume(co, 3)\n"
           "return table.concat({tostring(r1), v1, tostring(r2), v2, tostring(r3), v3,\n"
           "  tostring(r4), tostring(ok), tostring(total)}, '|')\n",
           "true|y1|true|y2|true|y3|true|true|6");

    // xpcall: yields from the body; the handler runs (without yielding) after
    // the final resume that raises. Handler results replace the error.
    expect("xpcall body yields then errors",
           "local co = coroutine.create(function()\n"
           "  local ok, e = xpcall(function()\n"
           "    coroutine.yield('one')\n"
           "    coroutine.yield('two')\n"
           "    error('boom')\n"
           "  end, function(message) return 'handled:' .. tostring(message):gsub('.*: ', '') end)\n"
           "  return ok, e\n"
           "end)\n"
           "local r1, v1 = coroutine.resume(co)\n"
           "local r2, v2 = coroutine.resume(co)\n"
           "local r3, ok, e = coroutine.resume(co)\n"
           "return table.concat({tostring(r1), v1, tostring(r2), v2, tostring(r3),\n"
           "  tostring(ok), tostring(e)}, '|')\n",
           "true|one|true|two|true|false|handled:boom");

    // A caught error inside the body does not disturb the surrounding yield.
    expect("yield after a caught error",
           "local co = coroutine.create(function()\n"
           "  local ok, e = pcall(function()\n"
           "    local inner_ok, inner_e = pcall(function() error('inner') end)\n"
           "    local resumed = coroutine.yield('caught:' .. tostring(inner_ok) .. ':' .. tostring(inner_e))\n"
           "    return resumed .. ':' .. 'after'\n"
           "  end)\n"
           "  return ok, e\n"
           "end)\n"
           "local r1, v1 = coroutine.resume(co)\n"
           "local r2, ok, e = coroutine.resume(co, 'R')\n"
           "return table.concat({tostring(r1), v1, tostring(r2), tostring(ok), tostring(e)}, '|')\n",
           "true|caught:false:ccamr:3: inner|true|true|R:after");

    // Nested protected bodies: both records survive suspension, innermost
    // completes first, and a later error still reaches the right handler.
    expect("nested pcall yields",
           "local co = coroutine.create(function()\n"
           "  local ok, v = pcall(function()\n"
           "    local inner_ok, inner_v = pcall(function()\n"
           "      local x = coroutine.yield('nested')\n"
           "      return x + 1\n"
           "    end)\n"
           "    return inner_ok and inner_v or 'inner-failed'\n"
           "  end)\n"
           "  return ok, v\n"
           "end)\n"
           "local r1, v1 = coroutine.resume(co)\n"
           "local r2, ok, v = coroutine.resume(co, 10)\n"
           "return table.concat({tostring(r1), v1, tostring(r2), tostring(ok), tostring(v)}, '|')\n",
           "true|nested|true|true|11");

    // `pcall(coroutine.yield, ...)` has a native protected body: the yield
    // still suspends and its resume values are the pcall results.
    expect("pcall of the yield native",
           "local co = coroutine.create(function()\n"
           "  local ok, a, b = pcall(coroutine.yield, 'native', 2)\n"
           "  return ok, a, b\n"
           "end)\n"
           "local r1, v1, v2 = coroutine.resume(co)\n"
           "local r2, ok, a, b = coroutine.resume(co, 'x', 'y')\n"
           "return table.concat({tostring(r1), tostring(v1), tostring(v2), tostring(r2),\n"
           "  tostring(ok), tostring(a), tostring(b)}, '|')\n",
           "true|native|2|true|true|x|y");

    // Status and isyieldable stay truthful while a protected body is suspended.
    expect("status while protected body is suspended",
           "local co = coroutine.create(function()\n"
           "  pcall(function() coroutine.yield() end)\n"
           "end)\n"
           "coroutine.resume(co)\n"
           "local suspended = coroutine.status(co)\n"
           "local running = coroutine.isyieldable()\n"
           "coroutine.resume(co)\n"
           "return suspended .. '|' .. tostring(running) .. '|' .. coroutine.status(co)\n",
           "suspended|false|dead");

    // A protected body that yields and then fails reports the failure after the
    // final resume, with the error value, and leaves the coroutine dead.
    expect("protected yield then uncaught failure",
           "local co = coroutine.create(function()\n"
           "  local ok, e = pcall(function() coroutine.yield('go'); error('late') end)\n"
           "  return ok, e\n"
           "end)\n"
           "local r1, v1 = coroutine.resume(co)\n"
           "local r2, ok, e = coroutine.resume(co)\n"
           "return table.concat({tostring(r1), v1, tostring(r2), tostring(ok),\n"
           "  (tostring(e):gsub('.*: ', ''))}, '|')\n",
           "true|go|true|false|late");

    if (failures != 0) {
        std::fprintf(stderr, "%d pcall-yield check(s) failed\n", failures);
        return 1;
    }
    std::printf("pcall_yield tests passed\n");
    return 0;
}
