#include "TypeDirectedSynthesis.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto a = g.add_hole("R", Sort::Int), b = g.add_hole("L", Sort::Int);
    auto dead = g.add_hole("Dead", Sort::Int);
    g.add_rule(dead, Op::Add, {dead, dead});
    g.add_rule(a, Op::Add, {dead, a});
    g.add_rule(a, Op::Add, {b, b});
    g.add_leaf(b, Expr::input(0, Sort::Int));
    auto r = synthesize_typed(g, a, {}, [](const Term& t){ return agrees(t, {{std::int64_t{3}}, std::int64_t{6}}); });
    if (r.status != SearchStatus::Found || term_text(r.term) != "(+ i0 i0)") return 1;
    if (synthesize_typed(g, dead, {}, [](const Term&){return true;}).status != SearchStatus::Exhausted)
        return 2;
    if (synthesize_typed(g, a, {3, 0, 100}, [](const Term&){return true;}).status != SearchStatus::Limit)
        return 3;

    // Neither unrelated terminals nor terms that cannot fit at the root
    // should take space from helpers used by a feasible derivation.
    auto unrelated = g.add_hole("Unrelated", Sort::Int);
    for (std::int64_t i = 0; i < 50; ++i) g.add_leaf(unrelated, Expr::literal(i));
    g.add_leaf(a, Expr::literal(std::int64_t{1}));
    g.add_rule(b, Op::Mul, {b, b});
    std::vector<std::string> bottom_up, typed;
    const SearchBudget budget{3, 100, 3};
    auto bottom_report = enumerate_bottom_up(g, a, budget, [&](const Term& t) {
        bottom_up.push_back(term_text(t));
        return false;
    });
    auto typed_report = enumerate_typed(g, a, budget, [&](const Term& t) {
        typed.push_back(term_text(t));
        return false;
    });
    if (bottom_report.status != SearchStatus::Exhausted || typed_report.status != SearchStatus::Exhausted ||
        bottom_up != typed || typed != std::vector<std::string>{"1", "(+ i0 i0)"}) return 4;
    if (enumerate_typed(g, a, {0, 0, 0}, [](const Term&) { return true; }).status !=
        SearchStatus::Exhausted) return 5;

    Grammar wide;
    auto node = wide.add_hole("Leaf", Sort::Int);
    wide.add_leaf(node, Expr::literal(std::int64_t{1}));
    for (unsigned level = 0; level < 7; ++level) {
        const auto parent = wide.add_hole("Level" + std::to_string(level), Sort::Int);
        wide.add_rule(parent, Op::Add, {node, node});
        node = parent;
    }
    Grammar deep;
    const auto chain = deep.add_hole("Chain", Sort::Bool);
    deep.add_leaf(chain, Expr::literal(true));
    deep.add_rule(chain, Op::Not, {chain});
    for (auto strategy : {Strategy::BottomUp, Strategy::TypeDirected}) {
        auto report = enumerate_candidates(wide, node, {255, 100000, 1000}, strategy,
            [](const Term& term) { return term->size() == 255 && term->depth() == 8; });
        if (report.status != SearchStatus::Found) return 6;
        std::size_t visited = 0;
        report = enumerate_candidates(deep, chain, {130, 100000, 1000}, strategy, [&](const Term& term) {
            ++visited;
            return term->depth() > Expr::max_depth;
        });
        if (report.status != SearchStatus::Exhausted || visited != Expr::max_depth) return 7;
    }
    return 0;
}
