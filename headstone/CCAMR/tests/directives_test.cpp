// Frontend and runtime regression tests for non-executable CCAMR directives.
//
// Covers: directive parameters and string values, exact spans, source ordering, statement
// association, the `directive.hpp` lookup helpers, unchanged Lua execution and
// unchanged label/goto validation.
#include "ccamr/parser.hpp"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#if defined(__has_include)
#  if __has_include("ccamr/stdlib_csp.hpp")
#    include "ccamr/vm.hpp"
#    define CCAMR_DIRECTIVES_TEST_HAS_VM 1
#  endif
#endif

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

std::string_view slice(std::string_view source, ccamr::Span span) {
    return source.substr(span.begin.offset, span.end.offset - span.begin.offset);
}

#ifdef CCAMR_DIRECTIVES_TEST_HAS_VM
std::int64_t run_int(std::string_view source) {
    const ccamr::Value value = ccamr::run(source);
    if (const std::int64_t* integer = value.as_integer()) return *integer;
    return -1;
}
#endif

void test_directives() {
    constexpr std::string_view source = R"lua({!Startup}
-- {!Ignored}
local function myfn({!Arguments:(foo, bar)} x)
    return x * 2 {!Inside}
end
{!Expose#myfn:(a,b)}
local foo = { value {!Field} = myfn(21), text = "{!Literal}", raw = [=[{!Long}]=] }
--[=[ {!Comment} ]=]
{!Expose#tbl:(
    one, two)}
return foo.value {!Tail}
)lua";
    const ccamr::Chunk chunk = ccamr::parse(source);
    check(chunk.body.statements.size() == 3, "directives do not create statements");
    const auto& directives = chunk.directives;
    check(directives.size() == 7, "only source directives are collected");
    if (directives.size() != 7) return;
    const std::vector<std::string_view> names{
        "Startup", "Arguments", "Inside", "Expose", "Field", "Expose", "Tail"};
    for (std::size_t i = 0; i < directives.size(); ++i)
        check(directives[i].name == names[i], "directives are in source order");
    check(directives[0].target.empty() && directives[0].params.empty(),
          "plain directive has no target or parameters");
    check(directives[1].params == std::vector<std::string>{"foo", "bar"},
          "global parameter list uses source order");
    check(directives[3].target == "myfn" &&
              directives[3].params == std::vector<std::string>{"a", "b"},
          "function label and parameters are collected");
    const auto& table_annotation = directives[5];
    check(table_annotation.target == "tbl" &&
              table_annotation.params == std::vector<std::string>{"one", "two"},
          "table label is independent of the variable name");
    const auto span = table_annotation.span;
    check(span.begin.line == 9 && span.begin.column == 1 &&
              span.end.line == 10 && span.end.column == 15 &&
              source.substr(span.begin.offset, span.end.offset - span.begin.offset) ==
                  "{!Expose#tbl:(\n    one, two)}",
          "directive span includes both delimiters and tracks newlines");
}

void test_all_forms() {
    constexpr std::string_view source = R"lua({!MyGlobalDirective}
{!MyGlobalDirectiveWithParams:(foo, bar)}
{!MyFunctionDirective#myfn}
{!MyFunctionDirectiveWithParams#myfn:(a,b,c)}
local function myfn() return 1 end
local foo = { 1 }
)lua";
    const ccamr::Chunk chunk = ccamr::parse(source);
    check(chunk.directives.size() == 4, "all four directive forms are collected");
    if (chunk.directives.size() != 4) return;

    const auto& global = chunk.directives[0];
    check(global.name == "MyGlobalDirective" && global.target.empty() &&
              global.params.empty(),
          "global directive has no target or params");
    check(slice(source, global.span) == "{!MyGlobalDirective}",
          "global directive span is exact");

    const auto& global_params = chunk.directives[1];
    check(global_params.name == "MyGlobalDirectiveWithParams" &&
              global_params.target.empty() &&
              global_params.params == std::vector<std::string>{"foo", "bar"},
          "global directive with params");
    check(slice(source, global_params.span) == "{!MyGlobalDirectiveWithParams:(foo, bar)}",
          "global parameter directive span is exact");

    const auto& function_directive = chunk.directives[2];
    check(function_directive.name == "MyFunctionDirective" &&
              function_directive.target == "myfn" && function_directive.params.empty(),
          "target-only function directive");
    check(slice(source, function_directive.span) == "{!MyFunctionDirective#myfn}",
          "target-only directive span is exact");

    const auto& function_params = chunk.directives[3];
    check(function_params.name == "MyFunctionDirectiveWithParams" &&
              function_params.target == "myfn" &&
              function_params.params == std::vector<std::string>{"a", "b", "c"},
          "function directive with target and params");
    check(slice(source, function_params.span) ==
              "{!MyFunctionDirectiveWithParams#myfn:(a,b,c)}",
          "target/parameter directive span is exact");

    // Whitespace around the name, target and parameters is not part of the
    // stored text, but the span still covers the whole annotation.
    const ccamr::Chunk padded = ccamr::parse("{!  Name  : ( alpha , beta )  }");
    check(padded.directives.size() == 1 &&
              padded.directives[0].name == "Name" &&
              padded.directives[0].params == std::vector<std::string>{"alpha", "beta"},
          "directive whitespace is trimmed");
}

void test_string_values() {
    constexpr std::string_view source = R"lua({!CephyrExtension:(v1, "MyExtension")}
{!sink:"foobar.i"}
{!sink#parser:"a\"b\nc"}
{!Empty:""}
return 42
)lua";
    const ccamr::Chunk chunk = ccamr::parse(source);
    check(chunk.directives.size() == 4, "string directives are collected");
    if (chunk.directives.size() != 4) return;
    check(chunk.directives[0].params == std::vector<std::string>{"v1"} &&
              chunk.directives[0].value == "MyExtension",
          "a trailing string is preserved beside identifier parameters");
    const auto leading = ccamr::Parser::leading_directive(source);
    check(leading && leading->value == "MyExtension" &&
              !ccamr::Parser::leading_directive("\n{!CephyrExtension:(v1, \"MyExtension\")}"),
          "the leading-directive reader requires byte zero");
    check(chunk.directives[1].value == "foobar.i" && chunk.directives[1].params.empty() &&
              chunk.directives[1].has_statement,
          "directives expose string values without changing parameters");
    check(chunk.directives[2].target == "parser" && chunk.directives[2].value == "a\"b\nc",
          "targeted string values decode Lua escapes");
    check(chunk.directives[3].value == "", "an empty string is distinct from an absent value");

#ifdef CCAMR_DIRECTIVES_TEST_HAS_VM
    for (const auto format : {ccamr::sexpr::Format::sexpr, ccamr::sexpr::Format::json,
                              ccamr::sexpr::Format::yaml, ccamr::sexpr::Format::bson}) {
        ccamr::sexpr::Options options;
        options.format = format;
        const auto emitted = ccamr::sexpr::emit_source(ccamr::sexpr::serialize(chunk, options),
                                                      format);
        check(emitted.ok, "the serialized directive is accepted in every format");
        if (!emitted.ok) continue;
        const auto round_trip = ccamr::parse(emitted.source);
        check(ccamr::sexpr::serialize(round_trip) == ccamr::sexpr::serialize(chunk),
              "string directives round-trip in every format");
    }
    check(run_int(source) == 42, "string directives do not change execution");
    check(run_int(R"lua(
        meta.parse([=[{!sink:"foobar.i"} {!Other:(x)}]=])
        local d = meta.directives()
        return d[1].value == "foobar.i" and d[2].value == nil
            and d[2].params[1] == "x" and 42 or 0
    )lua") == 42, "meta.directives exports string values additively");
#endif
}

void test_statement_association() {
    constexpr std::string_view source = R"lua({!A}
local x = 1
{!B#f}
local function f() {!C} return 1 end
{!D#t}
local t = {}
{!Trailing}
)lua";
    const ccamr::Chunk chunk = ccamr::parse(source);
    check(chunk.body.statements.size() == 3, "association source has three statements");
    check(chunk.directives.size() == 5, "association source has five directives");
    if (chunk.body.statements.size() != 3 || chunk.directives.size() != 5) return;

    const auto& first = chunk.body.statements[0];
    const auto& second = chunk.body.statements[1];
    const auto& third = chunk.body.statements[2];

    check(chunk.directives[0].has_statement &&
              chunk.directives[0].statement_span.begin.offset == first->span.begin.offset &&
              chunk.directives[0].statement_span.end.offset == first->span.end.offset,
          "leading global directive attaches to the following statement");
    check(chunk.directives[1].has_statement &&
              chunk.directives[1].statement_span.begin.offset == second->span.begin.offset,
          "target directive attaches to the following declaration");
    check(chunk.directives[2].has_statement,
          "nested directive is associated with its innermost statement");
    check(chunk.directives[3].has_statement &&
              chunk.directives[3].statement_span.begin.offset == third->span.begin.offset,
          "table directive attaches to the following local declaration");
    check(!chunk.directives[4].has_statement,
          "trailing directive at end of chunk has no following statement");

    const auto for_first = ccamr::directives_for_statement(chunk, *first);
    check(for_first.size() == 1 && for_first[0]->name == "A",
          "directives_for_statement returns the attached directive");

    const ccamr::Directive* found = ccamr::find_directive(chunk, "B", "f");
    check(found == &chunk.directives[1], "find_directive matches name and target");
    check(ccamr::find_directive(chunk, "B") == nullptr,
          "find_directive with an empty target only matches global directives");
    check(ccamr::find_directive(chunk, "Missing") == nullptr,
          "find_directive reports absence");

    const auto by_target = ccamr::find_directives(chunk, "t");
    check(by_target.size() == 1 && by_target[0]->name == "D",
          "find_directives filters by target");
    const auto by_name = ccamr::find_directives(chunk, "A", std::string_view{});
    check(by_name.size() == 1 && by_name[0] == &chunk.directives[0],
          "find_directives filters by name and target");
}

void test_execution_unaffected() {
    constexpr std::string_view annotated = R"lua({!Startup}
local function twice(x) {!Inner} return x * 2 end
{!Twice#twice:(a,b)}
local t = { {!Field} value = twice(21), text = "{!Literal}" }
{!Table#t:(one,two)}
return t.value
)lua";
    constexpr std::string_view plain = R"lua(local function twice(x) return x * 2 end
local t = { value = twice(21), text = "{!Literal}" }
return t.value
)lua";
    // The executable tree is byte-for-byte identical: directives contribute no
    // statements, expressions or nodes, so compilation and execution cannot
    // observe them.
    check(ccamr::dump_ast(ccamr::parse(annotated)) ==
              ccamr::dump_ast(ccamr::parse(plain)),
          "directives leave the executable AST unchanged");
    check(ccamr::parse(annotated).directives.size() == 5,
          "the annotated chunk still records its directives");

#ifdef CCAMR_DIRECTIVES_TEST_HAS_VM
    check(run_int(annotated) == 42, "directives do not change execution");
    check(run_int(plain) == 42, "plain chunk produces the same result");
    check(run_int("return \"{!x}\" == \"{!x}\" and 1 or 0") == 1,
          "directive-looking string literal is untouched");
#endif
}

void test_label_validation() {
    // Directives between labels and gotos must not disturb Lua's rules.
    const ccamr::Chunk chunk = ccamr::parse("{!D} ::top:: {!E} goto top");
    check(chunk.body.statements.size() == 2 && chunk.directives.size() == 2,
          "directives do not become label/goto statements");

    for (std::string_view source :
         {"{!D} goto missing", "{!D} ::a:: ::a::", "{!D} break"}) {
        try {
            (void)ccamr::parse(source);
            check(false, "directives do not bypass label/goto validation");
        } catch (const ccamr::Error& error) {
            check(error.category() == ccamr::ErrorCategory::syntax,
                  "label/goto violation still reports a syntax error");
        }
    }
}

void test_directive_tokens_and_errors() {
    const auto tokens = ccamr::lex("{!A} {#t}");
    check(tokens.size() == 8, "lexer keeps directive and Lua table delimiters");
    if (tokens.size() == 8) {
        check(tokens[0].kind == ccamr::TokenKind::directive_open && tokens[0].text == "{!" &&
                  tokens[0].span.end.offset == 2,
              "lexer exposes the contiguous directive opener");
        check(tokens[3].kind == ccamr::TokenKind::lbrace && tokens[4].kind == ccamr::TokenKind::hash,
              "Lua table and length operators keep their tokens");
    }
    const auto only = ccamr::parse("{!A#tbl}{!B:()}");
    check(only.body.statements.empty() && only.directives.size() == 2,
          "directive-only chunks accept target-only and empty parameter forms");
    for (std::string_view source :
         {"{!}", "{!A#}", "{!A:(,x)}", "{!A:(x,)}", "{!A:(x}", "{!A", "{!A:{!B}}",
           "{!A:(x(y))}", "{!A:\"x\", \"y\"}", "{!A:42}"}) {
        try {
            (void)ccamr::parse(source);
            check(false, "malformed directive is rejected");
        } catch (const ccamr::Error& error) {
            check(error.category() == ccamr::ErrorCategory::syntax,
                  "malformed directive reports a syntax diagnostic");
        }
    }
    ccamr::Limits limits;
    limits.tokens = 2;
    try {
        (void)ccamr::parse("{!A}", limits);
        check(false, "directive tokens count against the lexer limit");
    } catch (const ccamr::Error& error) {
        check(error.category() == ccamr::ErrorCategory::limit,
              "directive token overflow reports a limit diagnostic");
    }
}

}  // namespace

int main() {
    test_directives();
    test_all_forms();
    test_string_values();
    test_statement_association();
    test_execution_unaffected();
    test_label_validation();
    test_directive_tokens_and_errors();
    return failures != 0;
}
