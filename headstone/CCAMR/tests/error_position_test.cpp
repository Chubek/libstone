#ifdef NDEBUG
#undef NDEBUG
#endif
// Error position and error-value semantics.
//
// The expected strings below were produced by Lua 5.4.9 for the same sources
// loaded with a `@chunk.lua` chunk name, so they are a differential check, not
// an invented format:  lua -e 'print(load(src, "@chunk.lua")())'
#include <ccamr/ccamr.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <variant>

using namespace ccamr;

static std::string text(const Value& v) {
    if (auto s = std::get_if<std::string>(&v.storage())) return *s;
    return std::string("<") + v.type() + ">";
}

static std::string outcome(std::string_view source) {
    return text(run_named(source, "@chunk.lua"));
}

int main() {
    // Level 2 points at the caller of the function that called error().
    assert(outcome("local function g() error('b', 2) end\n"
                   "local function h() g() end\n"
                   "local ok, e = pcall(h)\n"
                   "return tostring(ok)..'|'..tostring(e)") == "false|chunk.lua:2: b");
    // Level 1 points at the error() call itself.
    assert(outcome("local function g() error('b', 1) end\n"
                   "local ok, e = pcall(g)\n"
                   "return tostring(ok)..'|'..tostring(e)") == "false|chunk.lua:1: b");
    // Level 0 adds nothing.
    assert(outcome("local function g() error('b', 0) end\n"
                   "local ok, e = pcall(g)\n"
                   "return tostring(ok)..'|'..tostring(e)") == "false|b");
    // A level beyond the outermost frame adds nothing.
    assert(outcome("local function g() error('b', 9) end\n"
                   "local function h() g() end\n"
                   "local ok, e = pcall(h)\n"
                   "return tostring(ok)..'|'..tostring(e)") == "false|b");
    // Non-string error values are never prefixed, at any level.
    assert(outcome("local function g() error({code = 1}, 9) end\n"
                   "local ok, e = pcall(g)\n"
                   "return tostring(ok)..'|'..type(e)") == "false|table");
    // `=name` is verbatim, `@name` is a file name, other names are source text.
    const auto caught = [](std::string_view source, std::string_view name) {
        return text(run_named(source, name));
    };
    assert(caught("local ok, e = pcall(function() error('x', 1) end); return e",
                  "=verbatim") == "verbatim:1: x");
    assert(caught("local ok, e = pcall(function() error('x', 1) end); return e",
                  "@file.lua") == "file.lua:1: x");
    assert(caught("local ok, e = pcall(function() error('x', 1) end); return e",
                  "literal") == "[string \"literal\"]:1: x");
    // A runtime error caught by pcall carries exactly one prefix, not the raw
    // chunk name plus the rendered one.
    assert(outcome("local t = nil\nlocal ok, e = pcall(function() return t.x end)\n"
                   "return tostring(ok)..'|'..tostring(e)") ==
           "false|chunk.lua:2: attempt to index a nil value");
    // A plain run() has a default chunk id instead of no position at all.
    assert(text(run("local function g() error('y', 2) end\n"
                    "local function h() g() end\n"
                    "local ok, e = pcall(h)\n"
                    "return e")) == "ccamr:2: y");
    // The default is not applied to a program compiled with an explicit name.
    const Program p = compile("local ok, e = pcall(function() error('z', 1) end); return e",
                              std::string("@named.lua"));
    assert(text(VM().execute(p)) == "named.lua:1: z");

    std::cout << "error_position tests passed\n";
}
