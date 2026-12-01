// `debug.getinfo` conformance: the level and function forms, the option letters
// and their field sets, Lua 5.4's argument protocol and error text, `activelines`
// and the documented limits of the thread form and of native call boundaries.
#include "ccamr/ccamr.hpp"

#include <cstdio>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char* text, int line) {
    if (condition) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, text);
    ++failures;
}

#define CHECK(x) check((x), #x, __LINE__)

const std::string& as_string(const ccamr::Value& value) {
    static const std::string empty;
    const auto* text = std::get_if<std::string>(&value.storage());
    return text == nullptr ? empty : *text;
}

bool runs(const char* source) {
    try {
        return as_string(ccamr::run(source)) == "ok";
    } catch (const ccamr::Error& error) {
        std::fprintf(stderr, "unexpected error (line %zu): %s\n", error.where().begin.line,
                     error.what());
        return false;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "unexpected host error: %s\n", error.what());
        return false;
    }
}

/// True when the chunk fails with an explicit `unsupported` error mentioning
/// `needle`. A silently fabricated answer is a failure here, not a pass.
bool unsupported_with(const char* source, const char* needle) {
    try {
        (void)ccamr::run(source);
    } catch (const ccamr::StateError& error) {
        return error.kind() == ccamr::ErrorKind::unsupported &&
               std::string(error.what()).find(needle) != std::string::npos;
    } catch (const ccamr::Error& error) {
        std::fprintf(stderr, "expected unsupported, got: %s\n", error.what());
        return false;
    }
    return false;
}

/// `sorted_keys` in Lua: the sorted member names of a `getinfo` table.
constexpr const char* kKeysHelper = R"LUA(
local function keys(t)
  if t == nil then return "nil" end
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return table.concat(out, ',')
end
)LUA";

void test_level_form() {
    CHECK(runs(R"LUA(
local function keys(t)
  if t == nil then return "nil" end
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return table.concat(out, ',')
end
-- The default option string is the reference's "flnStur" (Lua 5.4.9 also
-- reports the transfer counters, which stay 0 without hooks).
assert(keys(debug.getinfo(1)) ==
       'currentline,ftransfer,func,istailcall,isvararg,lastlinedefined,linedefined,' ..
       'namewhat,nparams,ntransfer,nups,short_src,source,what')
assert(keys(debug.getinfo(1, '')) == '')
assert(keys(debug.getinfo(1, 'S')) == 'lastlinedefined,linedefined,short_src,source,what')
assert(keys(debug.getinfo(1, 'l')) == 'currentline')
assert(keys(debug.getinfo(1, 'u')) == 'isvararg,nparams,nups')
assert(keys(debug.getinfo(1, 't')) == 'istailcall')
assert(keys(debug.getinfo(1, 'f')) == 'func')
assert(keys(debug.getinfo(1, 'n')) == 'namewhat')
assert(keys(debug.getinfo(1, 'r')) == 'ftransfer,ntransfer')
assert(keys(debug.getinfo(1, 'L')) == 'activelines')
-- An empty option string is a real table with no fields, not nil.
assert(type(debug.getinfo(1, '')) == 'table')
-- Out-of-range and negative levels answer nil; the option string is only
-- validated once the subject resolved to a function or a frame.
assert(debug.getinfo(100) == nil)
assert(debug.getinfo(100, 'Q') == nil)
assert(debug.getinfo(-1) == nil)
assert(debug.getinfo(-1, 'Q') == nil)
-- Level 0 is the running C function: `debug.getinfo` itself.
local zero = debug.getinfo(0, 'Sflnurt')
assert(zero.what == 'C' and zero.source == '=[C]' and zero.short_src == '[C]')
assert(zero.linedefined == -1 and zero.lastlinedefined == -1 and zero.currentline == -1)
assert(zero.name == 'getinfo' and zero.namewhat == 'field')
assert(zero.nparams == 0 and zero.isvararg == true and zero.nups == 0)
assert(zero.istailcall == false and zero.ftransfer == 0 and zero.ntransfer == 0)
assert(zero.func == debug.getinfo)
assert(zero.activelines == nil)
-- Level 1 is the frame that called `debug.getinfo`.
local one = debug.getinfo(1, 'Slu')
assert(one.what == 'main' and one.linedefined == 0 and one.lastlinedefined == 0)
assert(one.nparams == 0 and one.isvararg == true and one.nups == 1)
assert(type(one.source) == 'string' and type(one.short_src) == 'string')
return 'ok'
)LUA"));
}

void test_names() {
    CHECK(runs(R"LUA(
local function named(x) return debug.getinfo(1, 'n') end
local i = named(1)
assert(i.name == 'named' and i.namewhat == 'local', tostring(i.name) .. '/' .. i.namewhat)
local up = 1
local function captured() return debug.getinfo(1, 'n') end
local j = captured()
assert(j.name == 'captured' and j.namewhat == 'local')
local holder = {m = function() return debug.getinfo(1, 'n') end}
local k = holder:m()
assert(k.name == 'm' and k.namewhat == 'method')
local f = holder.m()
assert(f.name == 'm' and f.namewhat == 'field')
function global_name_probe() return debug.getinfo(1, 'n') end
local g = global_name_probe()
assert(g.name == 'global_name_probe' and g.namewhat == 'global', tostring(g.name))
-- The main chunk has no name.
local main = debug.getinfo(1, 'n')
assert(main.name == nil and main.namewhat == '')
return 'ok'
)LUA"));
}

void test_function_form() {
    CHECK(runs(R"LUA(
local source = 'local a = 1\n'
            .. 'local function inner(x, y)\n'
            .. '  return x + y + a\n'
            .. 'end\n'
            .. 'return inner'
local inner = load(source, '=shape')()
local i = debug.getinfo(inner, 'flnStu')
assert(i.what == 'Lua' and i.source == '=shape' and i.short_src == 'shape')
assert(i.linedefined == 2 and i.lastlinedefined == 4)
assert(i.currentline == -1)
assert(i.nparams == 2 and i.isvararg == false and i.nups == 1)
assert(i.name == nil and i.namewhat == '')
assert(i.istailcall == false)
assert(i.func == inner)
-- A vararg function reports both properties.
local v = debug.getinfo(function(a, ...) return a end, 'u')
assert(v.nparams == 1 and v.isvararg == true and v.nups == 0)
-- A chunk whose `linedefined` is 0 is a main chunk, as in Lua.
local chunk = load('return 1')
local c = debug.getinfo(chunk, 'S')
assert(c.what == 'main' and c.linedefined == 0 and c.lastlinedefined == 0)
-- C functions: no prototype lines, vararg, no parameters, no activelines.
local p = debug.getinfo(print, 'Slnuftr')
assert(p.what == 'C' and p.source == '=[C]' and p.short_src == '[C]')
assert(p.linedefined == -1 and p.lastlinedefined == -1 and p.currentline == -1)
assert(p.nparams == 0 and p.isvararg == true and p.nups == 0)
assert(p.istailcall == false and p.ftransfer == 0 and p.ntransfer == 0)
assert(p.name == nil and p.namewhat == '')
assert(p.func == print)
assert(debug.getinfo(print, 'L').activelines == nil)
return 'ok'
)LUA"));
}

void test_activelines() {
    CHECK(runs((std::string(kKeysHelper) + R"LUA(
-- `activelines` lists the lines that hold code in the prototype's body.
local f = load('local a = 1\nlocal b = 2\nreturn a + b')
local lines = {}
for line in pairs(debug.getinfo(f, 'L').activelines) do lines[#lines + 1] = line end
table.sort(lines)
assert(table.concat(lines, ',') == '1,2,3', table.concat(lines, ','))
-- A value is true for every listed line and nothing else is present.
local info = debug.getinfo(f, 'L')
for line in pairs(info.activelines) do assert(info.activelines[line] == true) end
assert(info.activelines[0] == nil and info.activelines[4] == nil)
-- An empty body still holds its implicit return.
local empty = load('return function()\nend')
local e = debug.getinfo(empty(), 'L')
local elines = {}
for line in pairs(e.activelines) do elines[#elines + 1] = line end
table.sort(elines)
assert(table.concat(elines, ',') == '2', table.concat(elines, ','))
return 'ok'
)LUA").c_str()));
}

void test_argument_protocol() {
    CHECK(runs(R"LUA(
-- A subject that is neither a function nor a number is a #1 type error; the
-- message carries the reference's wording.
local function message(f, ...)
  local ok, err = pcall(f, ...)
  assert(ok == false)
  return err
end
local m = message(debug.getinfo, 'x')
assert(m:find("bad argument #1 to 'debug.getinfo' (number expected, got string)", 1, true), m)
assert(message(debug.getinfo):find('number expected, got no value', 1, true))
local r = message(function() return debug.getinfo(nil) end)
assert(r:find('number expected, got nil', 1, true), r)
assert(message(debug.getinfo, 1.5):find('number has no integer representation', 1, true))
assert(message(debug.getinfo, 1, 'Q'):find(
    "bad argument #2 to 'debug.getinfo' (invalid option)", 1, true))
assert(message(debug.getinfo, 1, {}):find(
    "bad argument #2 to 'debug.getinfo' (string expected, got table)", 1, true))
-- A numeric `what` is coerced to a string, then rejected as an option.
assert(message(debug.getinfo, 1, 5):find('invalid option', 1, true))
-- A numeric subject string is converted like `luaL_checkinteger`.
assert(type(debug.getinfo('1', 'S')) == 'table')
assert(type(debug.getinfo(1.0, 'S')) == 'table')
-- The thread form shifts the argument numbers by one.
local co = coroutine.running()
assert(message(debug.getinfo, co, 'x'):find('bad argument #2', 1, true))
assert(message(debug.getinfo, co, 1, 'Q'):find('bad argument #3', 1, true))
-- The running thread may be named explicitly and answers identically.
local a = debug.getinfo(co, 1, 'Slnu')
local b = debug.getinfo(1, 'Slnu')
for _, key in ipairs({'what', 'source', 'short_src', 'linedefined', 'lastlinedefined',
                      'namewhat', 'nparams', 'isvararg', 'nups'}) do
  assert(a[key] == b[key], key)
end
-- A function from another thread's perspective is still described.
local fn = debug.getinfo(co, print, 'S')
assert(fn.what == 'C' and fn.source == '=[C]')
return 'ok'
)LUA"));
}

void test_native_boundary() {
    CHECK(runs(R"LUA(
-- Inside a protected call the caller is a C function: it owns one stack level.
local seen, caller
pcall(function()
  seen = debug.getinfo(2, 'Slnu')
  -- One level further is the Lua frame that called pcall.
  caller = debug.getinfo(3, 'S')
end)
assert(seen.what == 'C' and seen.source == '=[C]' and seen.short_src == '[C]')
assert(seen.currentline == -1 and seen.linedefined == -1 and seen.lastlinedefined == -1)
assert(seen.name == 'pcall' and seen.namewhat == 'global')
assert(seen.nparams == 0 and seen.isvararg == true and seen.nups == 0)
-- The C function's own value is not retained at a call boundary, so `func` is
-- omitted there rather than guessed (see stdlib_debug.hpp).
local only = debug.getinfo(2, 'f')
local count = 0
for _ in pairs(only) do count = count + 1 end
assert(count == 0)
assert(caller.what == 'main')
return 'ok'
)LUA"));
}

void test_dump_round_trip() {
    // A prototype's header survives `string.dump`/`load`: the reloaded function
    // reports the same definition lines, `what` and chunk name.
    CHECK(runs(R"LUA(
local source = 'local function f(x, y)\n'
            .. '  local s = x + y\n'
            .. '  return s\n'
            .. 'end\n'
            .. 'return f'
local f = load(source, '=dumped')()
local before = debug.getinfo(f, 'Su')
local g = load(string.dump(f), '=reloaded', 'b')
local after = debug.getinfo(g, 'Su')
assert(before.linedefined == 1 and before.lastlinedefined == 4)
assert(after.linedefined == before.linedefined, tostring(after.linedefined))
assert(after.lastlinedefined == before.lastlinedefined)
assert(after.what == before.what and after.nparams == before.nparams)
assert(after.isvararg == before.isvararg and after.nups == before.nups)
assert(after.source == before.source and after.source == '=dumped')
assert(g(2, 3) == 5)
return 'ok'
)LUA"));
}

void test_tail_call_is_not_fabricated() {
    // This runtime's lowering has no tail-call form, so no frame is ever
    // entered by one and `istailcall` stays false instead of claiming a flag
    // the interpreter cannot observe.
    CHECK(runs(R"LUA(
local function inner() return debug.getinfo(1, 't') end
local function outer() return inner() end
local i = outer()
assert(i.istailcall == false)
return 'ok'
)LUA"));
}

void test_thread_form_limits() {
    // A function subject is described from its prototype, so the thread only
    // has to be a thread: a dead or fresh coroutine is a valid argument.
    CHECK(runs(R"LUA(
local function f(a, b) return a + b end
local dead = coroutine.create(function() end)
coroutine.resume(dead)
assert(coroutine.status(dead) == 'dead')
local i = debug.getinfo(dead, f, 'Su')
assert(i.what == 'Lua' and i.nparams == 2 and i.nups == 0)
local c = debug.getinfo(coroutine.create(function() end), print, 'S')
assert(c.what == 'C' and c.source == '=[C]')
return 'ok'
)LUA"));
    CHECK(unsupported_with("local co = coroutine.create(function() end)\n"
                           "return debug.getinfo(co, 1, 'S')",
                           "only the running thread"));
    CHECK(unsupported_with("local co = coroutine.create(function() coroutine.yield() end)\n"
                           "coroutine.resume(co)\n"
                           "return debug.getinfo(co, 0, 'S')",
                           "fresh, suspended or dead coroutine"));
    CHECK(unsupported_with("local co = coroutine.create(function() end)\n"
                           "coroutine.resume(co)\n"
                           "return debug.getinfo(co, 1, 'S')",
                           "fresh, suspended or dead coroutine"));
}

void test_without_vm() {
    // A bare `State` has no frames and no prototypes: the library must refuse
    // instead of inventing a C-function description.
    ccamr::State state;
    ccamr::stdlib::register_library(state);
    const ccamr::Value level(std::int64_t{1});
    const ccamr::Value what("S");
    const ccamr::Value args[] = {level, what};
    try {
        ccamr::stdlib::debug::getinfo(state, std::span<const ccamr::Value>(args, 2), {});
        CHECK(false);
    } catch (const ccamr::StateError& error) {
        CHECK(error.kind() == ccamr::ErrorKind::unsupported);
        CHECK(std::string(error.what()).find("__ccamr.debug.getinfo") != std::string::npos);
    }
}

/// The generated tape dispatcher must describe the same stack as the reference
/// dispatcher: run one description program through both and compare.
void test_tape_parity() {
    const char* source =
        "local function f(a, b)\n"
        "  local i = debug.getinfo(1, 'Slun')\n"
        "  return i.what .. '/' .. i.linedefined .. '/' .. i.lastlinedefined .. '/' ..\n"
        "         i.nparams .. '/' .. tostring(i.isvararg) .. '/' .. i.nups .. '/' ..\n"
        "         tostring(i.name) .. '/' .. i.namewhat\n"
        "end\n"
        "local out = {f(1, 2)}\n"
        "out[2] = debug.getinfo(f, 'S').linedefined .. '/' .. debug.getinfo(f, 'S').lastlinedefined\n"
        "out[3] = debug.getinfo(1, 'S').what .. '/' .. debug.getinfo(0, 'n').name .. '/' ..\n"
        "         debug.getinfo(0, 'n').namewhat\n"
        "out[4] = tostring(debug.getinfo(9, 'S')) .. '/' .. tostring(coroutine.isyieldable())\n"
        "local co = coroutine.create(function()\n"
        "  local i = debug.getinfo(1, 'Slnu')\n"
        "  return i.what .. '/' .. i.currentline .. '/' .. tostring(i.name) .. '/' .. i.namewhat\n"
        "end)\n"
        "local ok, value = coroutine.resume(co)\n"
        "out[5] = tostring(ok) .. '/' .. tostring(value)\n"
        "out[6] = tostring(debug.getinfo(co, f, 'S').linedefined)\n"
        "return table.concat(out, ' | ')\n";
    std::string reference;
    std::string tape;
    try {
        const ccamr::Program program = ccamr::compile(source, "@parity.lua");
        ccamr::VM machine;
        reference = as_string(machine.execute(program));
        tape = as_string(ccamr::vmweave::run_tape(program));
    } catch (const ccamr::Error& error) {
        std::fprintf(stderr, "parity probe failed: %s\n", error.what());
        CHECK(false);
        return;
    }
    CHECK(!reference.empty());
    if (reference != tape) std::fprintf(stderr, "reference: %s\ntape: %s\n", reference.c_str(), tape.c_str());
    CHECK(reference == tape);
}

}  // namespace

int main() {
    test_level_form();
    test_names();
    test_function_form();
    test_activelines();
    test_argument_protocol();
    test_native_boundary();
    test_dump_round_trip();
    test_tail_call_is_not_fabricated();
    test_thread_form_limits();
    test_without_vm();
    test_tape_parity();
    if (failures != 0) {
        std::fprintf(stderr, "%d debug.getinfo check(s) failed\n", failures);
        return 1;
    }
    std::printf("debug.getinfo tests passed\n");
    return 0;
}
