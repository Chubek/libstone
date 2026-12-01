#include "ccamr/parser.hpp"
#include "ccamr/type_check.hpp"

#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

namespace {

int failures = 0;

void expect(bool success, std::string_view message) {
    if (success) return;
    std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(message.size()), message.data());
    ++failures;
}

ccamr::TypeTerm type(std::string_view spelling) {
    auto chunk = ccamr::parse("local x: " + std::string(spelling));
    auto& decl = chunk.body.statements.front()->get<ccamr::LocalStmt>()->names.front();
    return std::move(*decl.type_hint);
}

void subtype(std::string_view lhs, std::string_view rhs, bool expected = true) {
    const auto message = std::string(lhs) + " <: " + std::string(rhs);
    try {
        expect(ccamr::typing::is_subtype(type(lhs), type(rhs)) == expected, message);
    } catch (const ccamr::Error& error) {
        expect(false, message + ": " + error.what());
    }
}

void accepts(std::string_view source) {
    try {
        ccamr::typing::check(ccamr::parse(source));
    } catch (const ccamr::Error& error) {
        expect(false, std::string(source) + ": " + error.what());
    }
}

void rejects(std::string_view source, std::string_view diagnostic, std::string_view at) {
    // Keep parser failures distinct from checker diagnostics.
    const auto ast = ccamr::parse(source);
    try {
        ccamr::typing::check(ast);
        expect(false, std::string(source) + ": unexpected acceptance");
    } catch (const ccamr::typing::CheckError& error) {
        expect(error.category() == ccamr::ErrorCategory::syntax, "syntax category");
        expect(std::string_view(error.what()).find(diagnostic) != std::string_view::npos, error.what());
        const auto begin = error.where().begin.offset;
        const auto end = error.where().end.offset;
        expect(end >= begin && begin <= source.size() && source.substr(begin, end - begin) == at,
               std::string("error span for ") + std::string(source));
    } catch (const ccamr::Error& error) {
        expect(false, std::string("expected a CheckError: ") + error.what());
    }
}

void lattice_tests() {
    subtype("Never", "Int64");
    subtype("String", "Unknown");
    subtype("Unknown", "Any", false);
    subtype("Any", "Any");
    subtype("Int64", "Any", false);
    subtype("Any", "Int64", false);
    subtype("Custom", "Custom");
    subtype("Custom", "Other", false);
    subtype("Int64", "Number");
    subtype("Number", "Int64 | Float64");
    subtype("Number", "Float64", false);
    subtype("Float64", "Int64", false);
    subtype("Int64 & Float64", "Never");
    subtype("Int64 | String", "String | Number");
    subtype("Int64 | String", "Number", false);
    subtype("Left & Right", "Right");
    subtype("Shared & (Left | Right)", "(Shared & Left) | (Shared & Right)");
    subtype("(Shared & Left) | (Shared & Right)", "Shared & (Left | Right)");
    subtype("A | (A & B)", "A");
    subtype("Number -> Int64", "Int64 -> Number");
    subtype("Int64 -> Number", "Number -> Int64", false);
    subtype("Int64 -> Float64 -> String", "Function");
    subtype("Callable", "Closure");
    subtype("Closure", "Callable", false);
    subtype("Callable", "Function");
    subtype("Int64 -> String", "Callable");
    subtype("Function", "Int64 -> String", false);
}

void check_tests() {
    accepts("local a: Nil, b: Boolean, c: Number, d: String, e: Table = nil, false, 1.0, '', {}");
    accepts("local a: Int64 = unknown()\nlocal b: Any = 'dynamic'\na = b");
    accepts("local x: Int64 = 1\nlocal x: String = 'shadow'\nx = 'ok'");
    accepts("local x: Int64 = 1\ndo local x: String = 'shadow'; x = 'ok' end\nx = 2");
    accepts("local x: Int64 = 1\ndo local x: Int64 = x end");
    accepts("local a: String, b: Int64 = 'x', 1\na, b = a, b");
    accepts("local a: Int64, b: String = unknown()\nlocal mutable = 1\nmutable = 'changed'");
    accepts("local x: Int64 = 5 % 2 + ~0\nlocal y: Float64 = 1 / 2\nlocal z: String = 'x' .. 1");
    accepts("local x: Int64 = true and 1\nlocal y: Int64 = nil or 1\nlocal z: String = 'x' or 1");
    accepts("local function f(n: Int64, s: String): Number return n end\nlocal x: Number = f(1, '')");
    accepts("local function f(n: Int64): Int64 if n == 0 then return n else return f(n - 1) end end");
    accepts("local function f(): Int64 repeat return 1 until false end");
    accepts("local function f(): Int64 | Nil end");
    accepts("local f: Int64 -> Number = function(n: Number): Int64 return 1 end\nf(2, 'ignored')");
    accepts("local f: Int64 -> Int64 = function(n) return n end\nf(2)");
    accepts("local f: (Int64 -> Int64) & (String -> String) = dynamic()\nlocal x: String = f('ok')");
    accepts("local f: (Int64 -> Int64) | (Number -> Float64) = dynamic()\nlocal x: Number = f(1)");
    accepts("local f: Int64 -> String = dynamic()\n"
            "do local _ENV = env; local x: Int64 = external() end");
    accepts("for i: Int64 = 1, 3.5 do local x: Int64 = i end\n"
            "for i: Float64 = '1', 3 do local x: Float64 = i end\n"
            "for k: String, v: Int64 in pairs(t) do local x: Int64 = v end");
    accepts("local function next_key(): String | Nil return '' end\n"
            "for k: String in next_key do local x: String = k end");

    rejects("local x: Int64 = 1.5", "expected Int64, got Float64", "1.5");
    rejects("local x: limit = 1", "expected limit, got Int64", "1");
    rejects("local x: Int64", "expected Int64, got Nil", "x");
    rejects("local x: Int64 = 1\nx = 'bad'", "assignment", "'bad'");
    rejects("local x: Int64 = 1\ndo local x: String = x end", "initializer", "x");
    rejects("local a: Int64, b: String = (unknown())", "got Nil", "b");
    rejects("local function f(n: Int64): String return n end", "return", "n");
    rejects("local function f(x: Int64): Int64 x = false; return x end", "assignment", "false");
    rejects("local function f(): Int64 if cond then return 1 end end", "implicit return", "");
    rejects("local function f(): Int64 repeat if cond then break end; return 1 until false end",
            "implicit return", "");
    rejects("local function f(a: Int64, b: String) end\nf(1, false)", "argument", "false");
    rejects("local function f(a: String) end\nf()", "expected String, got Nil", "f()");
    rejects("local f = function(a: String) end\nf(1)", "argument", "1");
    rejects("function f(a: String) end\nf(1)", "argument", "1");
    rejects("local f: Int64 -> String = function(x: String): String return x end",
            "initializer", "function(x: String): String return x end");
    rejects("local f: Int64 -> String = function(x: Int64, y: Boolean): String return '' end",
            "expected Boolean, got Nil", "function(x: Int64, y: Boolean): String return '' end");
    rejects("local f: Int64 -> String = callable()\nf(false)", "argument", "false");
    rejects("local f: (Int64 -> Int64) | (String -> String) = dynamic()\nf('one')",
            "no applicable call signature", "f('one')");
    rejects("for i: String = 1, 3 do end", "numeric for variable", "i");
    rejects("local function iter(): Int64 return 1 end\nfor i: String in iter do end",
            "generic for variable", "i");
    rejects("repeat local f: Int64 -> String = dynamic() until f(false)", "argument", "false");
}

void bounds_tests() {
    const auto ast = ccamr::parse("local a: Int64 | String = 1");
    ccamr::Limits limits;
    limits.tokens = 0;
    try {
        ccamr::typing::check(ast, limits);
        expect(false, "exhausted work budget");
    } catch (const ccamr::Error& error) {
        expect(error.category() == ccamr::ErrorCategory::limit, "work limit category");
    }
    limits = {};
    limits.nesting = 1;
    try {
        ccamr::typing::check(ast, limits);
        expect(false, "exhausted nesting budget");
    } catch (const ccamr::Error& error) {
        expect(error.category() == ccamr::ErrorCategory::limit, "nesting limit category");
    }
    auto malformed = type("Int64 | String");
    malformed.children.pop_back();
    try {
        ccamr::typing::is_subtype(malformed, type("Int64"));
        expect(false, "malformed public term accepted");
    } catch (const ccamr::Error& error) {
        expect(error.category() == ccamr::ErrorCategory::syntax, "malformed term category");
    }
}

}  // namespace

int main() {
    lattice_tests();
    check_tests();
    bounds_tests();
    return failures == 0 ? 0 : 1;
}
