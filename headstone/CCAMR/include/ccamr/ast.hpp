#pragma once
/// @file ast.hpp
/// @implstring Owned, span-annotated Lua 5.4 syntax tree: complete statement and
/// expression inventory, assignment lists with multiple targets, local
/// attributes (`<const>`, `<close>`), function declarations (global, local,
/// method) and anonymous functions, suffix chains (index/call/method call),
/// table constructors with array/named/keyed fields, varargs, numeric and
/// generic `for`, `while`/`repeat`/`if`, `goto`/labels, `break`, `return` and
/// empty statements. Every node owns its children through `std::unique_ptr`,
/// `std::vector`, `std::string` or `std::variant`; no node holds a view or a raw
/// pointer into the source or into the token vector. Spans are byte/line
/// positions copied out of tokens, so a `Chunk` outlives its source string.
/// Parsing never resolves names, builtins or scopes; that belongs to the IR /
/// semantic layers. Multi-return adjustment is *represented*, not applied: a
/// call or vararg in the last position of an expression list keeps its form and
/// the consumer adjusts it, while `ParenExpr` marks the explicit truncation
/// `(f())`.
/// `Chunk::directives` carries non-executable annotations in source order,
/// including any identifier parameters or string payload. Each one records the nearest containing or
/// following statement span so the `meta` macro layer can rewrite the annotated
/// declaration. Directives are never part of `Block`/`Stmt`/`Expr`.
/// Type hints are owned `TypeTerm` trees attached to the declarations they
/// annotate.
#include "diagnostic.hpp"
#include "directive.hpp"
#include "lexer.hpp"
#include "type_term.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ccamr {

struct Expr;
struct Stmt;
struct Block;
struct Function;

using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

/// A statement list. Blocks own their statements; `Stmt` is completed below, so
/// `Block` is declared before the node payloads that embed it.
struct Block {
    Span span;
    std::vector<StmtPtr> statements;
    std::size_t closing_line = 0;
};

// ---------------------------------------------------------------------------
// Expressions. Alternative order of `Expr::node` must match `ExprKind`.
// ---------------------------------------------------------------------------

/// `nil`
struct NilLit {};
/// `true` / `false`
struct BoolLit {
    bool value = false;
};
/// Decimal or hexadecimal integer numeral; `raw` is the source spelling.
struct IntLit {
    std::int64_t value = 0;
    std::string raw;
};
/// Floating numeral; `raw` is the source spelling (hex floats included).
struct FloatLit {
    double value = 0.0;
    std::string raw;
};
/// String literal, already unescaped by the lexer.
struct StringLit {
    std::string bytes;
};
/// A bare identifier. Globals are resolved through `_ENV` by later phases.
struct NameExpr {
    std::string name;
};
/// `...`
struct VarargExpr {};
/// `not x`, `#x`, `-x`, `~x`; `op` is the operator token kind.
struct UnaryExpr {
    TokenKind op = TokenKind::end;
    ExprPtr operand;
    Position operator_position{};
};
/// Binary operator; `op` is the operator token kind (never `and`? in fact also
/// `kw_and` / `kw_or`, which are short-circuit operators).
struct BinaryExpr {
    TokenKind op = TokenKind::end;
    ExprPtr lhs;
    ExprPtr rhs;
    Position operator_position{};
};
/// `object[key]`, or `object.name` when `dot` is true (`key` is then a StringLit).
struct IndexExpr {
    ExprPtr object;
    ExprPtr key;
    bool dot = false;
};
/// `callee(args...)`
struct CallExpr {
    ExprPtr callee;
    std::vector<ExprPtr> args;
    Position arguments_position{};
};
/// `object:method(args...)`; `method` is the name after ':'.
struct MethodCallExpr {
    ExprPtr object;
    std::string method;
    Span method_span;
    std::vector<ExprPtr> args;
    Position arguments_position{};
};
/// `function(...) ... end`
struct FunctionExpr {
    std::unique_ptr<Function> function;
};
enum class TableFieldKind { array, named, keyed };
/// One field of a table constructor. `kind == array` uses only `value`
/// (last-position multi-return applies), `named` uses `name`/`value`, `keyed`
/// uses `key`/`value`.
struct TableField {
    TableFieldKind kind = TableFieldKind::array;
    std::string name;
    Span name_span;
    ExprPtr key;
    ExprPtr value;
    Span span;
};
/// `{ ... }`
struct TableExpr {
    std::vector<TableField> fields;
};
/// `(expr)` — forces exactly one value where a list could produce several.
struct ParenExpr {
    ExprPtr inner;
};

/// Node tags, in `Expr::node` alternative order.
enum class ExprKind : unsigned char {
    nil, boolean, integer, floating, string, name, vararg,
    unary, binary, index, call, method_call, function, table, paren
};

struct Expr {
    Span span;
    std::variant<NilLit, BoolLit, IntLit, FloatLit, StringLit, NameExpr, VarargExpr,
                 UnaryExpr, BinaryExpr, IndexExpr, CallExpr, MethodCallExpr,
                 FunctionExpr, TableExpr, ParenExpr>
        node;

    /// Height within the current expression, computed by the parser.
    std::size_t height = 1;

    ExprKind kind() const noexcept { return static_cast<ExprKind>(node.index()); }
    template <class T>
    const T* get() const noexcept {
        return std::get_if<T>(&node);
    }
    template <class T>
    T* get() noexcept {
        return std::get_if<T>(&node);
    }
};

static_assert(std::variant_size_v<decltype(Expr::node)> == 15,
              "ExprKind must stay in step with Expr::node alternatives");

// ---------------------------------------------------------------------------
// Functions. `Function` owns its body; the body block is a statement list.
// ---------------------------------------------------------------------------

/// One formal parameter name, with its declaration span and optional hint.
struct Param {
    std::string name;
    Span span;
    std::optional<TypeTerm> type_hint{};
};

struct Function {
    Span span;
    /// Declared with ':' — an implicit leading `self` parameter is assumed.
    bool method = false;
    std::vector<Param> params;
    bool vararg = false;
    /// Parameter list source span (from '(' to ')'), useful for diagnostics.
    Span params_span;
    Block body;
    std::optional<TypeTerm> return_type_hint{};
};

// ---------------------------------------------------------------------------
// Statements. Alternative order of `Stmt::node` must match `StmtKind`.
// ---------------------------------------------------------------------------

enum class LocalAttr : unsigned char { none, const_, close };

/// One name in a local list, with an optional type hint and Lua attribute.
struct LocalDecl {
    std::string name;
    Span span;
    LocalAttr attr = LocalAttr::none;
    Span attr_span;
    std::optional<TypeTerm> type_hint{};
};

/// `;` or nothing.
struct EmptyStmt {};
/// `local a, b <const> = e1, e2`
struct LocalStmt {
    std::vector<LocalDecl> names;
    std::vector<ExprPtr> values;
};
/// `v1, v2 = e1, e2` with at least one target; targets are `NameExpr` or
/// `IndexExpr` (the parser rejects anything else).
struct AssignStmt {
    std::vector<ExprPtr> targets;
    std::vector<ExprPtr> values;
    std::vector<std::size_t> target_follow_lines;
};
/// A call used for effect: `f()`, `a.b:c(x)`.
struct CallStmt {
    ExprPtr call;
};
/// `do ... end`
struct DoStmt {
    Block body;
};
/// `while cond do ... end`
struct WhileStmt {
    ExprPtr cond;
    Block body;
};
/// `repeat ... until cond`
struct RepeatStmt {
    Block body;
    ExprPtr cond;
};
/// `if` / `elseif` branch: condition and body.
struct IfClause {
    Span span;
    ExprPtr cond;
    Block body;
    Span then_span;
};
/// `if ... then ... {elseif} [else] end`
struct IfStmt {
    std::vector<IfClause> clauses;
    std::unique_ptr<Block> else_body;
};
/// `for name = init, limit [, step] do ... end`
struct NumericForStmt {
    std::string var;
    Span var_span;
    ExprPtr init;
    ExprPtr limit;
    ExprPtr step;
    Block body;
    std::optional<Span> do_span;
    std::optional<TypeTerm> type_hint{};
};
/// `for a, b in exprs do ... end`
struct GenericForStmt {
    std::vector<LocalDecl> names;
    std::vector<ExprPtr> values;
    Block body;
};
/// `function a.b.c:m(...) ... end`
struct FunctionDeclStmt {
    std::vector<std::string> path;
    std::vector<Span> path_spans;
    std::string method;
    Span method_span;
    bool has_method = false;
    std::unique_ptr<Function> function;
};
/// `local function f(...) ... end`
struct LocalFunctionStmt {
    std::string name;
    Span name_span;
    std::unique_ptr<Function> function;
};
/// `goto name`
struct GotoStmt {
    std::string label;
    Span label_span;
};
/// `::name::`
struct LabelStmt {
    std::string name;
};
/// `break`
struct BreakStmt {};
/// `return [exprlist]` — always the last statement of its block.
struct ReturnStmt {
    std::vector<ExprPtr> values;
};

/// Node tags, in `Stmt::node` alternative order.
enum class StmtKind : unsigned char {
    empty, local, assign, call, do_, while_, repeat, if_,
    numeric_for, generic_for, function_decl, local_function,
    goto_, label, break_, return_
};

struct Stmt {
    Span span;
    std::variant<EmptyStmt, LocalStmt, AssignStmt, CallStmt, DoStmt, WhileStmt,
                 RepeatStmt, IfStmt, NumericForStmt, GenericForStmt,
                 FunctionDeclStmt, LocalFunctionStmt, GotoStmt, LabelStmt,
                 BreakStmt, ReturnStmt>
        node;

    StmtKind kind() const noexcept { return static_cast<StmtKind>(node.index()); }
    template <class T>
    const T* get() const noexcept {
        return std::get_if<T>(&node);
    }
    template <class T>
    T* get() noexcept {
        return std::get_if<T>(&node);
    }
};

static_assert(std::variant_size_v<decltype(Stmt::node)> == 16,
              "StmtKind must stay in step with Stmt::node alternatives");

/// A parsed chunk: one top-level block and source-ordered directive metadata.
/// `directives` is the stable field consumed by the AST serializer and by the
/// `meta` macro layer; directives never appear in `body`.
struct Chunk {
    Block body;
    Span span;
    std::vector<Directive> directives{};
};

// Chunk-level directive helpers declared in `directive.hpp`. They forward to
// the list primitives there, so the parser, serializer and `meta` layer all
// share one definition.
inline const Directive* find_directive(const Chunk& chunk, std::string_view name,
                                       std::string_view target) {
    return find_directive(chunk.directives, name, target);
}

inline std::vector<const Directive*> find_directives(const Chunk& chunk, std::string_view name,
                                                     std::string_view target) {
    return find_directives(chunk.directives, name, target);
}

inline std::vector<const Directive*> find_directives(const Chunk& chunk, std::string_view target) {
    return find_directives(chunk.directives, target);
}

inline std::vector<const Directive*> directives_for_statement(const Chunk& chunk,
                                                             Span statement_span) {
    return directives_for_statement(chunk.directives, statement_span);
}

inline std::vector<const Directive*> directives_for_statement(const Chunk& chunk,
                                                             const Stmt& statement) {
    return directives_for_statement(chunk.directives, statement.span);
}

/// True when the statement is `return` (must be the last of its block).
inline bool is_return(const Stmt& stmt) noexcept { return stmt.kind() == StmtKind::return_; }

// ---------------------------------------------------------------------------
// Deterministic dumping. `dump_expr` is a compact one-line S-expression used by
// precedence and shape assertions; `dump_ast` is an indented tree used by golden
// tests, by reviewers and by the IR owner. Neither reads source text, so the
// output depends only on the tree and is stable across compilers and locales.

namespace ast_detail {

inline std::string escape_string(std::string_view bytes) {
    std::string out = "\"";
    for (char raw : bytes) {
        const unsigned char c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20 || c >= 0x7f) {
                static const char* hex = "0123456789abcdef";
                out += "\\x";
                out += hex[(c >> 4) & 0xf];
                out += hex[c & 0xf];
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
    return out;
}

inline void type_text(const TypeTerm& term, std::string& out) {
    if (term.kind == TypeTerm::Kind::name) {
        out += term.name;
        return;
    }
    out += '(';
    type_text(term.children[0], out);
    switch (term.kind) {
    case TypeTerm::Kind::union_: out += " | "; break;
    case TypeTerm::Kind::intersection: out += " & "; break;
    case TypeTerm::Kind::arrow: out += " -> "; break;
    case TypeTerm::Kind::name: break;
    }
    type_text(term.children[1], out);
    out += ')';
}

inline void append_hint(std::string& out, const std::optional<TypeTerm>& hint) {
    if (hint) {
        out += ": ";
        type_text(*hint, out);
    }
}

inline std::string names_of(const std::vector<LocalDecl>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i != 0) out += ", ";
        out += names[i].name;
        append_hint(out, names[i].type_hint);
        if (names[i].attr == LocalAttr::const_) out += "<const>";
        if (names[i].attr == LocalAttr::close) out += "<close>";
    }
    return out;
}

inline std::string params_of(const Function& fn) {
    std::string out = "(";
    bool first = true;
    if (fn.method) {
        out += "self";
        first = false;
    }
    for (const auto& p : fn.params) {
        if (!first) out += " ";
        out += p.name;
        append_hint(out, p.type_hint);
        first = false;
    }
    if (fn.vararg) {
        if (!first) out += " ";
        out += "...";
    }
    out += ')';
    append_hint(out, fn.return_type_hint);
    return out;
}

// Forward declarations: expressions, statements and blocks are mutually
// recursive through anonymous functions and nested blocks.
inline void expr_inline(const Expr& expr, std::string& out);
inline void stmt_inline(const Stmt& stmt, std::string& out);
inline void block_inline(const Block& block, std::string& out);

inline const char* local_attr_text(LocalAttr attr) {
    switch (attr) {
    case LocalAttr::none: return "";
    case LocalAttr::const_: return "<const>";
    case LocalAttr::close: return "<close>";
    }
    return "";
}

inline void block_inline(const Block& block, std::string& out) {
    out += "(block";
    for (const auto& stmt : block.statements) {
        out += ' ';
        stmt_inline(*stmt, out);
    }
    out += ')';
}

inline void expr_list_inline(const std::vector<ExprPtr>& list, std::string& out) {
    for (const auto& item : list) {
        out += ' ';
        expr_inline(*item, out);
    }
}

inline void expr_inline(const Expr& expr, std::string& out) {
    switch (expr.kind()) {
    case ExprKind::nil: out += "nil"; break;
    case ExprKind::boolean: out += expr.get<BoolLit>()->value ? "true" : "false"; break;
    case ExprKind::integer: out += expr.get<IntLit>()->raw; break;
    case ExprKind::floating: out += expr.get<FloatLit>()->raw; break;
    case ExprKind::string: out += escape_string(expr.get<StringLit>()->bytes); break;
    case ExprKind::name: out += expr.get<NameExpr>()->name; break;
    case ExprKind::vararg: out += "..."; break;
    case ExprKind::unary: {
        const auto& n = *expr.get<UnaryExpr>();
        out += '(';
        out += to_string(n.op);
        out += ' ';
        expr_inline(*n.operand, out);
        out += ')';
        break;
    }
    case ExprKind::binary: {
        const auto& n = *expr.get<BinaryExpr>();
        out += '(';
        out += to_string(n.op);
        out += ' ';
        expr_inline(*n.lhs, out);
        out += ' ';
        expr_inline(*n.rhs, out);
        out += ')';
        break;
    }
    case ExprKind::index: {
        const auto& n = *expr.get<IndexExpr>();
        out += "(index ";
        expr_inline(*n.object, out);
        out += ' ';
        expr_inline(*n.key, out);
        out += ')';
        break;
    }
    case ExprKind::call: {
        const auto& n = *expr.get<CallExpr>();
        out += "(call ";
        expr_inline(*n.callee, out);
        expr_list_inline(n.args, out);
        out += ')';
        break;
    }
    case ExprKind::method_call: {
        const auto& n = *expr.get<MethodCallExpr>();
        out += "(method ";
        expr_inline(*n.object, out);
        out += ' ';
        out += n.method;
        expr_list_inline(n.args, out);
        out += ')';
        break;
    }
    case ExprKind::function: {
        const auto& fn = *expr.get<FunctionExpr>()->function;
        out += "(function ";
        out += params_of(fn);
        out += ' ';
        block_inline(fn.body, out);
        out += ')';
        break;
    }
    case ExprKind::table: {
        const auto& n = *expr.get<TableExpr>();
        out += "(table";
        for (const auto& field : n.fields) {
            switch (field.kind) {
            case TableFieldKind::array:
                out += " (array ";
                expr_inline(*field.value, out);
                out += ')';
                break;
            case TableFieldKind::named:
                out += " (named ";
                out += field.name;
                out += ' ';
                expr_inline(*field.value, out);
                out += ')';
                break;
            case TableFieldKind::keyed:
                out += " (keyed ";
                expr_inline(*field.key, out);
                out += ' ';
                expr_inline(*field.value, out);
                out += ')';
                break;
            }
        }
        out += ')';
        break;
    }
    case ExprKind::paren:
        out += "(paren ";
        expr_inline(*expr.get<ParenExpr>()->inner, out);
        out += ')';
        break;
    }
}

inline void stmt_inline(const Stmt& stmt, std::string& out) {
    switch (stmt.kind()) {
    case StmtKind::empty: out += "(empty)"; break;
    case StmtKind::local: {
        const auto& n = *stmt.get<LocalStmt>();
        out += "(local (";
        out += names_of(n.names);
        out += ')';
        expr_list_inline(n.values, out);
        out += ')';
        break;
    }
    case StmtKind::assign: {
        const auto& n = *stmt.get<AssignStmt>();
        out += "(assign (targets";
        expr_list_inline(n.targets, out);
        out += ") (values";
        expr_list_inline(n.values, out);
        out += "))";
        break;
    }
    case StmtKind::call:
        out += "(call ";
        expr_inline(*stmt.get<CallStmt>()->call, out);
        out += ')';
        break;
    case StmtKind::do_:
        out += "(do ";
        block_inline(stmt.get<DoStmt>()->body, out);
        out += ')';
        break;
    case StmtKind::while_: {
        const auto& n = *stmt.get<WhileStmt>();
        out += "(while (cond ";
        expr_inline(*n.cond, out);
        out += ") ";
        block_inline(n.body, out);
        out += ')';
        break;
    }
    case StmtKind::repeat: {
        const auto& n = *stmt.get<RepeatStmt>();
        out += "(repeat ";
        block_inline(n.body, out);
        out += " (until ";
        expr_inline(*n.cond, out);
        out += "))";
        break;
    }
    case StmtKind::if_: {
        const auto& n = *stmt.get<IfStmt>();
        out += "(if";
        for (const auto& clause : n.clauses) {
            out += " (branch (cond ";
            expr_inline(*clause.cond, out);
            out += ") ";
            block_inline(clause.body, out);
            out += ')';
        }
        if (n.else_body) {
            out += " (else ";
            block_inline(*n.else_body, out);
            out += ')';
        }
        out += ')';
        break;
    }
    case StmtKind::numeric_for: {
        const auto& n = *stmt.get<NumericForStmt>();
        out += "(for-num ";
        out += n.var;
        append_hint(out, n.type_hint);
        out += " (init ";
        expr_inline(*n.init, out);
        out += ") (limit ";
        expr_inline(*n.limit, out);
        out += ')';
        if (n.step) {
            out += " (step ";
            expr_inline(*n.step, out);
            out += ')';
        }
        out += ' ';
        block_inline(n.body, out);
        out += ')';
        break;
    }
    case StmtKind::generic_for: {
        const auto& n = *stmt.get<GenericForStmt>();
        out += "(for-in (";
        out += names_of(n.names);
        out += ") (values";
        expr_list_inline(n.values, out);
        out += ") ";
        block_inline(n.body, out);
        out += ')';
        break;
    }
    case StmtKind::function_decl: {
        const auto& n = *stmt.get<FunctionDeclStmt>();
        out += "(function-decl ";
        for (std::size_t i = 0; i < n.path.size(); ++i) {
            if (i != 0) out += '.';
            out += n.path[i];
        }
        if (n.has_method) {
            out += ':';
            out += n.method;
        }
        out += ' ';
        out += params_of(*n.function);
        out += ' ';
        block_inline(n.function->body, out);
        out += ')';
        break;
    }
    case StmtKind::local_function: {
        const auto& n = *stmt.get<LocalFunctionStmt>();
        out += "(local-function ";
        out += n.name;
        out += ' ';
        out += params_of(*n.function);
        out += ' ';
        block_inline(n.function->body, out);
        out += ')';
        break;
    }
    case StmtKind::goto_: out += "(goto " + stmt.get<GotoStmt>()->label + ")"; break;
    case StmtKind::label: out += "(label " + stmt.get<LabelStmt>()->name + ")"; break;
    case StmtKind::break_: out += "(break)"; break;
    case StmtKind::return_: {
        out += "(return";
        expr_list_inline(stmt.get<ReturnStmt>()->values, out);
        out += ')';
        break;
    }
    }
}

inline std::string expr_text(const Expr& expr) {
    std::string out;
    expr_inline(expr, out);
    return out;
}

inline void line(std::string& out, std::size_t depth, const std::string& text) {
    out.append(depth * 2, ' ');
    out += text;
    out += '\n';
}

inline void block_pretty(const Block& block, std::string& out, std::size_t depth);

inline void function_pretty(const Function& fn, std::string& out, std::size_t depth) {
    line(out, depth, std::string("params ") + params_of(fn));
    block_pretty(fn.body, out, depth);
}

inline void stmt_pretty(const Stmt& stmt, std::string& out, std::size_t depth) {
    switch (stmt.kind()) {
    case StmtKind::empty: line(out, depth, "empty"); break;
    case StmtKind::local: {
        const auto& n = *stmt.get<LocalStmt>();
        line(out, depth, "local " + names_of(n.names));
        for (const auto& value : n.values) line(out, depth + 1, "value " + expr_text(*value));
        break;
    }
    case StmtKind::assign: {
        const auto& n = *stmt.get<AssignStmt>();
        line(out, depth, "assign");
        for (const auto& target : n.targets) line(out, depth + 1, "target " + expr_text(*target));
        for (const auto& value : n.values) line(out, depth + 1, "value " + expr_text(*value));
        break;
    }
    case StmtKind::call: line(out, depth, "call " + expr_text(*stmt.get<CallStmt>()->call)); break;
    case StmtKind::do_:
        line(out, depth, "do");
        block_pretty(stmt.get<DoStmt>()->body, out, depth);
        break;
    case StmtKind::while_: {
        const auto& n = *stmt.get<WhileStmt>();
        line(out, depth, "while " + expr_text(*n.cond));
        block_pretty(n.body, out, depth);
        break;
    }
    case StmtKind::repeat: {
        const auto& n = *stmt.get<RepeatStmt>();
        line(out, depth, "repeat");
        block_pretty(n.body, out, depth);
        line(out, depth, "until " + expr_text(*n.cond));
        break;
    }
    case StmtKind::if_: {
        const auto& n = *stmt.get<IfStmt>();
        line(out, depth, "if");
        for (std::size_t i = 0; i < n.clauses.size(); ++i) {
            line(out, depth + 1, i == 0 ? "branch" : "elseif");
            line(out, depth + 2, "cond " + expr_text(*n.clauses[i].cond));
            block_pretty(n.clauses[i].body, out, depth + 2);
        }
        if (n.else_body) {
            line(out, depth + 1, "else");
            block_pretty(*n.else_body, out, depth + 2);
        }
        break;
    }
    case StmtKind::numeric_for: {
        const auto& n = *stmt.get<NumericForStmt>();
        std::string head = "for-num " + n.var;
        append_hint(head, n.type_hint);
        line(out, depth, head);
        line(out, depth + 1, "init " + expr_text(*n.init));
        line(out, depth + 1, "limit " + expr_text(*n.limit));
        if (n.step) line(out, depth + 1, "step " + expr_text(*n.step));
        block_pretty(n.body, out, depth + 1);
        break;
    }
    case StmtKind::generic_for: {
        const auto& n = *stmt.get<GenericForStmt>();
        line(out, depth, "for-in " + names_of(n.names));
        for (const auto& value : n.values) line(out, depth + 1, "value " + expr_text(*value));
        block_pretty(n.body, out, depth + 1);
        break;
    }
    case StmtKind::function_decl: {
        const auto& n = *stmt.get<FunctionDeclStmt>();
        std::string head = "function-decl ";
        for (std::size_t i = 0; i < n.path.size(); ++i) {
            if (i != 0) head += '.';
            head += n.path[i];
        }
        if (n.has_method) {
            head += ':';
            head += n.method;
        }
        line(out, depth, head);
        function_pretty(*n.function, out, depth + 1);
        break;
    }
    case StmtKind::local_function: {
        const auto& n = *stmt.get<LocalFunctionStmt>();
        line(out, depth, "local-function " + n.name);
        function_pretty(*n.function, out, depth + 1);
        break;
    }
    case StmtKind::goto_: line(out, depth, "goto " + stmt.get<GotoStmt>()->label); break;
    case StmtKind::label: line(out, depth, "label " + stmt.get<LabelStmt>()->name); break;
    case StmtKind::break_: line(out, depth, "break"); break;
    case StmtKind::return_: {
        line(out, depth, "return");
        for (const auto& value : stmt.get<ReturnStmt>()->values)
            line(out, depth + 1, "value " + expr_text(*value));
        break;
    }
    }
}

inline void block_pretty(const Block& block, std::string& out, std::size_t depth) {
    line(out, depth, "block");
    for (const auto& stmt : block.statements) stmt_pretty(*stmt, out, depth + 1);
}

}  // namespace ast_detail

/// Compact one-line S-expression for an expression; stable across compilers.
inline std::string dump_expr(const Expr& expr) { return ast_detail::expr_text(expr); }

/// Compact one-line S-expression for a statement, including nested blocks.
inline std::string dump_stmt(const Stmt& stmt) {
    std::string out;
    ast_detail::stmt_inline(stmt, out);
    return out;
}

/// Indented tree for a block, without a trailing blank line.
inline std::string dump_ast(const Block& block) {
    std::string out;
    ast_detail::block_pretty(block, out, 0);
    return out;
}

/// Indented tree for a whole chunk.
inline std::string dump_ast(const Chunk& chunk) { return dump_ast(chunk.body); }

}  // namespace ccamr
