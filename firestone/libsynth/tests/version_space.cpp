#include "VersionSpaceAlgebra.hpp"
#include <array>
using namespace libstone::firestone::synth;
int main() {
    Signature sig{Sort::Int};
    VersionSpace a(sig, Sort::Int), b(sig, Sort::Int);
    auto x = Expr::input(0, Sort::Int), one = Expr::literal(std::int64_t{1});
    a.insert(x); a.insert(one); b.insert(x);
    if (a.unite(b).terms().size() != 2 || a.intersect(b).terms().size() != 1) return 1;
    auto remaining = a.subtract(b);
    if (remaining.terms().size() != 1 || !remaining.terms().contains("1") ||
        !b.subtract(a).terms().empty()) return 4;
    auto join = join_spaces(Op::Add, std::array{a,b});
    std::vector<Example> rows{{{std::int64_t{5}}, std::int64_t{6}}};
    if (join.report.status != SearchStatus::Exhausted || join.space.terms().size() != 2 ||
        !join.space.observe(rows).terms().contains("(+ 1 i0)")) return 2;
    auto limited = join_spaces(Op::Add, std::array{a,b}, {3, 100, 1});
    if (limited.report.status != SearchStatus::Limit || limited.space.terms().size() != 1) return 3;

    VersionSpace booleans({}, Sort::Bool);
    auto deep = Expr::literal(true);
    while (deep->depth() < Expr::max_depth) deep = Expr::apply(Op::Not, {deep});
    booleans.insert(deep);
    auto too_deep = join_spaces(Op::Not, std::array{booleans}, {Expr::max_depth + 1, 100, 10});
    return too_deep.report.status == SearchStatus::Exhausted && too_deep.space.terms().empty() ? 0 : 5;
}
