#pragma once

#include "Common.hpp"

#include <iterator>
#include <variant>

namespace firestone::meta {

// Wrap a template for use as nested quotation syntax.
inline Syntax quote(Syntax body) {
    SyntaxList operand;
    operand.push_back(std::move(body));
    return {SyntaxKind::quote, {}, std::move(operand), 0};
}

using QuoteValue = std::variant<Syntax, SyntaxList>;
using QuoteEvaluator = std::function<QuoteValue(const Syntax&)>;

namespace detail {

inline Syntax quasiquote_node(const Syntax& node, std::size_t depth,
                              const QuoteEvaluator& evaluate) {
    switch (node.kind) {
    case SyntaxKind::quote:
        return quote(quasiquote_node(node.children.front(), depth + 1, evaluate));
    case SyntaxKind::unquote:
    case SyntaxKind::splice: {
        if (depth > 1) {
            SyntaxList operand;
            operand.push_back(quasiquote_node(node.children.front(), depth - 1, evaluate));
            return {node.kind, {}, std::move(operand), 0};
        }
        if (node.kind == SyntaxKind::splice)
            throw std::invalid_argument("active splice requires a form child list");
        auto value = evaluate(node.children.front());
        auto* syntax = std::get_if<Syntax>(&value);
        if (!syntax) throw std::invalid_argument("unquote requires a single syntax value");
        validate_syntax(*syntax);
        return std::move(*syntax);
    }
    case SyntaxKind::form: {
        SyntaxList children;
        children.reserve(node.children.size());
        for (const auto& child : node.children) {
            if (depth != 1 || child.kind != SyntaxKind::splice) {
                children.push_back(quasiquote_node(child, depth, evaluate));
                continue;
            }
            auto value = evaluate(child.children.front());
            auto* list = std::get_if<SyntaxList>(&value);
            if (!list) throw std::invalid_argument("splice requires a syntax list");
            for (const auto& element : *list) validate_syntax(element);
            children.insert(children.end(), std::make_move_iterator(list->begin()),
                            std::make_move_iterator(list->end()));
        }
        return Syntax::form(node.text, std::move(children), node.scope);
    }
    case SyntaxKind::identifier:
    case SyntaxKind::atom:
        return node;
    }
    throw std::invalid_argument("unknown syntax kind");
}

} // namespace detail

// Evaluate the body of one quotation at depth one. Nested quotes raise depth;
// nested escapes are preserved and lower the depth of their operands. Active
// escapes pass their operands verbatim to evaluate, in left-to-right order.
// Unquote inserts one Syntax. An active splice inserts a SyntaxList (possibly
// empty) and is only allowed in a form's child list. Inserted syntax keeps
// its scopes and is not traversed again. Invalid syntax, placement or result
// types throw std::invalid_argument.
inline Syntax quasiquote(const Syntax& body, const QuoteEvaluator& evaluate) {
    validate_syntax(body);
    return detail::quasiquote_node(body, 1, evaluate);
}

} // namespace firestone::meta
