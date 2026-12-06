#pragma once

#include "EBNF.hpp"
#include "RecursiveDescent.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace firestone::lr {

struct LLConflict {
    Symbol nonterminal;
    Symbol lookahead;
    // Indices into Grammar::productions(); all competing productions.
    std::vector<std::size_t> productions;
};

class LLTable {
public:
    explicit LLTable(Grammar grammar)
        : grammar_(std::move(grammar)), first_(analyze(grammar_)), follow_(first_.follow(grammar_)),
          rows_(grammar_.symbols().size()) {
        const auto count = grammar_.symbols().size();
        findLeftRecursion();
        std::vector<std::map<Symbol, std::vector<std::size_t>>> candidates(count);
        for (std::size_t i = 0; i < grammar_.productions().size(); ++i) {
            const auto& production = grammar_.productions()[i];
            auto predict = first_.sequence(production.rhs);
            if (predict.nullable) {
                const auto& follow = follow_[production.lhs];
                predict.terminals.insert(follow.begin(), follow.end());
            }
            for (const auto token : predict.terminals) candidates[production.lhs][token].push_back(i);
        }
        for (Symbol lhs = 0; lhs < count; ++lhs) {
            for (auto& cell : candidates[lhs]) {
                if (cell.second.size() == 1) rows_[lhs].emplace(cell.first, cell.second.front());
                else conflicts_.push_back({lhs, cell.first, std::move(cell.second)});
            }
        }
    }

    const Grammar& grammar() const noexcept { return grammar_; }
    bool nullable(Symbol symbol) const { return first_.nullable(symbol); }
    const std::set<Symbol>& first(Symbol symbol) const { return first_.first(symbol); }
    const std::set<Symbol>& follow(Symbol symbol) const { return follow_.at(symbol); }
    const std::vector<LLConflict>& conflicts() const noexcept { return conflicts_; }
    // One closed left-corner cycle (including paths through nullable prefixes), or empty.
    const std::vector<Symbol>& leftRecursion() const noexcept { return leftRecursion_; }
    bool isLL1() const noexcept { return !rows_.empty() && conflicts_.empty() && leftRecursion_.empty(); }

    // A conflicting or absent cell has no unique production.
    const std::map<Symbol, std::size_t>& row(Symbol lhs) const { return rows_.at(lhs); }
    std::optional<std::size_t> lookup(Symbol lhs, Symbol lookahead) const {
        const auto& entries = row(lhs);
        const auto it = entries.find(lookahead);
        if (it == entries.end()) return std::nullopt;
        return it->second;
    }

    void requireLL1() const {
        if (rows_.empty()) throw std::invalid_argument("missing LL(1) table rows");
        if (!leftRecursion_.empty()) {
            std::string error = "LL(1) does not support left recursion: ";
            for (std::size_t i = 0; i < leftRecursion_.size(); ++i) {
                if (i != 0) error += " -> ";
                error += grammar_.symbols()[leftRecursion_[i]].name;
            }
            throw std::invalid_argument(error);
        }
        if (!conflicts_.empty()) {
            const auto& conflict = conflicts_.front();
            const auto lookahead = conflict.lookahead == grammar_.eof()
                ? std::string("EOF") : grammar_.symbols()[conflict.lookahead].name;
            std::string error = "LL(1) conflict for " + grammar_.symbols()[conflict.nonterminal].name
                + " on " + lookahead + ": productions";
            for (const auto index : conflict.productions) error += " " + std::to_string(index);
            throw std::invalid_argument(error);
        }
    }

private:
    static detail::GrammarFirst analyze(const Grammar& grammar) {
        grammar.validate();
        return detail::GrammarFirst(grammar);
    }

    void findLeftRecursion() {
        std::vector<std::vector<Symbol>> edges(grammar_.symbols().size());
        for (const auto& production : grammar_.productions()) {
            for (const auto symbol : production.rhs) {
                if (grammar_.symbols()[symbol].terminal) break;
                edges[production.lhs].push_back(symbol);
                if (!first_.nullable(symbol)) break;
            }
        }

        // Iterative depth-first traversal: only a back edge to an active
        // ancestor represents a cycle.
        std::vector<unsigned char> color(edges.size());
        std::vector<std::pair<Symbol, std::size_t>> path;
        for (Symbol root = 0; root < edges.size(); ++root) {
            if (color[root] != 0) continue;
            path.emplace_back(root, 0);
            color[root] = 1;
            while (!path.empty()) {
                auto& frame = path.back();
                if (frame.second == edges[frame.first].size()) {
                    color[frame.first] = 2;
                    path.pop_back();
                    continue;
                }
                const auto child = edges[frame.first][frame.second++];
                if (color[child] == 1) {
                    const auto begin = std::find_if(path.begin(), path.end(),
                        [child](const auto& entry) { return entry.first == child; });
                    for (auto it = begin; it != path.end(); ++it) leftRecursion_.push_back(it->first);
                    leftRecursion_.push_back(child);
                    return;
                }
                if (color[child] == 0) {
                    color[child] = 1;
                    path.emplace_back(child, 0);
                }
            }
        }
    }

    Grammar grammar_;
    detail::GrammarFirst first_;
    std::vector<std::set<Symbol>> follow_;
    std::vector<std::map<Symbol, std::size_t>> rows_;
    std::vector<LLConflict> conflicts_;
    std::vector<Symbol> leftRecursion_;
};

struct LLSyntaxError {
    std::size_t position; // Token index; tokens.size() at end of input.
    Symbol found;         // Grammar::eof() when input is exhausted.
    std::vector<Symbol> expected;
};

namespace detail {

template<class Lookup, class Expected>
bool runLL(const Grammar& grammar, const std::vector<Symbol>& tokens,
           Lookup lookup, Expected expected, std::vector<ProductionExpansion>* trace,
           LLSyntaxError* error = nullptr) {
    validateInput(grammar, tokens);
    RecursiveDescent cursor(tokens);
    struct Frame { std::size_t production, next, expansion; };
    std::vector<Frame> stack;
    const auto lookahead = [&] { return cursor.peek().value_or(grammar.eof()); };
    const auto failTerminal = [&](Symbol symbol) {
        if (error) *error = {cursor.position(), lookahead(), {symbol}};
        return false;
    };
    const auto enter = [&](Symbol symbol) {
        const auto token = lookahead();
        const auto production = lookup(symbol, token);
        if (!production) {
            if (error) *error = {cursor.position(), token, expected(symbol)};
            return false;
        }
        stack.push_back({*production, 0, trace ? trace->size() : 0});
        if (trace) trace->push_back({*production, cursor.position(), 0});
        return true;
    };
    if (!enter(grammar.start())) return false;
    while (!stack.empty()) {
        auto& frame = stack.back();
        const auto& rhs = grammar.productions()[frame.production].rhs;
        if (frame.next == rhs.size()) {
            if (trace) (*trace)[frame.expansion].end = cursor.position();
            stack.pop_back();
            continue;
        }
        const auto symbol = rhs[frame.next++];
        if (grammar.symbols()[symbol].terminal) {
            if (!cursor.consume(symbol)) return failTerminal(symbol);
        } else if (!enter(symbol)) {
            return false;
        }
    }
    return cursor.atEnd() || failTerminal(grammar.eof());
}

} // namespace detail

class LLTableDriven {
public:
    explicit LLTableDriven(Grammar grammar) : LLTableDriven(LLTable(std::move(grammar))) {}
    explicit LLTableDriven(LLTable table) : table_(std::move(table)) { table_.requireLL1(); }

    const LLTable& table() const noexcept { return table_; }

    bool accepts(const std::vector<Symbol>& tokens) const { return run(tokens, nullptr); }

    std::optional<ParseNode> parse(const std::vector<Symbol>& tokens) const {
        std::vector<detail::ProductionExpansion> trace;
        if (!run(tokens, &trace)) return std::nullopt;
        return detail::replayProductions(table_.grammar(), trace);
    }

    // Reports lookaheads for the failing table row, or the literal terminal
    // (including EOF) required by the stack. Invalid input symbols still throw.
    std::variant<ParseNode, LLSyntaxError> parseWithDiagnostics(const std::vector<Symbol>& tokens) const {
        LLSyntaxError error{};
        std::vector<detail::ProductionExpansion> trace;
        if (run(tokens, &trace, &error)) return detail::replayProductions(table_.grammar(), trace);
        return error;
    }

private:
    bool run(const std::vector<Symbol>& tokens, std::vector<detail::ProductionExpansion>* trace,
             LLSyntaxError* error = nullptr) const {
        return detail::runLL(table_.grammar(), tokens,
            [&](Symbol rule, Symbol token) { return table_.lookup(rule, token); },
            [&](Symbol rule) {
                const auto& row = table_.row(rule);
                std::vector<Symbol> expected;
                expected.reserve(row.size());
                for (const auto& entry : row) expected.push_back(entry.first);
                return expected;
            }, trace, error);
    }

    LLTable table_;
};

} // namespace firestone::lr
