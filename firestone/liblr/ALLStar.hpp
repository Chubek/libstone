#pragma once

#include "ATN.hpp"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace firestone::lr {

// Adaptive LL(*) for the CFG-derived ATN. Following Parr, Harwell and Fisher
// (Adaptive LL(*) Parsing, sections 5.1–5.3), SLL builds one lookahead DFA per
// decision. Conflicts retry from the original position with the real return
// stack; full-context results never enter the DFA. Only the chosen production
// is executed. Remaining ambiguities favor the earliest production.
//
// The input is a complete token vector (no EOF token). Grammar and ATN have no
// predicates or actions. Left recursion, including through nullable prefixes,
// must be removed before construction.
class ALLStar {
public:
    explicit ALLStar(Grammar grammar) : ALLStar(ATN(std::move(grammar))) {}

    explicit ALLStar(ATN atn)
        : atn_(std::move(atn)), productions_(grammar().symbols().size()),
          callers_(atn_.states().size()), cache_(std::make_shared<Cache>(productions_.size())) {
        requireNoLeftRecursion();
        for (std::size_t p = 0; p < grammar().productions().size(); ++p)
            productions_[grammar().productions()[p].lhs].push_back(p);
        for (const auto& arcs : atn_.states())
            for (const auto& arc : arcs)
                if (arc.kind == ATN::ArcKind::call)
                    callers_[*atn_.exit(arc.symbol)].push_back(arc.target);
    }

    const Grammar& grammar() const noexcept { return atn_.grammar(); }
    const ATN& atn() const noexcept { return atn_; }

    bool accepts(const std::vector<Symbol>& tokens) const {
        return run(tokens, nullptr);
    }

    std::optional<ParseNode> parse(const std::vector<Symbol>& tokens) const {
        // Rejected input only discards flat vectors, even for deep recursion.
        std::vector<detail::ProductionExpansion> trace;
        if (!run(tokens, &trace)) return std::nullopt;
        return detail::replayProductions(grammar(), trace);
    }

    // Copies can reuse compiled lookahead. Clearing affects all such copies.
    void clearCache() const {
        const std::lock_guard<std::mutex> lock(cache_->mutex);
        for (auto& decision : cache_->decisions) decision = {};
        cache_->contexts = Contexts{};
    }

private:
    using State = ATN::StateId;
    using ContextId = std::size_t;
    // The sentinel return address marks the bottom of a prediction context.
    static constexpr State bottom = std::numeric_limits<State>::max();
    static constexpr ContextId empty = 0;

    // Interned, immutable graph-structured stacks. Each node is a sorted list
    // of return addresses with their parent contexts. A lone bottom is a
    // wildcard in SLL and an empty stack in LL. A shared top is merged once.
    class Contexts {
    public:
        using Node = std::vector<std::pair<State, ContextId>>;

        ContextId push(State slot, ContextId parent) { return intern({{slot, parent}}); }
        const Node& operator[](ContextId id) const { return nodes_[id]; }

        ContextId merge(ContextId a, ContextId b, bool sll) {
            if (a == b) return a;
            if (sll && (a == empty || b == empty)) return empty;
            const auto key = std::make_pair(std::min(a, b), std::max(a, b));
            const auto known = merges_.find(key);
            if (known != merges_.end()) return known->second;

            const auto& left = nodes_[a];
            const auto& right = nodes_[b];
            Node joined;
            auto i = left.begin();
            auto j = right.begin();
            while (i != left.end() && j != right.end()) {
                if (i->first < j->first) joined.push_back(*i++);
                else if (j->first < i->first) joined.push_back(*j++);
                else {
                    joined.emplace_back(i->first, merge(i->second, j->second, sll));
                    ++i;
                    ++j;
                }
            }
            joined.insert(joined.end(), i, left.end());
            joined.insert(joined.end(), j, right.end());
            const auto id = intern(std::move(joined));
            merges_.emplace(key, id);
            return id;
        }

    private:
        ContextId intern(Node node) {
            if (node.size() == 1 && node.front().first == bottom) return empty;
            const auto entry = ids_.emplace(node, nodes_.size());
            if (entry.second) {
                try {
                    nodes_.push_back(std::move(node));
                } catch (...) {
                    ids_.erase(entry.first);
                    throw;
                }
            }
            return entry.first->second;
        }

        std::deque<Node> nodes_{Node{{bottom, empty}}}; // references survive interning
        std::map<Node, ContextId> ids_;
        std::map<std::pair<ContextId, ContextId>, ContextId> merges_;
    };

    struct Config {
        State slot;
        std::size_t production;
        ContextId context;

        bool operator<(const Config& other) const {
            return std::tie(slot, production, context) <
                std::tie(other.slot, other.production, other.context);
        }
    };
    using Configs = std::vector<Config>;

    enum class Outcome { lookahead, accept, conflict, error };
    struct Prediction {
        Outcome outcome;
        std::size_t production = 0;
    };

    struct DfaState {
        const Configs* configs;
        Prediction result;
        std::map<Symbol, std::size_t> edges;
    };
    struct Dfa {
        std::map<Configs, std::size_t> ids;
        std::vector<DfaState> states;

        std::size_t intern(Configs configs, Prediction result) {
            const auto entry = ids.emplace(std::move(configs), states.size());
            if (entry.second) {
                try {
                    states.push_back({&entry.first->first, result, {}});
                } catch (...) {
                    ids.erase(entry.first);
                    throw;
                }
            }
            return entry.first->second;
        }
    };
    struct Cache {
        explicit Cache(std::size_t symbols) : decisions(symbols) {}

        std::mutex mutex;
        Contexts contexts;
        std::vector<Dfa> decisions;
    };
    struct Frame {
        State returnTo;
        std::size_t expansion;
    };

    // Detect a cycle in the left-corner graph; an edge walks through any
    // nullable prefix of a production without consuming input.
    void requireNoLeftRecursion() const {
        const detail::GrammarFirst first(grammar());
        std::vector<std::vector<Symbol>> edges(productions_.size());
        std::vector<std::size_t> incoming(edges.size());
        for (const auto& production : grammar().productions()) {
            for (const auto symbol : production.rhs) {
                if (grammar().symbols()[symbol].terminal) break;
                edges[production.lhs].push_back(symbol);
                ++incoming[symbol];
                if (!first.nullable(symbol)) break;
            }
        }
        std::vector<Symbol> ready;
        for (Symbol symbol = 0; symbol < incoming.size(); ++symbol)
            if (incoming[symbol] == 0) ready.push_back(symbol);
        for (std::size_t i = 0; i < ready.size(); ++i)
            for (const auto child : edges[ready[i]])
                if (--incoming[child] == 0) ready.push_back(child);
        if (ready.size() != edges.size())
            throw std::invalid_argument("ALL(*) does not support left recursion");
    }

    Configs close(const Configs& seeds, Contexts& contexts, bool sll) const {
        using Location = std::pair<State, std::size_t>;
        std::map<Location, ContextId> reached;
        std::deque<Location> pending;
        const auto add = [&](State slot, std::size_t production, ContextId context) {
            const Location key{slot, production};
            const auto entry = reached.emplace(key, context);
            auto& current = entry.first->second;
            if (!entry.second) {
                const auto joined = contexts.merge(current, context, sll);
                if (joined == current) return;
                current = joined;
            }
            pending.push_back(key);
        };
        for (const auto& seed : seeds) add(seed.slot, seed.production, seed.context);

        const auto rootExit = *atn_.exit(grammar().start());
        std::map<Location, ContextId> frontier;
        while (!pending.empty()) {
            const auto key = pending.front();
            pending.pop_front();
            const auto [slot, production] = key;
            const auto context = reached.find(key)->second;
            for (const auto& arc : atn_.states()[slot]) {
                switch (arc.kind) {
                case ATN::ArcKind::epsilon:
                    add(arc.target, production, context);
                    break;
                case ATN::ArcKind::call:
                    add(*atn_.entry(arc.symbol), production, contexts.push(arc.target, context));
                    break;
                case ATN::ArcKind::match:
                    frontier[key] = context;
                    break;
                case ATN::ArcKind::return_:
                    for (const auto& [target, parent] : contexts[context]) {
                        if (target != bottom) add(target, production, parent);
                        else {
                            // EOF is possible only after returning from the root rule.
                            if (slot == rootExit) frontier[key] = empty;
                            if (sll)
                                for (const auto caller : callers_[slot])
                                    add(caller, production, empty);
                        }
                    }
                    break;
                }
            }
        }
        Configs result;
        result.reserve(frontier.size());
        for (const auto& [key, context] : frontier)
            result.push_back({key.first, key.second, context});
        return result;
    }

    Configs start(Symbol rule, ContextId context, Contexts& contexts, bool sll) const {
        Configs seeds;
        for (const auto production : productions_[rule])
            seeds.push_back({atn_.productionEntry(production), production, context});
        return close(seeds, contexts, sll);
    }

    Configs advance(const Configs& configs, Symbol token, Contexts& contexts, bool sll) const {
        Configs seeds;
        if (token == grammar().eof()) {
            const auto rootExit = *atn_.exit(grammar().start());
            for (const auto& config : configs)
                if (config.slot == rootExit) seeds.push_back(config);
            return seeds;
        }
        for (const auto& config : configs)
            for (const auto& arc : atn_.states()[config.slot])
                if (arc.kind == ATN::ArcKind::match && arc.symbol == token)
                    seeds.push_back({arc.target, config.production, config.context});
        return close(seeds, contexts, sll);
    }

    static Prediction decide(const Configs& configs, bool sll) {
        if (configs.empty()) return {Outcome::error};
        const auto production = configs.front().production;
        if (std::all_of(configs.begin(), configs.end(), [production](const Config& config) {
                return config.production == production;
            }))
            return {Outcome::accept, production};

        std::map<std::pair<State, ContextId>, std::set<std::size_t>> locations;
        for (const auto& config : configs)
            locations[{config.slot, config.context}].insert(config.production);

        if (!sll) {
            const auto& alternatives = locations.begin()->second;
            // Exact ambiguity test: every surviving location predicts the same
            // set. No suffix can distinguish those alternatives.
            if (alternatives.size() > 1 &&
                std::all_of(locations.begin(), locations.end(), [&](const auto& location) {
                    return location.second == alternatives;
                }))
                return {Outcome::accept, *alternatives.begin()};
        } else {
            const bool conflict = std::any_of(locations.begin(), locations.end(),
                [](const auto& location) { return location.second.size() > 1; });
            if (conflict) {
                std::map<State, std::set<std::size_t>> states;
                for (const auto& config : configs) states[config.slot].insert(config.production);
                const bool uniquePath = std::any_of(states.begin(), states.end(),
                    [](const auto& state) { return state.second.size() == 1; });
                if (!uniquePath) return {Outcome::conflict};
            }
        }
        return {Outcome::lookahead};
    }

    Prediction predictSLL(Symbol rule, const std::vector<Symbol>& tokens, std::size_t position) const {
        const std::lock_guard<std::mutex> lock(cache_->mutex);
        auto& dfa = cache_->decisions[rule];
        auto& contexts = cache_->contexts;
        if (dfa.states.empty()) {
            auto initial = start(rule, empty, contexts, true);
            const auto result = decide(initial, true);
            dfa.intern(std::move(initial), result);
        }
        std::size_t state = 0;
        while (dfa.states[state].result.outcome == Outcome::lookahead) {
            const auto token = position < tokens.size() ? tokens[position] : grammar().eof();
            const auto edge = dfa.states[state].edges.find(token);
            if (edge != dfa.states[state].edges.end()) {
                state = edge->second;
            } else {
                auto next = advance(*dfa.states[state].configs, token, contexts, true);
                const auto result = decide(next, true);
                const auto target = dfa.intern(std::move(next), result);
                dfa.states[state].edges.emplace(token, target);
                state = target;
            }
            ++position;
        }
        return dfa.states[state].result;
    }

    Prediction predict(Symbol rule, const std::vector<Symbol>& tokens, std::size_t position,
                       const std::vector<Frame>& stack) const {
        if (productions_[rule].size() == 1) return {Outcome::accept, productions_[rule].front()};
        const auto sll = predictSLL(rule, tokens, position);
        if (sll.outcome != Outcome::conflict) return sll;

        Contexts contexts;
        ContextId context = empty;
        for (std::size_t i = 1; i < stack.size(); ++i)
            context = contexts.push(stack[i].returnTo, context);
        auto configs = start(rule, context, contexts, false);
        for (;;) {
            const auto token = position < tokens.size() ? tokens[position] : grammar().eof();
            configs = advance(configs, token, contexts, false);
            const auto result = decide(configs, false);
            if (result.outcome != Outcome::lookahead) return result;
            ++position;
        }
    }

    bool run(const std::vector<Symbol>& tokens, std::vector<detail::ProductionExpansion>* trace) const {
        validateInput(grammar(), tokens);
        std::vector<Frame> stack{{bottom, 0}};
        std::size_t position = 0;
        State slot;
        const auto enter = [&](Symbol rule) {
            const auto choice = predict(rule, tokens, position, stack);
            if (choice.outcome != Outcome::accept) return false;
            if (trace) {
                stack.back().expansion = trace->size();
                trace->push_back({choice.production, position, 0});
            }
            slot = atn_.productionEntry(choice.production);
            return true;
        };
        if (!enter(grammar().start())) return false;
        for (;;) {
            // Committed execution starts at productionEntry and never visits a
            // branching rule entry: calls predict before entering the callee.
            const auto& arc = atn_.states()[slot].front();
            switch (arc.kind) {
            case ATN::ArcKind::epsilon:
                slot = arc.target;
                break;
            case ATN::ArcKind::match:
                if (position == tokens.size() || tokens[position] != arc.symbol) return false;
                ++position;
                slot = arc.target;
                break;
            case ATN::ArcKind::call:
                stack.push_back({arc.target, 0});
                if (!enter(arc.symbol)) return false;
                break;
            case ATN::ArcKind::return_:
                if (trace) (*trace)[stack.back().expansion].end = position;
                slot = stack.back().returnTo;
                stack.pop_back();
                if (stack.empty()) return position == tokens.size();
                break;
            }
        }
    }

    ATN atn_;
    std::vector<std::vector<std::size_t>> productions_;
    std::vector<std::vector<State>> callers_; // indexed by callee exit
    std::shared_ptr<Cache> cache_;
};

} // namespace firestone::lr
