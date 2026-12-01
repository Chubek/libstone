// Iterator contract: `next`, `pairs` (honouring `__pairs`), `ipairs` (integer
// keys until the first nil, honouring `__index`), `string.gmatch` (captures,
// position captures, `%b`, malformed patterns) and `utf8.codes` (strict and
// lax). Every iterator is a real function value used by the generic `for`,
// survives `break`, and keeps no host state: the per-loop state is an ordinary
// Lua table or the control variable itself.
#include "ccamr/vm.hpp"

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

using namespace ccamr;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

static std::string show(Value value) {
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}

static std::string text_of(State& state, const char* source) {
    try {
        const Program program = compile(source, state.limits());
        return show(state_execute(state, program));
    } catch (const std::exception& error) {
        return std::string("<error: ") + error.what() + ">";
    }
}

static std::string error_of(State& state, const char* source) {
    try {
        const Program program = compile(source, state.limits());
        (void)state_execute(state, program);
    } catch (const std::exception& error) {
        return error.what();
    }
    return "<no error>";
}

int main() {
    State state;

    // --- string method syntax (shared string metatable) --------------------
    check(text_of(state, "return ('abc'):upper()") == "ABC", "string method call");
    check(text_of(state, "return ('abc'):sub(2)") == "bc", "string.sub as a method");
    check(text_of(state, "return ('a'):byte()") == "97", "string.byte as a method");
    check(text_of(state, "local s = 'hello' return s:len()") == "5", "string.len on a variable");
    check(text_of(state, "return ('ab'):rep(3)") == "ababab", "string.rep with a default separator");
    check(text_of(state, "return ('%d-%d'):format(1, 2)") == "1-2", "string.format as a method");
    check(text_of(state, "return ('abc'):upper():lower()") == "abc", "chained method calls");
    check(text_of(state, "return getmetatable('x').__index == string") == "true",
          "the string metatable indexes the string table itself");

    // --- next / pairs -----------------------------------------------------
    check(text_of(state, "local n = 0 for k, v in pairs({1,2,3}) do n = n + v end return n") == "6",
          "pairs visits every array element");
    check(text_of(state, "local n = 0 for k, v in pairs({a=1,b=2}) do n = n + v end return n") == "3",
          "pairs visits hash elements");
    check(text_of(state, "local n = 0 for k, v in pairs({}) do n = n + 1 end return n") == "0",
          "pairs over an empty table");
    check(text_of(state, "return select('#', pairs({}))") == "3",
          "pairs returns iterator, state and control variable");
    check(text_of(state, "return next({}) == nil") == "true", "next on an empty table is nil");
    check(text_of(state, "local k, v = next({a=1}) return k .. v") == "a1",
          "next returns key and value");
    check(text_of(state, "local t = {a=1} local k = next(t) return next(t, k) == nil") == "true",
          "next after the last key is nil");
    check(text_of(state,
                 "local n = 0 for k, v in pairs({1,2,3}) do n = n + 1 break end return n") == "1",
          "pairs survives an early break");
    check(text_of(state,
                 "local t = setmetatable({}, {__pairs = function(x) return function(_, k) "
                 "if k == nil then return 1, 'one' end end, x, nil end}) "
                 "local s = '' for k, v in pairs(t) do s = s .. k .. v end return s") == "1one",
          "pairs honours __pairs");
    check(error_of(state, "for k in pairs(3) do end").find("table expected") != std::string::npos,
          "pairs on a non-table is an argument error");

    // --- ipairs -----------------------------------------------------------
    check(text_of(state, "local n = 0 for i, v in ipairs({1,2,3}) do n = n + v end return n") == "6",
          "ipairs walks 1..n");
    check(text_of(state, "local n = 0 for i, v in ipairs({1,nil,3}) do n = n + 1 end return n") == "1",
          "ipairs stops at the first nil");
    check(text_of(state, "local n = 0 for i, v in ipairs({}) do n = n + 1 end return n") == "0",
          "ipairs over an empty table");
    check(text_of(state,
                 "local t = setmetatable({}, {__index = function(t, i) if i <= 3 then return "
                 "i * 10 end end}) local n = 0 for i, v in ipairs(t) do n = n + 1 end return n") ==
              "3",
          "ipairs honours __index");
    check(text_of(state, "local n = 0 for i, v in ipairs({1,2,3}) do n = n + 1 break end return n") ==
              "1",
          "ipairs survives an early break");
    check(text_of(state, "local s = '' for i, v in ipairs({5,6}) do s = s .. i .. v end return s") ==
              "1526",
          "ipairs returns index and value");
    check(text_of(state, "local f, s, i = ipairs(3) return type(f) .. type(s) .. type(i)") ==
              "functionnumbernumber",
          "ipairs accepts any value and defers the error to the read");
    check(error_of(state, "for i in ipairs(3) do end").find("attempt to index") != std::string::npos,
          "iterating a non-table raises attempt to index");
    check(text_of(state,
                  "local t = {[math.mininteger] = true}; local f = ipairs(t); "
                  "return f(t, math.maxinteger) == math.mininteger") == "true",
          "the ipairs control index wraps like a Lua integer");
    check(text_of(state,
                  "local i = math.maxinteger; return table.unpack({[i] = 42}, i, i)") == "42",
          "table.unpack accepts a singleton range ending at maxinteger");
    check(error_of(state, "return table.unpack({}, math.mininteger, math.maxinteger)")
              .find("too many results to unpack") != std::string::npos,
          "table.unpack rejects an oversized range spanning both integer extremes");

    // --- string.gmatch ----------------------------------------------------
    check(text_of(state, "local n = 0 for w in ('a b  c'):gmatch('%a+') do n = n + 1 end return n") ==
              "3",
          "gmatch finds every word");
    check(text_of(state,
                 "local s = '' for k, v in ('a=1,b=2'):gmatch('(%w+)=(%w+)') do s = s .. k .. v "
                 "end return s") == "a1b2",
          "gmatch returns captures");
    check(text_of(state, "local s = '' for p in ('ab'):gmatch('()') do s = s .. p .. ',' end return s") ==
              "1,2,3,",
          "gmatch returns position captures");
    check(text_of(state, "local n = 0 for w in ('a(b)c(d)'):gmatch('%b()') do n = n + 1 end return n") ==
              "2",
          "gmatch handles %b");
    check(text_of(state, "local n = 0 for w in ('ab'):gmatch('') do n = n + 1 end return n") == "3",
          "gmatch with an empty pattern");
    check(text_of(state, "local n = 0 for w in ('aaa'):gmatch('a*') do n = n + 1 end return n") ==
              "1",
          "gmatch accepts the whole greedy run once");
    check(text_of(state, "local n = 0 for w in ('aaa'):gmatch('^a') do n = n + 1 end return n") ==
              "0",
          "gmatch does not anchor on '^'");
    check(text_of(state, "local n = 0 for w in ('a b'):gmatch('%a') do n = n + 1 break end return n") ==
              "1",
          "gmatch survives an early break");
    check(text_of(state, "local f, s = ('a'):gmatch('a') return type(f) .. ',' .. type(s)") ==
              "function,nil",
          "gmatch returns a function that captures its own state");
    check(error_of(state, "for w in ('x'):gmatch('%') do end").find("malformed pattern") !=
              std::string::npos,
          "malformed pattern raises Lua's error");
    check(text_of(state,
                 "local s = 0 for k in string.gmatch('10 20 30', '%d+', 3) do s = s + tonumber(k) "
                 "end return s") == "50",
          "gmatch init skips a prefix");
    check(text_of(state,
                 "local n = 0 for _ in string.gmatch('11 21 31', '%w*', 9) do n = n + 1 end "
                 "return n") == "1",
          "gmatch init at the subject end still yields the empty match");
    check(text_of(state,
                 "local n = 0 for _ in string.gmatch('11 21 31', '%w*', 10) do n = n + 1 end "
                 "return n") == "0",
          "gmatch init after the subject end yields nothing");

    // --- utf8.codes -------------------------------------------------------
    check(text_of(state,
                 "local s = '' for p, c in utf8.codes('a\\xC3\\xA9') do s = s .. p .. ':' .. c .. "
                 "' ' end return s") == "1:97 2:233 ",
          "utf8.codes reports byte positions and code points");
    check(text_of(state, "local n = 0 for p, c in utf8.codes('') do n = n + 1 end return n") == "0",
          "utf8.codes over an empty string");
    check(text_of(state, "local n = 0 for p, c in utf8.codes('abc') do n = n + 1 break end return n") ==
              "1",
          "utf8.codes survives an early break");
    check(error_of(state, "for p, c in utf8.codes('\\xff') do end").find("invalid UTF-8 code") !=
              std::string::npos,
          "utf8.codes rejects an invalid byte sequence");
    check(error_of(state, "for p, c in utf8.codes('a\\x80') do end").find("invalid UTF-8 code") !=
              std::string::npos,
          "utf8.codes rejects a stray continuation byte");
    check(error_of(state, "for p, c in utf8.codes('\\xed\\xa0\\x80') do end").find(
              "invalid UTF-8 code") != std::string::npos,
          "strict utf8.codes rejects a surrogate");
    check(text_of(state,
                 "local n = 0 for p, c in utf8.codes('\\xed\\xa0\\x80', true) do n = n + 1 end "
                 "return n") == "1",
          "lax utf8.codes accepts a surrogate");
    check(error_of(state, "utf8.codes('\\x80')").find("invalid UTF-8 code") != std::string::npos,
          "utf8.codes rejects a leading continuation byte at call time");

    // --- no dangling host state ------------------------------------------
    const std::size_t registry_before = state.registry_size();
    const std::size_t globals_before = state.global_count();
    for (int i = 0; i < 40; ++i) {
        check(text_of(state, "local n = 0 for w in ('a b c'):gmatch('%a') do n = n + 1 end return n") ==
                  "3",
              "repeated gmatch loop stays correct");
    }
    check(state.registry_size() == registry_before, "iteration leaves no registry entries");
    check(state.global_count() == globals_before, "iteration leaves no globals");

    if (failures != 0) {
        std::fprintf(stderr, "stdlib_iter tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("stdlib_iter tests passed\n");
    return 0;
}
