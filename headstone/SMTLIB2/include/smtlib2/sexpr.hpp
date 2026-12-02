#pragma once
#include "lexer.hpp"
#include <string>
#include <utility>
#include <vector>

namespace smtlib2 {
struct SExpr {
    bool is_list = false;
    TokenKind kind = TokenKind::atom;
    std::string atom;
    std::vector<SExpr> children;
    Span span;
    bool failed = false;
};
namespace detail {
inline std::vector<SExpr> parse_tokens(std::vector<Token>::iterator first, std::vector<Token>::iterator last, Limits limits) {
    std::vector<SExpr> roots;
    std::vector<SExpr> stack;
    for (; first != last; ++first) {
        auto& t = *first;
        if (t.kind == TokenKind::lparen) {
            if (stack.size() >= limits.max_depth)
                throw Error(t.span, "nesting limit exceeded", ErrorCategory::resource_limit);
            SExpr e; e.is_list = true; e.span = t.span; stack.push_back(std::move(e));
        } else if (t.kind == TokenKind::rparen) {
            if (stack.empty()) throw Error(t.span, "unexpected ')'", ErrorCategory::syntax);
            SExpr e = std::move(stack.back()); stack.pop_back(); e.span.end = t.span.end;
            if (stack.empty()) roots.push_back(std::move(e)); else stack.back().children.push_back(std::move(e));
        } else {
            SExpr e; e.kind = t.kind; e.atom = std::move(t.text); e.span = t.span;
            if (stack.empty()) roots.push_back(std::move(e)); else stack.back().children.push_back(std::move(e));
        }
    }
    if (!stack.empty()) throw Error(stack.back().span, "unclosed '('", ErrorCategory::syntax);
    return roots;
}
}
/// @implstring Keep the concrete tree lossless with respect to token spelling,
/// while normalizing whitespace and dropping comments. Parsing enforces byte,
/// token, and list-depth limits. This API is fail-fast: lexing completes before
/// parsing, the first detected error throws, and no partial tree is returned.
/// parse_recover is a separate opt-in concrete reader: failed nodes mark
/// discarded lexical units, unexpected closing parentheses, and incomplete
/// lists. Diagnostics have byte spans and are sorted by position. Recovery
/// resumes at lexical-unit boundaries, so malformed delimited text consumes
/// through its closing delimiter or EOF. Resource errors terminate recovery.
/// A failed node is not valid syntax; print() rejects a tree containing one.
/// Recovery does not validate typed command grammar or execute any commands.
inline std::vector<SExpr> parse(std::string_view input, Limits limits = {}) {
    auto tokens = lex(input, limits);
    return detail::parse_tokens(tokens.begin(), tokens.end(), limits);
}
struct RecoveryResult {
    std::vector<SExpr> roots;
    std::vector<Error> diagnostics;
};

inline RecoveryResult parse_recover(std::string_view input, Limits limits = {}) {
    RecoveryResult result;
    auto tokens = lex_impl(input, limits, &result.diagnostics);
    // Lexing is completed first, just as in parse(); lexical diagnostics are
    // ordered by source position together with subsequent syntax diagnostics.
    std::vector<SExpr> stack;
    auto append = [&](SExpr node) {
        if (stack.empty()) result.roots.push_back(std::move(node));
        else stack.back().children.push_back(std::move(node));
    };
    bool exhausted = !result.diagnostics.empty()
        && result.diagnostics.back().category() == ErrorCategory::resource_limit;
    bool depth_exhausted = false;
    Span cutoff;
    for (auto& token : tokens) {
        if (token.kind == TokenKind::lparen) {
            if (stack.size() >= limits.max_depth) {
                SExpr failed; failed.failed = true; failed.span = token.span;
                append(std::move(failed));
                depth_exhausted = true;
                cutoff = token.span;
                break;
            }
            SExpr node; node.is_list = true; node.span = token.span;
            stack.push_back(std::move(node));
        } else if (token.kind == TokenKind::rparen) {
            if (stack.empty()) {
                result.diagnostics.emplace_back(token.span, "unexpected ')'", ErrorCategory::syntax);
                SExpr failed; failed.failed = true; failed.span = token.span;
                append(std::move(failed));
            } else {
                SExpr node = std::move(stack.back()); stack.pop_back(); node.span.end = token.span.end;
                append(std::move(node));
            }
        } else {
            SExpr node; node.kind = token.kind; node.atom = std::move(token.text); node.span = token.span;
            node.failed = token.kind == TokenKind::failed;
            append(std::move(node));
        }
    }
    if (depth_exhausted) {
        result.diagnostics.erase(std::remove_if(result.diagnostics.begin(), result.diagnostics.end(),
            [cutoff](const Error& error) { return error.span().begin.offset >= cutoff.begin.offset; }), result.diagnostics.end());
        result.diagnostics.emplace_back(cutoff, "nesting limit exceeded", ErrorCategory::resource_limit);
    }
    // Keep every parsed child while explicitly marking each incomplete list.
    // A resource error already explains truncation; do not invent EOF errors.
    while (!stack.empty()) {
        SExpr node = std::move(stack.back()); stack.pop_back();
        if (!exhausted && !depth_exhausted)
            result.diagnostics.emplace_back(node.span, "unclosed '('", ErrorCategory::syntax);
        node.failed = true;
        if (!node.children.empty()) node.span.end = node.children.back().span.end;
        append(std::move(node));
    }
    std::sort(result.diagnostics.begin(), result.diagnostics.end(),
        [](const Error& a, const Error& b) {
            if (a.span().begin.offset != b.span().begin.offset)
                return a.span().begin.offset < b.span().begin.offset;
            if (a.span().end.offset != b.span().end.offset)
                return a.span().end.offset < b.span().end.offset;
            if (a.category() != b.category()) return a.category() < b.category();
            return std::string_view(a.what()) < b.what();
        });
    return result;
}
inline std::string print(const SExpr& e) {
    if (e.failed) throw Error(e.span, "cannot print an incomplete or invalid S-expression", ErrorCategory::syntax);
    if (!e.is_list) return e.atom;
    std::string result = "(";
    struct Frame { const SExpr* list; std::size_t next = 0; };
    std::vector<Frame> stack{{&e}};
    while (!stack.empty()) {
        auto& frame = stack.back();
        if (frame.next == frame.list->children.size()) {
            result += ')';
            stack.pop_back();
            continue;
        }
        if (frame.next != 0) result += ' ';
        const auto& child = frame.list->children[frame.next++];
        if (child.failed)
            throw Error(child.span, "cannot print an incomplete or invalid S-expression", ErrorCategory::syntax);
        if (child.is_list) {
            result += '(';
            stack.push_back({&child});
        } else {
            result += child.atom;
        }
    }
    return result;
}
}
