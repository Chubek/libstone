#pragma once

#include "ATN.hpp"
#include "GeneralMemoize.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace firestone::lr {

// Exact, full-context production prediction on a CFG-derived ATN. An
// alternative is viable if it can match through the supplied caller stack
// and reach the end of the input. Among viable alternatives, grammar order
// decides. Lookahead is bounded only by the input length.
class AdaptiveLookahead {
public:
    using Continuations = std::vector<ATN::StateId>;
    using Prediction = std::optional<std::size_t>;

private:
    struct Caller {
        Symbol rule = 0;
        std::vector<Symbol> callees;
    };

    struct Model {
        explicit Model(ATN network)
            : atn(std::move(network)), productions(atn.grammar().symbols().size()),
              callers(atn.states().size()) {
            for (std::size_t production = 0; production < atn.grammar().productions().size(); ++production)
                productions[atn.grammar().productions()[production].lhs].push_back(production);

            // A call's continuation belongs to the calling rule, just like
            // epsilon and match targets. Do not follow calls into the callee.
            std::vector<bool> visited(atn.states().size());
            for (Symbol rule = 0; rule < productions.size(); ++rule) {
                const auto entry = atn.entry(rule);
                if (!entry) continue;
                std::vector<ATN::StateId> pending{*entry};
                visited[*entry] = true;
                for (std::size_t index = 0; index < pending.size(); ++index) {
                    for (const auto& arc : atn.states()[pending[index]]) {
                        if (arc.kind == ATN::ArcKind::return_) continue;
                        if (arc.kind == ATN::ArcKind::call) {
                            auto& caller = callers[arc.target];
                            caller.rule = rule;
                            caller.callees.push_back(arc.symbol);
                        }
                        if (!visited[arc.target]) {
                            visited[arc.target] = true;
                            pending.push_back(arc.target);
                        }
                    }
                }
            }
        }

        ATN atn;
        std::vector<std::vector<std::size_t>> productions;
        std::vector<Caller> callers;
    };

    // Overlay synthetic rules on the ATN so the existing graph-structured
    // worklist can recognize one production followed by the exact return
    // addresses. Each segment starts at its real ATN state and returns to a
    // synthetic driver. Calls made by the segment use the original ATN.
    class PredictionNetwork {
    public:
        explicit PredictionNetwork(const ATN& atn) : atn_(atn) {}

        Symbol addEntry(ATN::StateId state) {
            entries_.push_back(state);
            return atn_.grammar().symbols().size() + entries_.size() - 1;
        }

        ATN::StateId append(ATN::Arc arc) {
            arcs_.push_back(arc);
            return atn_.states().size() + arcs_.size() - 1;
        }

        template<class Function>
        void enter(Symbol rule, Function&& visit) const {
            const auto symbols = atn_.grammar().symbols().size();
            visit(rule < symbols ? *atn_.entry(rule) : entries_[rule - symbols]);
        }

        template<class Function>
        void step(ATN::StateId state, Function&& visit) const {
            const auto states = atn_.states().size();
            if (state < states) {
                for (const auto& arc : atn_.states()[state]) visit(arc);
            } else {
                visit(arcs_[state - states]);
            }
        }

    private:
        const ATN& atn_;
        std::vector<ATN::StateId> entries_;
        std::vector<ATN::Arc> arcs_;
    };

public:
    class Session {
    public:
        // Stack order is outermost to innermost. Each address is the target of
        // the corresponding ATN call arc. With no stack, rule is treated as
        // the outermost rule. Returns a Grammar::productions() index.
        Prediction predict(Symbol rule, std::size_t position = 0,
                           const Continuations& continuations = {}) {
            if (position > tokens_.size())
                throw std::out_of_range("lookahead position outside input");
            if (!model_->atn.entry(rule))
                throw std::invalid_argument("lookahead requires a nonterminal");
            if (!memo_) return simulate(rule, position, continuations);

            Key key{rule, position, continuations};
            if (const auto* result = memo_->find(key)) return *result;
            const auto result = simulate(rule, position, continuations);
            memo_->remember(std::move(key), result);
            return result;
        }

    private:
        friend class AdaptiveLookahead;

        struct Key {
            Symbol rule;
            std::size_t position;
            Continuations continuations;

            bool operator==(const Key& other) const {
                return rule == other.rule && position == other.position &&
                    continuations == other.continuations;
            }
        };

        struct KeyHash {
            std::size_t operator()(const Key& key) const noexcept {
                auto result = std::hash<Symbol>{}(key.rule);
                const auto combine = [&](std::size_t value) {
                    result ^= std::hash<std::size_t>{}(value) + std::size_t{0x9e3779b9} +
                        (result << 6) + (result >> 2);
                };
                combine(key.position);
                for (const auto state : key.continuations) combine(state);
                return result;
            }
        };

        Session(std::shared_ptr<const Model> model, std::vector<Symbol> tokens,
                std::size_t memoCapacity)
            : model_(std::move(model)), tokens_(std::move(tokens)) {
            validateInput(model_->atn.grammar(), tokens_);
            if (memoCapacity != 0)
                memo_ = std::make_unique<MemoTable<Key, Prediction, KeyHash>>(memoCapacity);
        }

        Prediction simulate(Symbol rule, std::size_t position,
                            const Continuations& continuations) const {
            auto callee = rule;
            for (auto address = continuations.rbegin(); address != continuations.rend(); ++address) {
                const auto& caller = model_->callers.at(*address);
                if (std::find(caller.callees.begin(), caller.callees.end(), callee) ==
                    caller.callees.end())
                    throw std::invalid_argument("invalid ATN caller continuation");
                callee = caller.rule;
            }

            PredictionNetwork network(model_->atn);
            auto suffix = network.append({ATN::ArcKind::return_, 0, 0});
            for (const auto address : continuations)
                suffix = network.append({ATN::ArcKind::call, suffix, network.addEntry(address)});

            const auto& productions = model_->productions[rule];
            std::vector<Symbol> roots;
            roots.reserve(productions.size());
            for (const auto production : productions) {
                const auto branch = network.addEntry(model_->atn.productionEntry(production));
                roots.push_back(network.addEntry(network.append({ATN::ArcKind::call, suffix, branch})));
            }

            // A failed root drains the worklist; later alternatives can reuse
            // its completed calls and results. Calls are keyed by symbol and
            // input position, so even left-recursive and nullable cycles have
            // a finite set of descriptors on a finite input.
            detail::TopDownWorklist<PredictionNetwork> work(network, tokens_, false);
            for (std::size_t index = 0; index < productions.size(); ++index)
                if (work.run(roots[index], position)) return productions[index];
            return std::nullopt;
        }

        std::shared_ptr<const Model> model_;
        std::vector<Symbol> tokens_;
        std::unique_ptr<MemoTable<Key, Prediction, KeyHash>> memo_;
    };

    explicit AdaptiveLookahead(Grammar grammar) : AdaptiveLookahead(ATN(std::move(grammar))) {}
    explicit AdaptiveLookahead(ATN atn) : model_(std::make_shared<const Model>(std::move(atn))) {}

    const ATN& atn() const noexcept { return model_->atn; }
    const Grammar& grammar() const noexcept { return atn().grammar(); }

    // Each session owns its input and has an independent prediction cache.
    // Zero disables memoization. Sessions can outlive this predictor.
    Session session(std::vector<Symbol> tokens, std::size_t memoCapacity = 0) const {
        return Session(model_, std::move(tokens), memoCapacity);
    }

private:
    std::shared_ptr<const Model> model_;
};

} // namespace firestone::lr
