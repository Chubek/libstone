#pragma once
#include "sygus_types.hpp"
#include <algorithm>
#include <map>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace smtlib2::sygus::detail {
namespace enumeration {
inline constexpr std::size_t no_hole = static_cast<std::size_t>(-1);
// This bounds concrete tree copying, construction and destruction, not alias
// chains (which the search follows iteratively).
inline constexpr std::size_t tree_depth_cap = 128;

struct Part {
    const SExpr* source;
    std::size_t hole = no_hole;
};
struct Hole { std::size_t nonterminal, depth; };
struct Production {
    std::vector<Part> parts; // preorder, including the literal syntax of heads
    std::vector<Hole> holes; // one slot per occurrence, not per nonterminal
    std::size_t nodes = 0, depth = 0, copy_work = 0;
};
struct Term {
    SExpr expr;
    std::size_t nodes, depth, copy_work;
};
struct Pool {
    std::vector<Term> terms;
    std::unordered_set<std::string> seen;
    std::size_t older = 0, prior = 0;
};

inline std::size_t node_work(const SExpr& e) {
    return 1 + e.atom.size() / 64;
}

inline bool plan(Production& out, const SExpr& source,
                 const std::map<std::string_view, std::size_t>& names, Budget& budget) {
    struct Frame { const SExpr* node; bool value; std::size_t next = 0; };
    std::vector<Frame> stack{{&source, true}};
    while (!stack.empty()) {
        auto& frame = stack.back();
        const auto& node = *frame.node;
        if (frame.next == 0) {
            const auto work = node_work(node);
            if (!budget.spend(work)) return false;
            if (frame.value && !node.is_list) {
                const auto it = names.find(node.atom);
                if (it != names.end()) {
                    out.parts.push_back({&node, out.holes.size()});
                    out.holes.push_back({it->second, stack.size() - 1});
                    stack.pop_back();
                    continue;
                }
            }
            out.parts.push_back({&node});
            ++out.nodes;
            out.depth = std::max(out.depth, stack.size());
            out.copy_work += work;
        }
        if (!node.is_list || frame.next == node.children.size()) {
            stack.pop_back();
            continue;
        }
        const auto index = frame.next++;
        // Child zero is the application head. An indexed identifier/literal
        // headed by `_` is entirely syntax, including its indices.
        const bool value = frame.value && index != 0 &&
            (node.children.front().is_list || node.children.front().atom != "_");
        stack.push_back({&node.children[index], value});
    }
    return true;
}

inline SExpr instantiate(const Production& production, const std::vector<Pool>& pools,
                         const std::vector<std::size_t>& choices, std::size_t& next) {
    const auto& part = production.parts[next++];
    if (part.hole != no_hole)
        return pools[production.holes[part.hole].nonterminal].terms[choices[part.hole]].expr;
    const auto& source = *part.source;
    SExpr expr{source.is_list, source.kind, source.atom, {}, source.span, source.failed};
    expr.children.reserve(source.children.size());
    for (std::size_t i = 0; i < source.children.size(); ++i)
        expr.children.push_back(instantiate(production, pools, choices, next));
    return expr;
}

inline bool charge_signature(const SExpr& expr, Budget& budget, std::size_t depth) {
    if (depth == 0 || !budget.spend(node_work(expr))) return false;
    for (const auto& child : expr.children)
        if (!charge_signature(child, budget, depth - 1)) return false;
    return true;
}
} // namespace enumeration

/// @implstring Enumerate syntax by minimum derivation height. Each round sees
/// only terms from completed rounds; replay is the sole authority on solutions.
/// The caller accounts for shared enumeration/replay work using Budget.
template<class Validate>
inline Result enumerate(const Spec& spec, const SearchLimits& limits, Budget& budget,
                        Validate&& validate) {
    using namespace enumeration;
    Result result;
    const auto stop = [&](const char* reason) {
        result.reason = reason;
        return result;
    };
    constexpr const char* work_limit = "enumeration work limit exceeded";
    if (!budget.spend(spec.grammar.size())) return stop(work_limit);
    std::map<std::string_view, std::size_t> names;
    std::vector<std::vector<Production>> plans(spec.grammar.size());
    std::vector<Pool> pools(spec.grammar.size());
    for (std::size_t i = 0; i < spec.grammar.size(); ++i)
        names.emplace(spec.grammar[i].name.atom, i);
    for (std::size_t i = 0; i < spec.grammar.size(); ++i) {
        for (const auto& source : spec.grammar[i].productions) {
            plans[i].emplace_back();
            if (!plan(plans[i].back(), source, names, budget)) return stop(work_limit);
        }
    }

    std::size_t stored = 0, remaining = limits.max_depth;
    const char* truncated = nullptr;
    bool first_round = true;
    for (;;) {
        const auto emit = [&](std::size_t nt, const Production& p,
                              const std::vector<std::size_t>& choices) {
            auto nodes = p.nodes;
            auto depth = p.depth;
            const auto term_at = [&](std::size_t j) -> const Term& {
                return pools[p.holes[j].nonterminal].terms[choices[j]];
            };
            constexpr const char* node_limit = "enumeration term node limit exceeded";
            if (nodes > limits.max_term_nodes) { truncated = node_limit; return true; }
            for (std::size_t j = 0; j < p.holes.size(); ++j) {
                if (!budget.spend()) { result.reason = work_limit; return false; }
                const auto& term = term_at(j);
                if (term.nodes > limits.max_term_nodes - nodes) { truncated = node_limit; return true; }
                nodes += term.nodes;
                depth = std::max(depth, p.holes[j].depth + term.depth);
            }
            if (depth > tree_depth_cap) {
                truncated = "enumeration term nesting limit exceeded";
                return true;
            }
            // Charge the expanded syntax before allocating or copying it.
            if (!budget.spend(p.copy_work)) { result.reason = work_limit; return false; }
            auto copy_work = p.copy_work;
            for (std::size_t j = 0; j < p.holes.size(); ++j) {
                const auto cost = term_at(j).copy_work;
                if (!budget.spend(cost)) { result.reason = work_limit; return false; }
                copy_work += cost;
            }
            std::size_t next = 0;
            auto body = instantiate(p, pools, choices, next);
            auto key = print(body);
            auto& pool = pools[nt];
            if (pool.seen.find(key) != pool.seen.end()) return true;
            // One closure probe after the final allowed height can show that
            // no deeper first derivation exists. It never stores or replays one.
            if (remaining == 0) { result.reason = "enumeration derivation depth limit exceeded"; return false; }
            if (stored == limits.max_terms) { result.reason = "enumeration term count limit exceeded"; return false; }
            if (nt == 0) {
                if (!budget.spend(copy_work) || !budget.spend(2) ||
                    !charge_signature(spec.target, budget, tree_depth_cap) ||
                    !charge_signature(spec.parameters, budget, tree_depth_cap) ||
                    !charge_signature(spec.result_sort, budget, tree_depth_cap)) {
                    result.reason = "enumeration definition work or nesting limit exceeded";
                    return false;
                }
                SExpr definition;
                definition.is_list = true;
                definition.span = spec.target.span;
                definition.children.reserve(5);
                definition.children.push_back({false, TokenKind::reserved, "define-fun", {}, spec.target.span});
                definition.children.push_back(spec.target);
                definition.children.push_back(spec.parameters);
                definition.children.push_back(spec.result_sort);
                definition.children.push_back(body);
                ++result.candidates;
                if (validate(static_cast<const SExpr&>(definition))) {
                    result.status = Status::solution;
                    result.definition = std::move(definition);
                    return false;
                }
            }
            pool.seen.insert(std::move(key));
            pool.terms.push_back({std::move(body), nodes, depth, copy_work});
            ++stored;
            return true;
        };

        const auto before = stored;
        for (std::size_t nt = 0; nt < plans.size(); ++nt) {
            for (const auto& p : plans[nt]) {
                if (!budget.spend()) return stop(work_limit);
                if (p.holes.empty()) {
                    if (first_round && !emit(nt, p, {})) return result;
                    continue;
                }
                // The selected tuple must contain at least one new member of
                // the previous round. Visit such tuples in candidate-vector order.
                auto last_fresh = no_hole;
                bool enabled = true;
                for (std::size_t j = 0; j < p.holes.size(); ++j) {
                    if (!budget.spend()) return stop(work_limit);
                    const auto& pool = pools[p.holes[j].nonterminal];
                    if (pool.prior == 0) { enabled = false; break; }
                    if (pool.older < pool.prior) last_fresh = j;
                }
                if (!enabled || last_fresh == no_hole) continue;
                std::vector<std::size_t> choices(p.holes.size());
                std::vector<bool> fresh(p.holes.size());
                std::size_t j = 0;
                if (last_fresh == 0) choices[0] = pools[p.holes[0].nonterminal].older;
                for (;;) {
                    const auto& pool = pools[p.holes[j].nonterminal];
                    if (choices[j] == pool.prior) {
                        if (j == 0) break;
                        ++choices[--j];
                        continue;
                    }
                    if (!budget.spend()) return stop(work_limit);
                    if (j + 1 == choices.size()) {
                        if (!emit(nt, p, choices)) return result;
                        ++choices[j];
                        continue;
                    }
                    fresh[j + 1] = fresh[j] || choices[j] >= pool.older;
                    ++j;
                    choices[j] = j == last_fresh && !fresh[j]
                        ? pools[p.holes[j].nonterminal].older : 0;
                }
            }
        }
        if (before == stored) {
            if (truncated) return stop(truncated);
            result.status = Status::infeasible;
            return result;
        }
        if (!budget.spend(pools.size())) return stop(work_limit);
        for (auto& pool : pools) {
            pool.older = pool.prior;
            pool.prior = pool.terms.size();
        }
        first_round = false;
        --remaining; // a probe at zero cannot increase stored
    }
}
} // namespace smtlib2::sygus::detail
