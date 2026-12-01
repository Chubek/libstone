// Coroutine semantics: full result lists in both directions, wrap, status,
// isyieldable, close (including __close), error values, per-coroutine limits
// and release of dead-coroutine stacks from the collector.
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
        std::fprintf(stderr, "unexpected error (line %zu): %s\n", error.where().begin.line, error.what());
        return false;
    }
}

bool fails_with(const char* source, const char* needle) {
    try {
        (void)ccamr::run(source);
    } catch (const ccamr::Error& error) {
        return std::string(error.what()).find(needle) != std::string::npos;
    }
    return false;
}

void test_resume_result_lists() {
    CHECK(runs(R"LUA(
local co; co = coroutine.create(function(a, b)
  local x, y, z = coroutine.yield(a + b, 'second', nil)
  assert(x == 10 and y == 20 and z == nil)
  return 'r1', 'r2', 3
end)
local ok, v1, v2, v3 = coroutine.resume(co, 1, 2)
assert(ok == true and v1 == 3 and v2 == 'second' and v3 == nil)
local t = {coroutine.resume(co, 10, 20, nil)}
assert(#t == 4 and t[1] == true and t[2] == 'r1' and t[3] == 'r2' and t[4] == 3)
assert(coroutine.status(co) == 'dead')
return 'ok'
)LUA"));
}

void test_many_return_values() {
    CHECK(runs(R"LUA(
local co = coroutine.create(function()
  return 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12
end)
local out = {coroutine.resume(co)}
assert(#out == 13 and out[1] == true)
for i = 1, 12 do assert(out[i + 1] == i) end
local co2 = coroutine.create(function(...) return ... end)
local packed = {coroutine.resume(co2, 'a', 'b', 'c', 'd')}
assert(#packed == 5 and packed[2] == 'a' and packed[5] == 'd')
return 'ok'
)LUA"));
}

void test_wrap() {
    CHECK(runs(R"LUA(
local w = coroutine.wrap(function(a, b)
  local x, y = coroutine.yield(a + b, a * b)
  return x .. y, 'tail'
end)
local sum, product = w(2, 3)
assert(sum == 5 and product == 6)
local joined, tail = w('x', 'y')
assert(joined == 'xy' and tail == 'tail')
local ok, err = pcall(w)
assert(ok == false and type(err) == 'string')
assert(err:find('cannot resume dead coroutine') ~= nil)
local w2 = coroutine.wrap(function() error({code = 7}) end)
local pok, object = pcall(w2)
assert(pok == false and type(object) == 'table' and object.code == 7)
return 'ok'
)LUA"));
    CHECK(fails_with("return coroutine.wrap(1)", "function expected"));
    CHECK(fails_with("local t = setmetatable({}, {__call = function() end}); "
                     "return coroutine.wrap(t)",
                     "function expected"));
}

void test_status_transitions_and_running() {
    CHECK(runs(R"LUA(
local main, is_main = coroutine.running()
assert(type(main) == 'thread' and is_main == true)
assert(coroutine.status(main) == 'running')
assert(coroutine.isyieldable() == false)
local outer
outer = coroutine.create(function()
  assert(coroutine.status(outer) == 'running')
  assert(coroutine.isyieldable() == true)
  assert(coroutine.running() == outer)
  local inner; inner = coroutine.create(function()
    assert(coroutine.status(outer) == 'normal')
    assert(coroutine.status(main) == 'normal')
    assert(coroutine.status(inner) == 'running')
    coroutine.yield('inner-yield')
    return 'inner-return'
  end)
  assert(coroutine.status(inner) == 'suspended')
  local iok, value = coroutine.resume(inner)
  assert(iok and value == 'inner-yield')
  assert(coroutine.status(inner) == 'suspended')
  assert(coroutine.status(outer) == 'running')
  local iok2, value2 = coroutine.resume(inner)
  assert(iok2 and value2 == 'inner-return')
  assert(coroutine.status(inner) == 'dead')
  coroutine.yield('outer-yield')
  return 'outer-return'
end)
assert(coroutine.status(outer) == 'suspended')
local ok, value = coroutine.resume(outer)
assert(ok and value == 'outer-yield')
assert(coroutine.status(outer) == 'suspended')
local ok2, value2 = coroutine.resume(outer)
assert(ok2 and value2 == 'outer-return')
assert(coroutine.status(outer) == 'dead')
assert(coroutine.status(main) == 'running')
return 'ok'
)LUA"));
    CHECK(fails_with("coroutine.resume(5)", "thread expected"));
    CHECK(fails_with("coroutine.status(5)", "thread expected"));
    CHECK(fails_with("coroutine.close(5)", "thread expected"));
    CHECK(fails_with("return coroutine.close(coroutine.running())",
                     "cannot close a running coroutine"));
}

void test_isyieldable_argument() {
    // Lua 5.4 `coroutine.isyieldable([co])`: no argument asks about the caller,
    // but every present argument must be a thread -- nil included -- and a
    // thread argument reports that thread's own state.
    CHECK(runs(R"LUA(
local main = coroutine.running()
assert(coroutine.isyieldable() == false)
assert(coroutine.isyieldable(main) == false)
local fresh = coroutine.create(function() coroutine.yield() end)
assert(coroutine.status(fresh) == 'suspended')
assert(coroutine.isyieldable(fresh) == true)
assert(coroutine.resume(fresh))
assert(coroutine.isyieldable(fresh) == true)
assert(coroutine.resume(fresh))
assert(coroutine.status(fresh) == 'dead')
assert(coroutine.isyieldable(fresh) == true, 'a dead coroutine has no C boundary')
assert(coroutine.isyieldable(fresh, 'surplus') == true)
local co = coroutine.create(function()
  assert(coroutine.isyieldable() == true)
  assert(coroutine.isyieldable(coroutine.running()) == true)
  assert(coroutine.isyieldable(main) == false)
  local seen
  table.sort({2, 1}, function(a, b) seen = coroutine.isyieldable() return a < b end)
  assert(seen == false, 'a native callback is not a yield point')
  assert(coroutine.isyieldable() == true)
end)
assert(coroutine.resume(co))
return 'ok'
)LUA"));
    // An explicit non-thread argument is an error. A direct call carries the
    // `chunk:line:` prefix and the name the calling instruction used; a value
    // handed to pcall has neither.
    CHECK(runs(R"LUA(
local patterns = {
  {nil, 'nil'}, {'x', 'string'}, {2.5, 'number'}, {{}, 'table'}, {false, 'boolean'},
}
for _, case in ipairs(patterns) do
  local ok, err = pcall(function() return coroutine.isyieldable(case[1]) end)
  assert(ok == false)
  local prefix, line, fname, why =
    err:match('^(.-):(%d+): bad argument #1 to \'(.+)\' %((.-)%)$')
  assert(prefix ~= nil and tonumber(line) ~= nil, err)
  assert(fname == 'isyieldable' and why == 'thread expected, got ' .. case[2], err)
end
local ok, err = pcall(coroutine.isyieldable, nil)
assert(ok == false)
assert(err == "bad argument #1 to 'coroutine.isyieldable' (thread expected, got nil)", err)
local ok2, err2 = pcall(coroutine.isyieldable, 'x')
assert(ok2 == false)
assert(err2 == "bad argument #1 to 'coroutine.isyieldable' (thread expected, got string)", err2)
return 'ok'
)LUA"));
    CHECK(fails_with("return coroutine.isyieldable(nil)", "thread expected, got nil"));
}

void test_close() {
    CHECK(runs(R"LUA(
local log = {}
local co = coroutine.create(function()
  local a <close> = setmetatable({}, {__close = function(_, e)
    assert(e == nil)
    log[#log + 1] = 'a'
  end})
  coroutine.yield('parked')
  error('unreachable')
end)
local ok, value = coroutine.resume(co)
assert(ok and value == 'parked' and #log == 0)
assert(coroutine.status(co) == 'suspended')
assert(coroutine.close(co) == true)
assert(#log == 1 and log[1] == 'a')
assert(coroutine.status(co) == 'dead')
assert(coroutine.close(co) == true)
local normal = coroutine.create(function() return 1 end)
assert(coroutine.resume(normal))
assert(coroutine.close(normal) == true)
local bad = coroutine.create(function() error('close-me') end)
local bok, berr = coroutine.resume(bad)
assert(bok == false and type(berr) == 'string' and berr:find('close-me', 1, true) ~= nil)
local cok, cerr = coroutine.close(bad)
assert(cok == false and cerr == berr)
local cok2, cerr2 = coroutine.close(bad)
assert(cok2 == false and cerr2 == berr)
local handler_fails = coroutine.create(function()
  local x <close> = setmetatable({}, {__close = function() error('close-boom') end})
  coroutine.yield()
end)
assert(coroutine.resume(handler_fails))
local hok, herr = coroutine.close(handler_fails)
assert(hok == false and tostring(herr):find('close-boom', 1, true) ~= nil)
assert(coroutine.status(handler_fails) == 'dead')
return 'ok'
)LUA"));
}

void test_error_objects_and_yield_seam() {
    CHECK(runs(R"LUA(
local object = {kind = 'table-error'}
local co = coroutine.create(function() error(object) end)
local ok, err = coroutine.resume(co)
assert(ok == false and err == object)
local co2 = coroutine.create(function() error(nil) end)
local ok2, err2 = coroutine.resume(co2)
assert(ok2 == false and err2 == nil)
local co3 = coroutine.create(function()
  local okc, a, b = pcall(function()
    assert(coroutine.isyieldable() == true)
    local x = coroutine.yield(1)
    return x, 2
  end)
  assert(okc == true and a == 'back' and b == 2)
  assert(coroutine.isyieldable() == true)
  return 'continued'
end)
local ok3, value3 = coroutine.resume(co3)
assert(ok3 and value3 == 1)
local ok4, value4 = coroutine.resume(co3, 'back')
assert(ok4 and value4 == 'continued')
return 'ok'
)LUA"));
}

void test_gc_releases_dead_stacks() {
    CHECK(runs(R"LUA(
local weak = setmetatable({}, {__mode = 'v'})
local suspended = coroutine.create(function()
  local a = {}
  local b = {a = a}
  a.b = b
  weak.suspended = a
  coroutine.yield()
end)
assert(coroutine.resume(suspended))
collectgarbage('collect')
assert(weak.suspended ~= nil, 'suspended stack must stay rooted')
assert(coroutine.close(suspended))
collectgarbage('collect')
assert(weak.suspended == nil, 'closed stack must release its cycle')
local finished = coroutine.create(function()
  local a = {}
  local b = {a = a}
  a.b = b
  weak.finished = a
end)
assert(coroutine.resume(finished))
assert(coroutine.status(finished) == 'dead')
collectgarbage('collect')
assert(weak.finished == nil, 'dead stack must release its cycle')
return 'ok'
)LUA"));
}

void test_suspended_thread_reachability() {
    CHECK(runs(R"LUA(
local finalized = 0
local mt = {__gc = function() finalized = finalized + 1 end}
local function body()
  local cycle = setmetatable({coroutine.running()}, mt)
  coroutine.yield()
  assert(cycle[1] == coroutine.running())
end
do
  local abandoned = coroutine.create(body)
  assert(coroutine.resume(abandoned))
end
local resume = coroutine.wrap(body)
resume()
collectgarbage()
assert(finalized == 1)
resume()
collectgarbage()
assert(finalized == 2)
local weak = setmetatable({}, {__mode = 'v'})
local function suspend()
  local co = coroutine.create(function()
    local data = {n = 42}
    coroutine.yield(function() return data.n end)
  end)
  weak[1] = co
  local ok, f = coroutine.resume(co)
  assert(ok)
  return f
end
local read = suspend()
collectgarbage()
assert(weak[1] == nil and read() == 42)
return 'ok'
)LUA"));
}

void test_per_coroutine_budget() {
    // The coroutine and the main chunk each get their own instruction budget;
    // a shared counter would exceed the 1200-instruction ceiling.
    ccamr::Limits limits;
    limits.instructions = 1200;
    const char* source = R"LUA(
local co = coroutine.create(function()
  local n = 0
  for i = 1, 30 do n = n + i end
  coroutine.yield(n)
  for i = 1, 30 do n = n + i end
  return n
end)
local ok, first = coroutine.resume(co)
assert(ok and first == 465)
local ok2, second = coroutine.resume(co)
assert(ok2 and second == 930)
local n = 0
for i = 1, 30 do n = n + i end
assert(n == 465)
return 'ok'
)LUA";
    try {
        CHECK(as_string(ccamr::run(source, limits)) == "ok");
    } catch (const ccamr::Error& error) {
        std::fprintf(stderr, "per-coroutine budget error (line %zu): %s\n", error.where().begin.line, error.what());
        CHECK(false);
    }
}

}  // namespace

int main() {
    test_resume_result_lists();
    test_many_return_values();
    test_wrap();
    test_status_transitions_and_running();
    test_isyieldable_argument();
    test_close();
    test_error_objects_and_yield_seam();
    test_gc_releases_dead_stacks();
    test_suspended_thread_reachability();
    test_per_coroutine_budget();
    if (failures != 0) {
        std::fprintf(stderr, "%d coroutine check(s) failed\n", failures);
        return 1;
    }
    std::printf("coroutine tests passed\n");
    return 0;
}
