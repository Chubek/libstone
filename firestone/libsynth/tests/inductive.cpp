#include "InductiveSynth.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto n = g.add_hole("N", Sort::Int);
    g.add_leaf(n, Expr::literal(std::int64_t{1}));
    g.add_leaf(n, Expr::input(0, Sort::Int));
    g.add_rule(n, Op::Add, {n, n});
    std::vector<Example> rows{{{std::int64_t{5}}, std::int64_t{6}}, {{std::int64_t{-3}}, std::int64_t{-2}}};
    for (auto s : {Strategy::BottomUp, Strategy::TypeDirected}) {
        auto x = synthesize_examples(g, n, rows, {3, 10000, 1000}, s);
        if (x.status != SearchStatus::Found || !agrees_all(x.term, rows) || x.term->size() != 3) return 1;
    }
    rows.push_back({{std::int64_t{5}}, std::int64_t{8}});
    auto x = synthesize_examples(g, n, rows);
    return x.status == SearchStatus::Exhausted && x.work == 0 ? 0 : 2;
}
