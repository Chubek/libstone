#pragma once

#include "aurocks/Compiler.hpp"
#include "firestone/liblr/ParserGenerator.hpp"

#include <utility>

namespace aurocks::detail {

namespace lr = firestone::lr;

inline constexpr std::string_view NonterminalPrefix = "nonterminal:";
inline constexpr std::string_view RegexPrefix = "regex:";
inline constexpr std::string_view LiteralPrefix = "literal:";

// Keep terminals with identical spelling but different kinds distinct.
inline std::string lrTerminalName(const Symbol& symbol) {
    return std::string(symbol.kind == SymbolKind::regex ? RegexPrefix : LiteralPrefix) + symbol.text;
}

inline lr::Grammar toLiblr(const Grammar& grammar) {
    lr::Grammar adapted;
    const auto nonterminal = [&](const std::string& name) {
        return adapted.nonterminal(std::string(NonterminalPrefix) + name);
    };
    for (const auto& rule : grammar.rules)
        nonterminal(rule.lhs);
    adapted.setStart(nonterminal(grammar.start));
    for (const auto& rule : grammar.rules) {
        std::vector<lr::Symbol> rhs;
        rhs.reserve(rule.rhs.size());
        for (const auto& symbol : rule.rhs) {
            if (symbol.kind == SymbolKind::nonterminal)
                rhs.push_back(nonterminal(symbol.text));
            else if (symbol.kind != SymbolKind::empty)
                rhs.push_back(adapted.terminal(lrTerminalName(symbol)));
        }
        adapted.addProduction(nonterminal(rule.lhs), std::move(rhs));
    }
    return adapted;
}

inline lr::LRMode lrMode(std::string_view algorithm) {
    if (algorithm == "slr1") return lr::LRMode::slr1;
    if (algorithm == "lalr1") return lr::LRMode::lalr1;
    return lr::LRMode::canonicalLR1;
}

} // namespace aurocks::detail
