#pragma once
/// @file directive.hpp
/// @implstring Source metadata for CCAMR directives with optional identifier
/// parameters and a string payload, plus lookup helpers shared by the parser, the AST
/// serializer and the `meta` procedural-macro layer.
///
/// Directives are lexed as `directive_open` + ordinary tokens and removed from
/// the Lua token stream by the parser, so they never become statements,
/// expressions or runtime values. They are collected in source order in
/// `Chunk::directives`. A directive is either chunk-wide (no `#target`) or
/// attached to a named target. `statement_span`/`has_statement` additionally
/// record the nearest statement that contains or immediately follows the
/// directive, giving a macro a stable source region to inspect or rewrite.
///
/// Grammar (deliberately small; whitespace and comments are skipped by the
/// lexer, and parentheses do not nest):
///
///     directive := '{!' Name [ '#' Name ] [ ':' (String | '(' [ Name { ',' Name } [ ',' String ] ] ')') ] '}'
///
/// A second `{!` before the closing `}` is a syntax error, so directives cannot
/// nest. `meta` owns execution of any transform a directive requests; this
/// header only describes the annotation.
#include "diagnostic.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ccamr {

/// Defined in `ast.hpp`; forward-declared so the `Chunk` overloads below can be
/// declared next to `Directive` without an include cycle.
struct Chunk;
struct Stmt;

/// A non-executable annotation. The target is a label, independent of Lua
/// bindings; an empty target marks a chunk-wide directive.
struct Directive {
    std::string name;
    std::string target;
    std::vector<std::string> params;
    Span span;
    /// Nearest statement that contains the directive, or that immediately
    /// follows it when the directive sits between statements. Default when the
    /// directive trails its block with no following statement.
    Span statement_span{};
    bool has_statement = false;
    /// String payload, either on its own or after the last identifier parameter.
    std::optional<std::string> value{};
};

// ---------------------------------------------------------------------------
// Lookup over a directive list. These are the primitives; the `Chunk` overloads
// below simply forward to them.
// ---------------------------------------------------------------------------

/// First directive with exactly `name` and `target` (empty target = global).
inline const Directive* find_directive(const std::vector<Directive>& directives,
                                       std::string_view name, std::string_view target = {}) {
    for (const Directive& directive : directives)
        if (directive.name == name && directive.target == target) return &directive;
    return nullptr;
}

/// Every directive with exactly `name` and `target`, in source order.
inline std::vector<const Directive*> find_directives(const std::vector<Directive>& directives,
                                                     std::string_view name,
                                                     std::string_view target) {
    std::vector<const Directive*> found;
    for (const Directive& directive : directives)
        if (directive.name == name && directive.target == target) found.push_back(&directive);
    return found;
}

/// Every directive attached to `target` (empty target = global), any name.
inline std::vector<const Directive*> find_directives(const std::vector<Directive>& directives,
                                                     std::string_view target) {
    std::vector<const Directive*> found;
    for (const Directive& directive : directives)
        if (directive.target == target) found.push_back(&directive);
    return found;
}

/// Every directive associated with the statement at `statement_span`.
inline std::vector<const Directive*> directives_for_statement(
    const std::vector<Directive>& directives, Span statement_span) {
    std::vector<const Directive*> found;
    for (const Directive& directive : directives)
        if (directive.has_statement &&
            directive.statement_span.begin.offset == statement_span.begin.offset &&
            directive.statement_span.end.offset == statement_span.end.offset)
            found.push_back(&directive);
    return found;
}

// ---------------------------------------------------------------------------
// Chunk-level convenience wrappers. Declared here and defined inline in
// `ast.hpp` (after `Chunk` is complete) so including `ast.hpp` is enough.
// ---------------------------------------------------------------------------

/// First directive in `chunk` with `name` and `target` (empty = global).
inline const Directive* find_directive(const Chunk& chunk, std::string_view name,
                                       std::string_view target = {});

/// Every directive in `chunk` with `name` and `target`, in source order.
inline std::vector<const Directive*> find_directives(const Chunk& chunk, std::string_view name,
                                                     std::string_view target);

/// Every directive in `chunk` attached to `target` (empty = global), any name.
inline std::vector<const Directive*> find_directives(const Chunk& chunk, std::string_view target);

/// Every directive in `chunk` associated with the statement at `statement_span`.
inline std::vector<const Directive*> directives_for_statement(const Chunk& chunk,
                                                             Span statement_span);

/// Every directive in `chunk` associated with `statement`.
inline std::vector<const Directive*> directives_for_statement(const Chunk& chunk,
                                                             const Stmt& statement);

}  // namespace ccamr
