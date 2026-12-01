#include <ccamr/ccamr.hpp>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <variant>

namespace {

bool check(bool condition, const char* message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool check_public_typing() {
    using ccamr::TypeTerm;
    using Kind = TypeTerm::Kind;
    using ccamr::typing::is_subtype;

    const TypeTerm integer{Kind::name, "Int64", {}, {}};
    const TypeTerm floating{Kind::name, "Float64", {}, {}};
    const TypeTerm number{Kind::name, "Number", {}, {}};
    const TypeTerm join{Kind::union_, "", {integer, floating}, {}};
    const TypeTerm meet{Kind::intersection, "", {integer, number}, {}};
    if (!check(ccamr::is_type_name(integer.name) && !ccamr::is_type_name("Int64|Nil") &&
                   is_subtype(join, number) && is_subtype(number, join) &&
                   is_subtype(meet, integer) && is_subtype(integer, meet),
               "public type term construction or subtyping failed")) return false;

    constexpr std::string_view source = "local answer: Int64 | Nil = 42\nreturn answer";
    const ccamr::Chunk chunk = ccamr::parse(source);
    const auto* local = chunk.body.statements.at(0)->get<ccamr::LocalStmt>();
    if (!check(local && local->names.at(0).type_hint, "missing parsed type annotation")) {
        return false;
    }
    const auto& hint = *local->names.at(0).type_hint;
    if (!check(hint.kind == Kind::union_ && hint.children.size() == 2 &&
                   hint.children[0].name == "Int64" && hint.children[1].name == "Nil" &&
                   source.substr(hint.span.begin.offset, hint.span.end.offset - hint.span.begin.offset)
                       == "Int64 | Nil",
               "incorrect parsed type term or span")) return false;

    ccamr::typing::check(chunk);
    const ccamr::Value answer(std::int64_t(42));
    ccamr::Engine unchecked;
    const auto from_ast = unchecked.execute(ccamr::compile_checked(chunk));
    const auto from_source = unchecked.execute(ccamr::compile_checked(source));
    if (!check(from_ast.ok() && from_ast.value.storage() == answer.storage() &&
                   from_source.ok() && from_source.value.storage() == answer.storage(),
               "checked compilation failed")) return false;

    constexpr std::string_view mismatch = "\nlocal answer: String = 42\nreturn answer";
    const auto unchecked_result = unchecked.eval(mismatch);
    if (!check(unchecked_result.ok() && unchecked_result.value.storage() == answer.storage(),
               "default embedding unexpectedly checked annotations")) return false;

    ccamr::StateOptions options;
    options.check_types = true;
    ccamr::Engine checked(options);
    ccamr::Program program;
    const auto compile_failure = checked.compile(mismatch, program);
    const auto eval_failure = checked.eval(mismatch);
    if (!check(compile_failure.status == ccamr::Status::compile_error &&
                   eval_failure.status == ccamr::Status::compile_error &&
                   eval_failure.span.begin.line == 2,
               "opt-in embedding did not report a positioned compile error")) return false;

    const auto lua = checked.eval(R"lua(
local calls = 0
local integer = typing.lookup("Int64")
local number = typing.lookup("Number")
local callback = typing.NewTerm("Double", function(x)
    calls = calls + 1
    return x * 2
end)
assert(typing.lookup("Double") == callback)
assert(typing.is_subtype(integer, number))
assert(typing.is_subtype(typing.meet(integer, number), typing.join(integer, number)))
assert(typing.is_subtype(integer -> integer, number -> number) == false)
assert(calls == 0)
local result: Int64 = callback(21)
assert(calls == 1)
return result
)lua");
    if (!lua.ok()) std::cerr << lua.message << '\n';
    return check(lua.ok() && lua.value.storage() == answer.storage(),
                 "embedded Lua typing library failed");
}

} // namespace

int main() {
    constexpr auto source = "return math.floor(6.5) * string.len('1234567')";
    const auto value = ccamr::run(source);
    if (value.storage() != ccamr::Value(std::int64_t(42)).storage()) return 1;
    const auto tape_value = ccamr::vmweave::run_tape(ccamr::compile(source));
    if (tape_value.storage() != value.storage()) return 2;
    return check_public_typing() ? 0 : 3;
}
