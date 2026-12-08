#include "Common.hpp"
#include <iostream>
using namespace libstone::firestone::synth;
int main() {
    auto x = Expr::input(0, Sort::Int);
    auto max = Expr::literal(std::numeric_limits<std::int64_t>::max());
    auto min = Expr::literal(std::numeric_limits<std::int64_t>::min());
    auto one = Expr::literal(std::int64_t{1});
    auto neg = Expr::literal(std::int64_t{-1});
    auto over = Expr::apply(Op::Add, {max, one});
    if (evaluate(over, {}) || evaluate(Expr::apply(Op::Sub, {min, one}), {}) ||
        evaluate(Expr::apply(Op::Mul, {min, neg}), {})) return 1;
    auto t = Expr::apply(Op::Ite, {Expr::literal(false), over, x});
    if (!agrees(t, {{std::int64_t{21}}, std::int64_t{21}}) ||
        t->size() != 6 || !well_typed(t, Signature{Sort::Int}) ||
        well_typed(t, Signature{Sort::Bool}) || evaluate(t, Inputs{true}) ||
        term_text(t) != "(ite false (+ 9223372036854775807 1) i0)") return 2;
    Expr copy(*t);
    Expr initialized_from_rvalue(std::move(copy));
    if (copy.args().size() != 3 || initialized_from_rvalue.args().size() != 3) return 4;
    try { (void)Expr::apply(Op::Add, {x, Expr::literal(false)}); }
    catch (const std::invalid_argument&) { return 0; }
    return 3;
}
