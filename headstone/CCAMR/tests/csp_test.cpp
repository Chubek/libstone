// CSP: bounded buffered/unbuffered channels, send/recv/close, Go-like
// poll/select, cooperative fibers over the VM coroutines (spawn/yield/join),
// the scheduler driver, the functools pmap seam, and the reusable C++ API.
#include "ccamr/ccamr.hpp"

#include <cstdio>
#include <string>
#include <vector>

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
        std::fprintf(stderr, "unexpected error (line %zu): %s\n",
                     error.where().begin.line, error.what());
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

void test_buffered_channel() {
    CHECK(runs(R"LUA(
local ch = csp.channel(2)
assert(csp.send(ch, 'a') == true)
assert(csp.send(ch, 'b') == true)
assert(csp.try_send(ch, 'c') == false)
local v, ok = csp.recv(ch)
assert(v == 'a' and ok == true)
v, ok = csp.try_recv(ch)
assert(v == 'b' and ok == true)
v, ok = csp.try_recv(ch)
assert(v == nil and ok == false)
assert(csp.close(ch) == true)
assert(csp.close(ch) == false)
assert(csp.is_closed(ch) == true)
local sent, why = csp.send(ch, 'x')
assert(sent == false and why == 'closed')
return 'ok'
)LUA"));
}

void test_unbuffered_producer_consumer() {
    CHECK(runs(R"LUA(
local ch = csp.channel()
local got = {}
local producer = function()
  for i = 1, 3 do assert(csp.send(ch, i) == true) end
  csp.close(ch)
  return 'produced'
end
local consumer = function()
  while true do
    local v, ok = csp.recv(ch)
    if not ok then break end
    got[#got + 1] = v
  end
  return #got
end
local results = csp.run(producer, consumer)
assert(#got == 3 and got[1] == 1 and got[2] == 2 and got[3] == 3)
assert(results[1].ok == true and results[1][1] == 'produced')
assert(results[2].ok == true and results[2][1] == 3)
return 'ok'
)LUA"));
}

void test_poll_select() {
    CHECK(runs(R"LUA(
local a, b = csp.channel(1), csp.channel(1)
assert(csp.send(a, 'x'))
local i, v, ok = csp.poll({{channel=a, op='recv'}, {channel=b, op='recv'}})
assert(i == 1 and v == 'x' and ok == true)
assert(csp.poll({{channel=a, op='recv'}}, {default=true}) == 0)
assert(csp.poll({{channel=a, op='recv'}}, true) == 0)

local ch1, ch2 = csp.channel(), csp.channel(1)
local seen = {}
local p1 = function() csp.send(ch1, 'one'); return 'p1' end
local p2 = function() csp.send(ch2, 'two'); return 'p2' end
local sel = function()
  local idx, value = csp.poll({{channel=ch1, op='recv'}, {channel=ch2, op='recv'}})
  seen[#seen + 1] = idx .. ':' .. value
  return idx
end
local results = csp.run(p1, p2, sel)
assert(seen[1] == '1:one')
assert(results[3][1] == 1)
return 'ok'
)LUA"));
}

void test_spawn_yield_join() {
    CHECK(runs(R"LUA(
local order = {}
local child = function()
  order[#order + 1] = 'child-start'
  csp.yield()
  order[#order + 1] = 'child-end'
  return 'child-result'
end
local parent = function()
  local t = csp.spawn(child)
  order[#order + 1] = 'spawned'
  local r = csp.join(t)
  order[#order + 1] = 'joined:' .. r
  return 'parent-done'
end
local results = csp.run(parent)
assert(order[1] == 'child-start')
assert(order[2] == 'spawned')
assert(order[3] == 'child-end')
assert(order[4] == 'joined:child-result')
assert(results[1].ok == true and results[1][1] == 'parent-done')
return 'ok'
)LUA"));
}

void test_close_wakes_waiters() {
    CHECK(runs(R"LUA(
local ch = csp.channel()
local got = {}
local sender = function()
  local ok, why = csp.send(ch, 'x')
  got[1], got[2] = ok, why
end
local closer = function() csp.close(ch) end
csp.run(sender, closer)
assert(got[1] == false and got[2] == 'closed')

local ch2 = csp.channel()
local recv_result
local receiver = function()
  local v, ok = csp.recv(ch2)
  recv_result = {v, ok}
end
local closer2 = function() csp.close(ch2) end
csp.run(receiver, closer2)
assert(recv_result[1] == nil and recv_result[2] == false)
return 'ok'
)LUA"));
}

void test_deadlock_and_errors() {
    CHECK(fails_with(R"LUA(
local ch = csp.channel()
csp.run(function() csp.recv(ch) end)
)LUA", "deadlock"));
    CHECK(fails_with("return csp.send(csp.channel(), 1)", "would block"));
    CHECK(fails_with("return csp.recv(csp.channel())", "would block"));
    CHECK(fails_with("return csp.channel(-1)", "non-negative"));
    CHECK(fails_with("return csp.poll({})", "at least one operation"));
}

void test_functools_pmap_seam() {
    CHECK(runs(R"LUA(
local out = functools.pmap(function(x) return x * 10 end, {1, 2, 3}, 2, true)
assert(out.n == 3 and out[1] == 10 and out[2] == 20 and out[3] == 30)
local unordered = functools.pmap_unordered(function(x) return x + 1 end, {1, 2, 3}, 0, false)
assert(unordered.n == 3 and unordered[1] == 2 and unordered[2] == 3 and unordered[3] == 4)
local ok, err = pcall(function()
  functools.pmap(function(x) if x == 2 then error('boom') end return x end, {1, 2, 3}, 1, true)
end)
assert(ok == false and tostring(err):find('boom') ~= nil)
return 'ok'
)LUA"));
}

void test_cpp_api() {
    ccamr::State state;
    auto exec = ccamr::run_retained(state, "return function(x) return x * 2, x + 1 end");
    CHECK(exec.valid());
    CHECK(ccamr::is_function(exec.value()));

    std::vector<ccamr::stdlib::csp::Call> calls;
    for (int i = 1; i <= 4; ++i)
        calls.push_back(ccamr::stdlib::csp::Call{exec.value(), {ccamr::Value(i)}});
    const ccamr::Value results =
        ccamr::stdlib::csp::run_calls(state, calls, ccamr::Span{});
    ccamr::Table* table = ccamr::table_of(results);
    CHECK(table != nullptr);
    if (table != nullptr) {
        for (int i = 1; i <= 4; ++i) {
            ccamr::Table* entry = ccamr::table_of(table->raw_get_int(i));
            CHECK(entry != nullptr);
            if (entry == nullptr) continue;
            CHECK(entry->raw_get(ccamr::Value("ok")).truthy());
            const ccamr::Value count = entry->raw_get(ccamr::Value("n"));
            CHECK(count.as_integer() != nullptr && *count.as_integer() == 2);
            const ccamr::Value doubled = entry->raw_get_int(1);
            const ccamr::Value incremented = entry->raw_get_int(2);
            CHECK(doubled.as_integer() != nullptr && *doubled.as_integer() == i * 2);
            CHECK(incremented.as_integer() != nullptr && *incremented.as_integer() == i + 1);
        }
    }

    std::vector<ccamr::Value> items;
    for (int i = 1; i <= 3; ++i) items.push_back(ccamr::Value(i));
    const ccamr::Value mapped = ccamr::stdlib::csp::parallel_map(
        state, exec.value(), std::span<const ccamr::Value>(items.data(), items.size()),
        ccamr::Span{});
    ccamr::Table* mapped_table = ccamr::table_of(mapped);
    CHECK(mapped_table != nullptr);
    if (mapped_table != nullptr) {
        for (int i = 1; i <= 3; ++i) {
            ccamr::Table* entry = ccamr::table_of(mapped_table->raw_get_int(i));
            CHECK(entry != nullptr);
            if (entry == nullptr) continue;
            CHECK(entry->raw_get(ccamr::Value("ok")).truthy());
            const ccamr::Value doubled = entry->raw_get_int(1);
            CHECK(doubled.as_integer() != nullptr && *doubled.as_integer() == i * 2);
        }
    }
}

void test_bare_state_is_unsupported() {
    ccamr::State bare;
    bool unsupported = false;
    try {
        (void)ccamr::stdlib::csp::run_calls(bare, {}, ccamr::Span{});
    } catch (const ccamr::StateError& error) {
        unsupported = error.kind() == ccamr::ErrorKind::unsupported;
    }
    CHECK(unsupported);

    std::size_t added = 0;
    try {
        added = ccamr::stdlib::csp::register_library(bare);
    } catch (...) {
        CHECK(false);
    }
    CHECK(added > 0);
    CHECK(bare.find_function("csp.channel") != nullptr);
    CHECK(bare.find_multi_function("__ccamr.csp.parallel_map") != nullptr);
}

}  // namespace

int main() {
    test_buffered_channel();
    test_unbuffered_producer_consumer();
    test_poll_select();
    test_spawn_yield_join();
    test_close_wakes_waiters();
    test_deadlock_and_errors();
    test_functools_pmap_seam();
    test_cpp_api();
    test_bare_state_is_unsupported();
    if (failures != 0) {
        std::fprintf(stderr, "%d CSP test(s) failed\n", failures);
        return 1;
    }
    std::printf("csp tests passed\n");
    return 0;
}
