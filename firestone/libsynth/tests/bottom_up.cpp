#include "BottomUpEnumeration.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto n = g.add_hole("N", Sort::Int);
    g.add_leaf(n, Expr::literal(std::int64_t{1}));
    g.add_leaf(n, Expr::input(0, Sort::Int));
    g.add_leaf(n, Expr::input(0, Sort::Int));
    g.add_rule(n, Op::Add, {n, n});
    std::vector<std::string> got;
    auto result = enumerate_bottom_up(g, n, {3, 1000, 100}, [&](const Term& t) {
        got.push_back(term_text(t)); return false;
    });
    if (got != std::vector<std::string>{"1", "i0", "(+ 1 1)", "(+ 1 i0)", "(+ i0 1)", "(+ i0 i0)"} ||
        result.status != SearchStatus::Exhausted || result.retained != 6) return 1;
    return enumerate_bottom_up(g, n, {5, 1, 100}, [](const Term&) { return false; }).status ==
           SearchStatus::Limit ? 0 : 2;
}
