// Parser and AST tests: acceptance/rejection matrix, precedence shapes, statement
// forms, attribute placement, goto/label legality, diagnostic text and spans,
// and Limits enforcement. See docs/parser.md for the build and run command.
#include "ccamr/parser.hpp"

#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
    if (!condition) {
        std::printf("FAIL %s\n", what.c_str());
        ++failures;
    }
}

/// Parse and report whether the chunk is accepted.
bool accepts(std::string_view source, ccamr::Limits limits = {}) {
    try {
        (void)ccamr::parse(source, limits);
        return true;
    } catch (const ccamr::Error&) {
        return false;
    }
}

ccamr::Chunk must_parse(std::string_view source, ccamr::Limits limits = {}) {
    try {
        return ccamr::parse(source, limits);
    } catch (const ccamr::Error& error) {
        std::printf("FAIL unexpected parse error: %s\n", error.what());
        ++failures;
        return ccamr::Chunk{};
    }
}

struct Caught {
    bool thrown = false;
    std::string message;
    ccamr::Span span;
    ccamr::ErrorCategory category = ccamr::ErrorCategory::internal;
};

Caught catch_error(std::string_view source, ccamr::Limits limits = {}) {
    Caught result;
    try {
        (void)ccamr::parse(source, limits);
    } catch (const ccamr::Error& error) {
        result.thrown = true;
        result.message = error.what();
        result.span = error.where();
        result.category = error.category();
    }
    return result;
}

/// First `return` value of a chunk whose body is exactly one return statement.
const ccamr::Expr& single_return_value(const ccamr::Chunk& chunk) {
    static const ccamr::Expr empty{};
    if (chunk.body.statements.size() != 1) return empty;
    const auto* ret = chunk.body.statements.front()->get<ccamr::ReturnStmt>();
    if (ret == nullptr || ret->values.empty()) return empty;
    return *ret->values.front();
}

std::string shape(std::string_view source) {
    const ccamr::Chunk chunk = must_parse(source);
    return ccamr::dump_expr(single_return_value(chunk));
}

void test_precedence() {
    check(shape("return 1+2*3") == "(+ 1 (* 2 3))", "1+2*3");
    check(shape("return 1+2+3") == "(+ (+ 1 2) 3)", "left-associative +");
    check(shape("return 1-2-3") == "(- (- 1 2) 3)", "left-associative -");
    check(shape("return 2^-3") == "(^ 2 (- 3))", "2^-3 unary exponent");
    check(shape("return -2^2") == "(- (^ 2 2))", "-2^2 binds ^ first");
    check(shape("return 2^3^4") == "(^ 2 (^ 3 4))", "right-associative ^");
    check(shape("return a..b..c") == "(.. a (.. b c))", "right-associative ..");
    check(shape("return x//y%z") == "(% (// x y) z)", "// and % same level, left");
    check(shape("return 1*2+3") == "(+ (* 1 2) 3)", "* binds tighter than +");
    check(shape("return 1|2~3&4") == "(| 1 (~ 2 (& 3 4)))", "bitwise | ~ & levels");
    check(shape("return 1<<2+3") == "(<< 1 (+ 2 3))", "shift below additive");
    check(shape("return a<b==c") == "(== (< a b) c)", "comparisons left-associative");
    check(shape("return not a == b") == "(== (not a) b)", "not binds tighter than ==");
    check(shape("return #t+1") == "(+ (# t) 1)", "# binds tighter than +");
    check(shape("return ~a&b") == "(& (~ a) b)", "~ unary vs binary &");
    check(shape("return a and b or c") == "(or (and a b) c)", "and before or");
    check(shape("return not not 1") == "(not (not 1))", "nested not");
    check(shape("return (((1)))") == "(paren (paren (paren 1)))", "paren nodes are kept");
    check(shape("return (f())") == "(paren (call f))", "paren marks single-value context");
    check(shape("return - - 1") == "(- (- 1))", "double unary minus");
}

void test_accept_matrix() {
    const std::vector<std::string_view> good = {
        "return", "return;", "return 1, 2, 3", "return ...", "local x = ...",
        ";;;", "do end", "do ; end", "x = 1", "x, y = 1, 2", "a.b.c = 1",
        "a[1] = 2", "t[1], t.a.b = 1, 2", "(a).b = 1", "a, b, c = f(), g()",
        "local a, b <const> = 1, 2", "local x <close> = nil",
        "local x <close>, y = 1, 2",
        "function f() end", "function a.b.c:m(x, y, ...) return x, ... end",
        "local function f(...) return ... end",
        "local f = function(...) return ... end", "return function() end",
        "if a then elseif b then else end",
        "if a then return 1 elseif b then return 2 else return 3 end",
        "while x do if y then break end end", "repeat break until true",
        "for i = 1, 10, 2 do end", "for k, v in pairs(t) do end",
        "for i = 1, 2 do for j = 1, 2 do end end",
        "return {1, 2; x = 3, [k] = 4,}", "return {}", "return {f()}",
        "return f 'x'", "return f{1}", "return a:b().c()", "return a[1][2].b",
        "::l::", "do goto l end ::l::", "goto l local x ::l::",
        "::l:: local x = 1 goto l", "repeat local x goto l ::l:: until x",
        "for i = 1, 2 do goto l end ::l::",
        "return 0x10", "return 1e5", "return 0x.8p1",
        "return 9223372036854775808", "return 0xFFFFFFFFFFFFFFFF",
    };
    for (const auto source : good) check(accepts(source), "should accept: " + std::string(source));

    const std::vector<std::string_view> bad = {
        "return 1 +", "return )", "local =", "local x =", "if x", "while x do",
        "for i = 1 do end", "f(", "return {1,2", "if x then else", "function f( end",
        "return 1;;", "local t = return", "(a) = 1", "f() = 1", "a, b",
        "a", "goto l", "break", "::l:: ::l::", "do ::l:: ::l:: end",
        "goto l local x ::l:: x = 1", "local x <bogus> = 1",
        "repeat goto l; local x = 1; ::l:: until x == 1",
        "::l:: do ::l:: end",
        "do local a,b; goto outside end; local y; ::outside:: print(y)",
        "do goto l end; local function f() end; ::l:: print(f)",
        "local x <close>, y <close> = 1, 2", "for k <const> in pairs(t) do end",
        "local x = 1 goto l", "goto l for i = 1, 2 do ::l:: end",
        "local f = function() break end",
        "for i = 1, 2 do local f = function() break end end",
        "return {,}", "return {1,,2}",
    };
    for (const auto source : bad) check(!accepts(source), "should reject: " + std::string(source));
}

void test_statement_shapes() {
    check(ccamr::dump_ast(must_parse("local a, b <const> = 1, 2")) ==
              "block\n  local a, b<const>\n    value 1\n    value 2\n",
          "local attribute dump");
    check(ccamr::dump_ast(must_parse("t.a, t[1] = 1, 2")) ==
              "block\n  assign\n    target (index t \"a\")\n    target (index t 1)\n"
              "    value 1\n    value 2\n",
          "multi-target assignment dump");
    check(ccamr::dump_ast(must_parse("return {1, x = 2, [k] = 3}")) ==
              "block\n  return\n    value (table (array 1) (named x 2) (keyed k 3))\n",
          "table constructor dump");
    check(ccamr::dump_ast(must_parse("function a.b:m(x, ...) return x end")) ==
              "block\n  function-decl a.b:m\n    params (self x ...)\n    block\n"
              "      return\n        value x\n",
          "method declaration dump");
    check(ccamr::dump_ast(must_parse("for i = 1, 3 do end")) ==
              "block\n  for-num i\n    init 1\n    limit 3\n    block\n",
          "numeric for dump");
    check(ccamr::dump_ast(must_parse("if a then return 1 else return 2 end")) ==
              "block\n  if\n    branch\n      cond a\n      block\n        return\n"
              "          value 1\n    else\n      block\n        return\n          value 2\n",
          "if/else dump");

    // Empty statements are real nodes, and multi-return text is preserved.
    const ccamr::Chunk semis = must_parse(";;;");
    check(semis.body.statements.size() == 3, "three empty statements");
    for (const auto& stmt : semis.body.statements)
        check(stmt->kind() == ccamr::StmtKind::empty, "empty statement node");
    check(ccamr::dump_expr(single_return_value(must_parse("return f()"))) == "(call f)",
          "last expression keeps its call form");
    check(ccamr::dump_expr(single_return_value(must_parse("return f(), g()"))) == "(call f)",
          "first value of a list is a single value");

    // Varargs and numeric literal values.
    const ccamr::Chunk varargs = must_parse("return ...");
    check(single_return_value(varargs).kind() == ccamr::ExprKind::vararg, "vararg node");
    const ccamr::Chunk bigint = must_parse("return 0xFFFFFFFFFFFFFFFF");
    const auto* integer = single_return_value(bigint).get<ccamr::IntLit>();
    check(integer != nullptr && integer->value == -1, "hexadecimal integer wraps");
    check(single_return_value(must_parse("return 9223372036854775808")).kind() ==
              ccamr::ExprKind::floating,
          "decimal overflow becomes a float");
    check(single_return_value(must_parse("return 1.5")).kind() == ccamr::ExprKind::floating,
          "float literal");
}

void test_owned_tree() {
    // The chunk must outlive the source buffer it was parsed from.
    ccamr::Chunk chunk;
    {
        std::string source = "local greeting = 'hello world' return greeting";
        chunk = ccamr::parse(source);
        source.assign(source.size(), 'x');
    }
    const auto* local = chunk.body.statements.front()->get<ccamr::LocalStmt>();
    check(local != nullptr && local->values.size() == 1, "local statement survived");
    const auto* literal = local->values.front()->get<ccamr::StringLit>();
    check(literal != nullptr && literal->bytes == "hello world", "string bytes are owned");
    check(ccamr::dump_ast(chunk).find("\"hello world\"") != std::string::npos,
          "dump after source is gone");
}

void test_diagnostics() {
    Caught error = catch_error("return 1 +");
    check(error.thrown, "incomplete expression throws");
    check(error.message == "unexpected symbol near <eof>", "eof diagnostic: " + error.message);
    check(error.category == ccamr::ErrorCategory::syntax, "syntax category");
    check(error.span.begin.line == 1 && error.span.begin.column == 11, "eof diagnostic span");

    error = catch_error("local =");
    check(error.message == "<name> expected near '='", "expected-name diagnostic: " + error.message);
    check(error.span.begin.column == 7, "expected-name span");

    error = catch_error("if x");
    check(error.message == "'then' expected near <eof>", "expected-then diagnostic: " + error.message);

    error = catch_error("\n\nreturn )");
    check(error.span.begin.line == 3 && error.span.begin.column == 8, "multi-line span");
    check(error.message == "unexpected symbol near ')'", "multi-line diagnostic");

    error = catch_error("::l:: ::l::");
    check(error.message == "label 'l' already defined on line 1", "duplicate label: " + error.message);

    error = catch_error("goto missing");
    check(error.message == "no visible label 'missing' for <goto> at line 1",
          "missing label: " + error.message);

    error = catch_error("break");
    check(error.message == "break outside loop at line 1", "break diagnostic: " + error.message);

    error = catch_error("goto l local x ::l:: x = 1");
    check(error.message == "<goto l> at line 1 jumps into the scope of local 'x'",
          "jump into local scope: " + error.message);

    error = catch_error("local x <bogus> = 1");
    check(error.message == "unknown attribute 'bogus'", "unknown attribute: " + error.message);

    error = catch_error("local x <close>, y <close> = 1, 2");
    check(error.message == "multiple to-be-closed variables in local list",
          "multiple close: " + error.message);

    error = catch_error("(a) = 1");
    check(error.message == "syntax error near '='", "non-assignable target: " + error.message);

    error = catch_error("function f( end");
    check(error.message == "<name> or '...' expected near 'end'", "param list: " + error.message);
}

void test_label_pass_is_separate() {
    // A syntactically valid chunk reports no issues.
    const ccamr::Chunk good = must_parse("do goto l end ::l::");
    check(ccamr::validate_labels(good).ok(), "valid labels");

    // The structured pass is usable on a hand-built tree without throwing.
    ccamr::Chunk broken;
    auto stmt = std::make_unique<ccamr::Stmt>();
    stmt->span = ccamr::Span{{0, 1, 1}, {6, 1, 7}};
    stmt->node = ccamr::BreakStmt{};
    broken.body.statements.push_back(std::move(stmt));
    const ccamr::LabelCheck report = ccamr::validate_labels(broken);
    check(!report.ok() && report.issues.size() == 1, "structured break issue");
    check(report.issues.front().label == "break", "issue label");
    check(report.issues.front().message == "break outside loop at line 1", "issue message");
}

void test_limits() {
    // Recursion depth.
    std::string deep = "return ";
    for (int i = 0; i < 300; ++i) deep += '(';
    deep += '1';
    for (int i = 0; i < 300; ++i) deep += ')';
    Caught error = catch_error(deep);
    check(error.thrown && error.category == ccamr::ErrorCategory::limit, "nesting limit");
    check(error.message.find("nesting limit") != std::string::npos, "nesting message: " + error.message);

    // Locals per chunk.
    ccamr::Limits limits;
    limits.locals = 2;
    error = catch_error("local a, b, c = 1, 2, 3", limits);
    check(error.thrown && error.category == ccamr::ErrorCategory::limit, "local limit");
    check(error.message.find("local declaration limit") != std::string::npos,
          "local message: " + error.message);
    check(accepts("local a, b = 1, 2", limits), "locals under the limit");

    // Source bytes are enforced by the lexer through the same Limits object.
    ccamr::Limits tiny;
    tiny.source_bytes = 4;
    error = catch_error("return 1", tiny);
    check(error.thrown && error.category == ccamr::ErrorCategory::limit, "source limit");

    // A node/token bound still produces a limit-category error, from whichever
    // layer notices first (the lexer bounds tokens, the parser bounds nodes).
    ccamr::Limits few_tokens;
    few_tokens.tokens = 3;
    error = catch_error("x = 1 x = 2 x = 3", few_tokens);
    check(error.thrown && error.category == ccamr::ErrorCategory::limit, "token/node limit");
}

void test_parsing_is_not_resolution() {
    // No builtin knowledge and no scope resolution at parse time.
    check(accepts("return undefined_global + x"), "unknown names parse");
    check(accepts("undefined_function(1, 2)"), "unknown calls parse");
    check(accepts("return {undefined = undefined}"), "unknown table keys parse");
    check(accepts("function forward() return later end function later() end"),
          "forward references parse");
}

}  // namespace

int main() {
    test_precedence();
    test_accept_matrix();
    test_statement_shapes();
    test_owned_tree();
    test_diagnostics();
    test_label_pass_is_separate();
    test_limits();
    test_parsing_is_not_resolution();
    if (failures != 0) {
        std::printf("%d parser test failure(s)\n", failures);
        return 1;
    }
    std::printf("parser tests passed\n");
    return 0;
}
