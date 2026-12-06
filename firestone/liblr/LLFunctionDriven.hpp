#pragma once

#include "LLTableDriven.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace firestone::lr {

// Compiles each nonterminal into a callable lookahead decision tree.
// An explicit stack drives the selected productions, including right recursion.
class LLFunctionDriven {
public:
    explicit LLFunctionDriven(Grammar grammar) : LLFunctionDriven(LLTable(std::move(grammar))) {}
    explicit LLFunctionDriven(LLTable table) : grammar_(table.grammar()) {
        table.requireLL1();
        rules_.resize(grammar_.symbols().size());
        for (Symbol rule = 0; rule < rules_.size(); ++rule) {
            if (grammar_.symbols()[rule].terminal) continue;
            const auto& row = table.row(rule);
            const std::vector<Case> choices(row.begin(), row.end());
            rules_[rule] = compile(choices, 0, choices.size());
        }
    }

    const Grammar& grammar() const noexcept { return grammar_; }

    bool accepts(const std::vector<Symbol>& tokens) const { return run(tokens, nullptr); }

    std::optional<ParseNode> parse(const std::vector<Symbol>& tokens) const {
        std::vector<detail::ProductionExpansion> trace;
        if (!run(tokens, &trace)) return std::nullopt;
        return detail::replayProductions(grammar_, trace);
    }

private:
    using Case = std::pair<Symbol, std::size_t>;
    using Rule = std::function<std::optional<std::size_t>(Symbol)>;

    static Rule compile(const std::vector<Case>& choices, std::size_t lo, std::size_t hi) {
        if (lo == hi)
            return [](Symbol) -> std::optional<std::size_t> { return std::nullopt; };
        const auto middle = lo + (hi - lo) / 2;
        const auto& choice = choices[middle];
        return [choice,
                less = compile(choices, lo, middle), more = compile(choices, middle + 1, hi)]
               (Symbol token) -> std::optional<std::size_t> {
            if (token < choice.first) return less(token);
            if (token > choice.first) return more(token);
            return choice.second;
        };
    }

    bool run(const std::vector<Symbol>& tokens, std::vector<detail::ProductionExpansion>* trace) const {
        return detail::runLL(grammar_, tokens,
            [&](Symbol rule, Symbol token) { return rules_[rule](token); },
            [](Symbol) { return std::vector<Symbol>{}; }, trace);
    }

    Grammar grammar_;
    std::vector<Rule> rules_;
};

} // namespace firestone::lr
