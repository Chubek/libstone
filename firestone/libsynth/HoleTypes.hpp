#ifndef FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP
#define FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP
#include "Common.hpp"
#include <queue>
#include <unordered_map>

namespace libstone::firestone::synth {

using HoleId = std::size_t;
struct Production {
    Term leaf; // A literal or a parameter.
    Op op = Op::Constant;
    std::vector<HoleId> operands;
};
struct HoleType {
    std::string name;
    Sort sort;
    std::vector<Production> rules;
};

class Grammar {
    Signature sig_;
    std::vector<HoleType> holes_;
    std::size_t rule_count_ = 0;
    void append(HoleId id, Production rule) {
        if (rule_count_ == 4096) throw std::length_error("too many grammar rules");
        holes_.at(id).rules.push_back(std::move(rule));
        ++rule_count_;
    }
public:
    explicit Grammar(Signature signature = {}) : sig_(std::move(signature)) {
        if (sig_.size() > 128) throw std::length_error("too many parameters");
        if (!std::all_of(sig_.begin(), sig_.end(), valid_sort))
            throw std::invalid_argument("invalid parameter sort");
    }
    const Signature& signature() const noexcept { return sig_; }
    const std::vector<HoleType>& holes() const noexcept { return holes_; }
    const HoleType& hole(HoleId id) const { return holes_.at(id); }
    HoleId add_hole(std::string name, Sort sort) {
        if (holes_.size() == 128) throw std::length_error("too many grammar nonterminals");
        if (name.empty() || !valid_sort(sort) || std::any_of(holes_.begin(), holes_.end(),
                [&](const HoleType& h) { return h.name == name; }))
            throw std::invalid_argument("invalid or duplicate grammar nonterminal");
        holes_.push_back({std::move(name), sort, {}});
        return holes_.size() - 1;
    }
    void add_leaf(HoleId id, Term leaf) {
        if (!leaf || (leaf->op() != Op::Constant && leaf->op() != Op::Input) ||
            leaf->sort() != hole(id).sort || !well_typed(leaf, sig_))
            throw std::invalid_argument("invalid leaf production");
        append(id, {std::move(leaf), Op::Constant, {}});
    }
    void add_rule(HoleId id, Op op, std::vector<HoleId> operands) {
        if (operands.size() > Expr::max_arity) throw std::invalid_argument("too many grammar operands");
        Signature sorts;
        for (auto k : operands) sorts.push_back(hole(k).sort);
        if (result_sort(op, sorts) != hole(id).sort)
            throw std::invalid_argument("ill-typed grammar production");
        append(id, {nullptr, op, std::move(operands)});
    }
};

namespace detail {
inline bool production_matches(const Production& r, const Term& t) {
    if (!r.leaf) return r.op == t->op() && r.operands.size() == t->args().size();
    if (r.leaf->op() != t->op()) return false;
    return t->op() == Op::Input ? r.leaf->input_index() == t->input_index()
                                : r.leaf->value() == t->value();
}

// Keep source-order rule indices stable while analyzing this particular root.
struct GrammarAnalysis {
    std::vector<std::size_t> minimum;
    std::vector<std::size_t> maximum;
    std::vector<std::vector<std::size_t>> rules;

    std::size_t size_of(const Production& rule) const {
        std::size_t size = 1;
        for (auto child : rule.operands) size += minimum[child];
        return size;
    }
};

template<class Tick>
std::optional<GrammarAnalysis> analyze_grammar(const Grammar& g, HoleId root,
                                               std::size_t max_size, Tick&& tick) {
    const auto count = g.holes().size();
    GrammarAnalysis result{std::vector<std::size_t>(count, max_size + 1),
                           std::vector<std::size_t>(count),
                           std::vector<std::vector<std::size_t>>(count)};
    if (!max_size) return result;

    std::vector<HoleId> reachable{root};
    std::vector<bool> reached(count);
    reached[root] = true;
    for (std::size_t i = 0; i < reachable.size(); ++i) {
        for (const auto& rule : g.hole(reachable[i]).rules) {
            if (!tick()) return std::nullopt;
            for (auto child : rule.operands) {
                if (reached[child]) continue;
                reached[child] = true;
                reachable.push_back(child);
            }
        }
    }

    bool changed;
    do {
        changed = false;
        for (auto h : reachable) {
            for (const auto& rule : g.hole(h).rules) {
                if (!tick()) return std::nullopt;
                const auto cost = result.size_of(rule);
                if (cost >= result.minimum[h]) continue;
                result.minimum[h] = cost;
                changed = true;
            }
        }
    } while (changed);
    if (result.minimum[root] > max_size) return result;

    // Spend the smallest possible surrounding tree on each child. Because
    // every edge spends at least one node, a hole's largest allowance is final
    // the first time it is removed from this max-priority queue.
    std::priority_queue<std::pair<std::size_t, HoleId>> pending;
    result.maximum[root] = max_size;
    pending.emplace(max_size, root);
    while (!pending.empty()) {
        const auto [allowance, h] = pending.top();
        pending.pop();
        if (allowance != result.maximum[h]) continue;
        const auto& rules = g.hole(h).rules;
        for (std::size_t j = 0; j < rules.size(); ++j) {
            if (!tick()) return std::nullopt;
            const auto& rule = rules[j];
            const auto size = result.size_of(rule);
            if (size > allowance) continue;
            result.rules[h].push_back(j);
            for (auto child : rule.operands) {
                const auto child_allowance = allowance - size + result.minimum[child];
                if (child_allowance <= result.maximum[child]) continue;
                result.maximum[child] = child_allowance;
                pending.emplace(child_allowance, child);
            }
        }
    }
    return result;
}
} // namespace detail

inline bool derives(const Grammar& grammar, HoleId root, const Term& term) {
    (void)grammar.hole(root);
    if (!term || !well_typed(term, grammar.signature())) return false;
    std::unordered_map<const Expr*, std::vector<bool>> memo;
    auto visit = [&](auto&& recurse, const Term& t) -> const std::vector<bool>& {
        if (auto i = memo.find(t.get()); i != memo.end()) return i->second;
        std::vector<bool> matched(grammar.holes().size());
        std::vector<const std::vector<bool>*> children;
        for (const auto& a : t->args()) children.push_back(&recurse(recurse, a));
        for (HoleId h = 0; h < matched.size(); ++h) {
            if (t->sort() != grammar.hole(h).sort) continue;
            for (const auto& r : grammar.hole(h).rules) {
                if (!detail::production_matches(r, t)) continue;
                bool ok = true;
                for (std::size_t i = 0; i < children.size(); ++i)
                    ok = ok && (*children[i])[r.operands[i]];
                if (ok) { matched[h] = true; break; }
            }
        }
        return memo.emplace(t.get(), std::move(matched)).first->second;
    };
    return visit(visit, term)[root];
}

inline void validate_examples(const Grammar& g, HoleId root, std::span<const Example> examples) {
    const auto output = g.hole(root).sort;
    for (const auto& e : examples)
        if (!conforms(e.inputs, g.signature()) || sort_of(e.output) != output)
            throw std::invalid_argument("example does not match grammar signature");
}

} // namespace libstone::firestone::synth
#endif
