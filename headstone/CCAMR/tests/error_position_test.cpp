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
           "false|chunk.lua:2: attempt to index a nil value (upvalue 't')");
    // A plain run() has a default chunk id instead of no position at all.
    assert(text(run("local function g() error('y', 2) end\n"
                    "local function h() g() end\n"
                    "local ok, e = pcall(h)\n"
                    "return e")) == "ccamr:2: y");
    // The default is not applied to a program compiled with an explicit name.
    const Program p = compile("local ok, e = pcall(function() error('z', 1) end); return e",
                              std::string("@named.lua"));
    assert(text(VM().execute(p)) == "named.lua:1: z");

    // Equal values in distinct slots still report the operand actually used.
    const std::string source =
        "local captured\n"
        "local function f() local unused; return 1 + captured end\n"
        "local _, e = pcall(f); return e";
    const std::string expected =
        "chunk.lua:2: attempt to perform arithmetic on a nil value (upvalue 'captured')";
    assert(outcome(source) == expected);
    assert(text(vmweave::run_tape(compile(source, "@chunk.lua"))) == expected);
    auto module = ir::lower(parse(source));
    module.source_name = "@chunk.lua";
    assert(text(VM().execute(compile_ir_text(ir::format_module(module)))) == expected);
    const auto restored = ir::deserialize(ir::serialize(module));
    assert(restored.ok());
    assert(text(VM().execute(compile_module(restored.module))) == expected);
    const auto legacy = ir::serialize(ir::lower(parse("return 3")));
    assert(legacy[4] == 1 && legacy[5] == 0);
    assert(ir::deserialize(legacy).ok());

    assert(outcome("local function f() local a, b = 1, 2.5; return a & b end\n"
                   "local _, e = pcall(f); return e") ==
           "chunk.lua:1: number (local 'b') has no integer representation");
    assert(outcome("local function f() return missing\n"
                   "() end\n"
                   "local _, e = pcall(f); return e") ==
           "chunk.lua:2: attempt to call a nil value (global 'missing')");
    assert(outcome("local function f() local t = {}; return #t.x end\n"
                   "local _, e = pcall(f); return e") ==
           "chunk.lua:1: attempt to get length of a nil value (field 'x')");
    assert(outcome("local f = math.floor; local _, e = pcall(function() f({}) end); return e") ==
           "chunk.lua:1: bad argument #1 to 'f' (number expected, got table)");
    assert(outcome("local t = {f = math.floor}; local _, e = pcall(function() t:f() end); return e") ==
           "chunk.lua:1: calling 'f' on bad self (number expected, got table)");
    assert(outcome("local _, e = pcall(math.floor, {}); return e") ==
           "bad argument #1 to 'math.floor' (number expected, got table)");
    assert(outcome("local _, e = pcall(math.floor, setmetatable({}, {__name = 'box'})); return e") ==
           "bad argument #1 to 'math.floor' (number expected, got box)");
    assert(outcome("local _, e = pcall(setmetatable, {}); return e") ==
           "bad argument #2 to 'setmetatable' (nil or table expected, got no value)");
    assert(outcome("local _, e = pcall(error, 'value'); return e") == "value");
    assert(outcome("local _, e = pcall(error, 'value', 2); return e") == "chunk.lua:1: value");
    assert(outcome("local _, e = pcall(assert, false); return e") == "assertion failed!");

    assert(outcome("local _, e = load('do\\nlocal x = 1\\n', '=bad'); return e") ==
           "bad:3: 'end' expected (to close 'do' at line 1) near <eof>");
    assert(outcome("local _, e = load([[return '\\xg1']], '=bad'); return e") ==
           "bad:1: hexadecimal digit expected near ''\\xg'");
    assert(outcome("local _, e = load('return [[\\na\\nb', '=bad'); return e") ==
           "bad:3: unfinished long string (starting at line 1) near <eof>");
    assert(outcome("local _, e = load([[local 'x']], '=bad'); return e") ==
           "bad:1: <name> expected near ''x''");
    assert(outcome("local _, e = load('local =\\n@', '=bad'); return e") ==
           "bad:1: <name> expected near '='");
    assert(outcome("local _, e = load('do\\nbreak\\nend\\n', '=bad'); return e") ==
           "bad:4: break outside loop at line 2");
    assert(outcome("local _, e = load('local x <const> = 1\\nx\\n= 2', '=bad'); return e") ==
           "bad:3: attempt to assign to const variable 'x'");

    std::cout << "error_position tests passed\n";
}
