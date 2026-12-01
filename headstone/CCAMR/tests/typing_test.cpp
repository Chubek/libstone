/// @file typing_test.cpp
/// @implstring Exercise Lua-facing type terms, explicit callbacks and the
/// binary arrow in both executable VM dispatch modes.
#include "ccamr/vm.hpp"
#include "ccamr/vmweave_runtime.hpp"

#include <cstdio>
#include <string_view>

namespace {

bool run_case(std::string_view name, std::string_view source) {
    try {
        const ccamr::Program program = ccamr::compile(source);
        const ccamr::Value reference = ccamr::run(source);
        const ccamr::Value tape = ccamr::vmweave::run_tape(program);
        if (reference.is_boolean() && reference.truthy() && tape.is_boolean() && tape.truthy())
            return true;
        std::fprintf(stderr, "%.*s: expected true from both implementations\n",
                     static_cast<int>(name.size()), name.data());
    } catch (const ccamr::Error& error) {
        std::fprintf(stderr, "%.*s: %s\n", static_cast<int>(name.size()), name.data(), error.what());
    }
    return false;
}

}  // namespace

int main() {
    bool ok = run_case("terms", R"lua(
        local t = typing
        local int, float = t.lookup("Int64"), t.lookup("Float64")
        local num, str = t.lookup("Number"), t.lookup("String")
        local pair = t.NewTerm("Pair")
        assert(type(pair) == "userdata")
        assert(pair == t.lookup("Pair") and pair == t.NewTerm("Pair"))
        assert(t.lookup("NotRegistered") == nil)
        assert(t.is_subtype(int, num) and not t.is_subtype(num, int))
        assert(t.is_subtype(t.lookup("Callable"), t.lookup("Closure")))
        assert(not t.is_subtype(t.lookup("Closure"), t.lookup("Callable")))
        assert(t.is_subtype(t.join(int, float), num))
        assert(t.is_subtype(int | float, num))
        assert(t.is_subtype(t.meet(int, str), t.lookup("Never")))
        assert(t.is_subtype(int & str, t.lookup("Never")))
        assert(t.is_subtype(t.arrow(num, int), int -> num))
        assert(not t.is_subtype(int -> num, num -> int))
        assert(t.is_subtype(int -> num -> str, int -> (num -> str)))
        assert(not t.is_subtype(int -> num -> str, (int -> num) -> str))
        assert(t.is_subtype(int | float -> str, num -> str))
        assert((4 | 2) == 6 and (7 & 2) == 2 and 9- -3 == 12)
        assert(not pcall(t.NewTerm, "not a type name"))
        assert(not pcall(t.NewTerm, "Int64", function() end))
        assert(not pcall(t.join, {}, int))
        return true
    )lua");
    ok = run_case("arrow metamethod", R"lua(
        local left = setmetatable({}, {__arrow = function(l, r) return l.tag .. r end})
        local right = setmetatable({}, {__arrow = function(l, r) return l .. r.tag end})
        left.tag, right.tag = "left", "right"
        assert((left -> "!") == "left!")
        assert(("!" -> right) == "!right")
        assert(not pcall(function() return 1 -> 2 end))
        return true
    )lua") && ok;
    ok = run_case("callbacks and GC", R"lua(
        local count = 0
        do
            local kept = {value = 42}
            local term = typing.NewTerm("Custom", function(input)
                count = count + 1
                collectgarbage("collect")
                if input == nil then error(kept, 0) end
                return kept, nil, input
            end)
            assert(typing.is_subtype(term, term | typing.lookup("String")))
            assert(typing.is_subtype(term -> term, term -> term))
            assert(count == 0)
        end
        collectgarbage("collect")
        local term = typing.lookup("Custom")
        local a, b, c = typing.call(term, 10)
        assert(a.value == 42 and b == nil and c == 10)
        local d, e, f = term(20)
        assert(d == a and e == nil and f == 20)
        local success, err = pcall(typing.call, term)
        assert(not success and err == a)
        assert(not pcall(typing.call, term | term, "unused"))
        assert(not pcall(typing.NewTerm, "Custom", function() end))
        return count == 3
    )lua") && ok;

    ccamr::State state;
    if (!ccamr::run(state, "return typing.NewTerm('PerVM') ~= nil").truthy() ||
        !ccamr::run(state, R"lua(
            return typing.lookup('PerVM') == nil and __ccamr['typing.registry'] == nil
        )lua").truthy()) {
        std::fputs("typing registry leaked between VMs\n", stderr);
        ok = false;
    }
    return ok ? 0 : 1;
}
