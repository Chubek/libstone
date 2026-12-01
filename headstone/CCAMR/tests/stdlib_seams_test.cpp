// Library <=> VM seams: `string.gsub` function replacements, `table.sort`
// function comparators and the retained-result transport (`run_retained`).
// Standalone; plain checks, no framework.
#include "ccamr/vm.hpp"

#include <cstdint>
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

static bool integer_is(const Value& value, std::int64_t expected) {
    const std::int64_t* number = value.as_integer();
    return number != nullptr && *number == expected;
}

int main() {
    // --- string.gsub with function replacements -----------------------------
    expect("gsub function returns a string",
           "local s, n = string.gsub('abc', '%a', function(c) return c:upper() end)\n"
           "return s .. '|' .. tostring(n)\n",
           "ABC|3");
    expect("gsub function returning nil keeps the match",
           "local s, n = string.gsub('abc', '%a', function() return nil end)\n"
           "return s .. '|' .. tostring(n)\n",
           "abc|3");
    expect("gsub function returning false keeps the match",
           "local s, n = string.gsub('abc', '%a', function() return false end)\n"
           "return s .. '|' .. tostring(n)\n",
           "abc|3");
    expect("gsub function returning a number is converted",
           "local s, n = string.gsub('abc', '%a', function() return 7 end)\n"
           "return s .. '|' .. tostring(n)\n",
           "777|3");
    expect("gsub function uses only its first result",
           "local s, n = string.gsub('abc', '%a', function(c) return c:upper(), 'ignored' end)\n"
           "return s .. '|' .. tostring(n)\n",
           "ABC|3");
    expect("gsub function receives captures",
           "local s = string.gsub('a1b2', '(%a)(%d)', function(a, b) return b .. a end)\n"
           "return s\n",
           "1a2b");
    expect("gsub function receives the whole match without captures",
           "local seen = {}\n"
           "string.gsub('hi', '%a+', function(m) seen[#seen + 1] = m; return m end)\n"
           "return table.concat(seen, ',')\n",
           "hi");
    expect("gsub function returning a table is an explicit error",
           "local ok, e = pcall(string.gsub, 'abc', '%a', function() return {} end)\n"
           "return tostring(ok) .. '|' .. tostring(e:find('invalid replacement value') ~= nil)\n",
           "false|true");
    expect("gsub function errors propagate and keep the position",
           "local ok, e = pcall(function()\n"
           "  return string.gsub('abc', '%a', function() error('replacement boom') end)\n"
           "end)\n"
           "return tostring(ok) .. '|' .. tostring(e:gsub('.*: ', ''))\n",
           "false|replacement boom");
    expect("gsub still accepts a table replacement",
           "local map = {a = 'A', b = 'B'}\n"
           "return (string.gsub('ab', '%a', map))\n",
           "AB");
    // The callback seam is a native C frame: a yield cannot suspend it and is
    // refused explicitly (the coroutine must not be left corrupt).
    expect("gsub replacement cannot yield across the library seam",
           "local co = coroutine.create(function()\n"
           "  local ok, e = pcall(function()\n"
           "    string.gsub('a', '%a', function() coroutine.yield() end)\n"
           "  end)\n"
            "  return tostring(ok) .. '|' .. (e:gsub('^.-: ', ''))\n"
           "end)\n"
           "local resumed, body = coroutine.resume(co)\n"
           "return tostring(resumed) .. '|' .. body\n",
            "true|false|attempt to yield across a C-call boundary");

    // --- table.sort with function comparators -------------------------------
    expect("sort comparator descending",
           "local t = {3, 1, 2}\n"
           "table.sort(t, function(a, b) return a > b end)\n"
           "return table.concat(t, ',')\n",
           "3,2,1");
    expect("sort comparator is stable for equal keys",
           "local t = {}\n"
           "for _, k in ipairs{'a', 'b', 'a', 'b'} do t[#t + 1] = {k = k, id = #t + 1} end\n"
           "table.sort(t, function(x, y) return x.k < y.k end)\n"
           "local ids = {}\n"
           "for i, item in ipairs(t) do ids[i] = tostring(item.id) end\n"
           "return table.concat(ids, ',')\n",
           "1,3,2,4");
    expect("sort comparator accepts truthy values and nil",
           "local t = {3, 1, 2}\n"
           "table.sort(t, function(a, b) if a < b then return 0 end end)\n"
           "return table.concat(t, ',')\n",
           "1,2,3");
    expect("sort comparator errors propagate",
           "local ok, e = pcall(table.sort, {3, 1, 2}, function() error('compare boom') end)\n"
           "return tostring(ok) .. '|' .. tostring(e:gsub('.*: ', ''))\n",
           "false|compare boom");
    expect("sort non-function comparator is an argument error",
           "local ok, e = pcall(table.sort, {2, 1}, 42)\n"
           "return tostring(ok) .. '|' .. tostring(e)\n",
           "false|bad argument #2 to 'table.sort' (function expected, got number)");
    expect("sort callable table is still refused (Lua 5.4 checks function)",
           "local cmp = setmetatable({}, {__call = function(_, a, b) return a < b end})\n"
           "local ok, e = pcall(table.sort, {2, 1}, cmp)\n"
           "return tostring(ok) .. '|' .. tostring(e)\n",
           "false|bad argument #2 to 'table.sort' (function expected, got table)");
    expect("sort without a comparator is unchanged",
           "local t = {3, 1, 2}; table.sort(t); return table.concat(t, ',')\n",
           "1,2,3");
    expect("table.insert honours a non-integer __len",
           "local t = setmetatable({}, {__len = function() return 'abc' end})\n"
           "local ok, e = pcall(table.insert, t, 1)\n"
           "return tostring(ok) .. '|' .. tostring(e:find('object length is not an integer') ~= nil)\n",
           "false|true");
    expect("table.unpack uses __len as the default last index",
           "local t = setmetatable({10, 20, 30, 40}, {__len = function() return 2 end})\n"
           "return table.concat({table.unpack(t)}, ',')\n",
           "10,20");
    expect("sort comparator cannot yield across the library seam",
           "local co = coroutine.create(function()\n"
           "  local ok, e = pcall(table.sort, {2, 1}, function(a, b)\n"
           "    coroutine.yield()\n"
           "    return a < b\n"
           "  end)\n"
            "  return tostring(ok) .. '|' .. (e:gsub('^.-: ', ''))\n"
           "end)\n"
           "local resumed, body = coroutine.resume(co)\n"
           "return tostring(resumed) .. '|' .. body\n",
            "true|false|attempt to yield across a C-call boundary");

    // --- retained object results (run_retained/ExecResult) ------------------
    {
        // `run` keeps its frozen Value return type and must still decay.
        check(run("local t = {1, 2, 3}; return t").is_nil(),
              "run() still decays object results to nil", __LINE__);

        ExecResult table = run_retained("local t = {1, 2, 3}; return t");
        CHECK(table.valid());
        CHECK(std::string_view(table.value().type()) == "table");
        CHECK(integer_is(table.get(Value(std::int64_t{2})), 2));
        CHECK(integer_is(table.get_field("1"), 1) == false);  // string key "1" != [1]
        table.get(Value(std::int64_t{3})).as_integer() != nullptr
            ? check(integer_is(table.get(Value(std::int64_t{3})), 3), "retained table[3]", __LINE__)
            : check(false, "retained table[3]", __LINE__);
        CHECK(table.heap() != nullptr);

        // A retained closure keeps its upvalues and its whole heap alive; calls
        // are ordered explicitly so the accumulator is deterministic.
        ExecResult counter = run_retained("local n = 0; return function(x) n = n + x; return n end");
        CHECK(std::string_view(counter.value().type()) == "function");
        Value first = counter.call({Value(std::int64_t{5})});
        CHECK(integer_is(first, 5));
        CHECK(first.storage().index() == counter.last_call_result().storage().index());
        Value second = counter.call({Value(std::int64_t{2})});
        CHECK(integer_is(second, 7));

        // The closure closes over the returned table, forces a full collection
        // and reads the field again: the handle rooted the heap, no dangling
        // Object*.
        ExecResult closure_and_table = run_retained(
            "local t = {answer = 42}\n"
            "return function()\n"
            "  collectgarbage('collect')\n"
            "  return t.answer\n"
            "end\n");
        Value answer = closure_and_table.call();
        CHECK(integer_is(answer, 42));
        // Moving the handle transfers the keep-alive without copying the heap.
        ExecResult moved = std::move(closure_and_table);
        CHECK(moved.valid());
        CHECK(!closure_and_table.valid());
        CHECK(integer_is(moved.call(), 42));
        // Move-assignment releases the old heap before adopting the new one.
        ExecResult target = run_retained("return {z = 1}");
        target = std::move(moved);
        CHECK(target.valid());
        CHECK(!moved.valid());
        CHECK(integer_is(target.call(), 42));
    }
    {
        // Borrowed state: the state must outlive the handle; it does here.
        State state;
        Program program = compile("return {tag = 'borrowed'}", state.limits());
        ExecResult borrowed = state_execute_retained(state, program);
        std::string tag;
        CHECK(value_tostring(borrowed.get_field("tag"), tag));
        CHECK(tag == "borrowed");

        // VM::execute_retained with an explicit state and limits.
        Program again = compile("local n = 1; return function() n = n + 1; return n end",
                                state.limits());
        ExecResult closure = VM(state.limits()).execute_retained(state, again);
        CHECK(integer_is(closure.call(), 2));
        CHECK(integer_is(closure.call(), 3));
    }

    if (failures != 0) {
        std::fprintf(stderr, "%d stdlib-seam check(s) failed\n", failures);
        return 1;
    }
    std::printf("stdlib_seams tests passed\n");
    return 0;
}
