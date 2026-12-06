#pragma once

#include "ContextFreeGrammar.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace firestone::lr {

// A consistently right- or left-linear grammar over liblr terminal symbols.
// Empty productions and unit productions are permitted in either orientation.
class RegularGrammar {
public:
    enum class Orientation { RightLinear, LeftLinear };

    explicit RegularGrammar(Orientation orientation = Orientation::RightLinear)
        : orientation_(orientation) {}

    explicit RegularGrammar(ContextFreeGrammar grammar, Orientation orientation = Orientation::RightLinear)
        : grammar_(std::move(grammar)), orientation_(orientation) {
        grammar_.validate();
        for (const auto& production : grammar_.productions()) requireLinear(production.rhs);
    }

    Orientation orientation() const noexcept { return orientation_; }
    const ContextFreeGrammar& grammar() const noexcept { return grammar_; }
    const std::vector<GrammarSymbol>& symbols() const { return grammar_.symbols(); }
    const std::vector<Production>& productions() const { return grammar_.productions(); }
    Symbol start() const { return grammar_.start(); }
    Symbol eof() const { return grammar_.eof(); }
    std::optional<Symbol> findTerminal(std::string_view name) const { return grammar_.findTerminal(name); }
    std::optional<Symbol> findNonterminal(std::string_view name) const { return grammar_.findNonterminal(name); }

    Symbol terminal(std::string name) { return grammar_.terminal(std::move(name)); }
    Symbol nonterminal(std::string name) { return grammar_.nonterminal(std::move(name)); }
    void setStart(Symbol symbol) { grammar_.setStart(symbol); }

    std::size_t addProduction(Symbol lhs, std::vector<Symbol> rhs) {
        requireLinear(rhs);
        return grammar_.addProduction(lhs, std::move(rhs));
    }

    void validate() const { grammar_.validate(); }

private:
    void requireLinear(const std::vector<Symbol>& rhs) const {
        for (std::size_t i = 0; i < rhs.size(); ++i) {
            const auto symbol = rhs[i];
            if (symbol >= symbols().size() || symbol == eof())
                throw std::invalid_argument("invalid production RHS symbol");
            if (symbols()[symbol].terminal) continue;
            const auto end = orientation_ == Orientation::RightLinear ? rhs.size() - 1 : 0;
            if (i != end) throw std::invalid_argument("production does not match regular grammar orientation");
        }
    }

    ContextFreeGrammar grammar_;
    Orientation orientation_;
};

inline GrammarTree grammarTree(const RegularGrammar& grammar) {
    return grammarTree(grammar.grammar());
}

inline GrammarDAG grammarDAG(const RegularGrammar& grammar) {
    return grammarDAG(grammar.grammar());
}

} // namespace firestone::lr
