#include "HoleTypes.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto a = g.add_hole("A", Sort::Int), b = g.add_hole("B", Sort::Int);
    auto x = Expr::input(0, Sort::Int), c = Expr::literal(std::int64_t{1});
    g.add_leaf(a, x);
    g.add_leaf(b, c);
    g.add_rule(a, Op::Add, {a, b});
    if (!derives(g, a, Expr::apply(Op::Add, {x, c})) ||
        derives(g, a, Expr::apply(Op::Add, {c, x})) || derives(g, b, x)) return 1;
    try { g.add_rule(a, Op::Lt, {a, b}); }
    catch (const std::invalid_argument&) { return 0; }
    return 2;
}
