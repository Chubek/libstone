#include "SyGuS.hpp"
using namespace libstone::firestone::synth;
auto export_math(const Grammar& g, HoleId h, std::span<const Example> rows) {
    return export_sygus(g, h, rows, SygusSemantics::MathematicalInt);
}
auto import_math(const Grammar& g, HoleId h, std::span<const Example> rows, std::string_view reply) {
    return import_sygus(g, h, rows, reply, SygusSemantics::MathematicalInt);
}
int main() {
    Grammar g({Sort::Int});
    auto n = g.add_hole("Not emitted!", Sort::Int);
    auto x = Expr::input(0, Sort::Int), c = Expr::literal(std::int64_t{-1});
    g.add_leaf(n, x); g.add_leaf(n, c); g.add_rule(n, Op::Add, {n,n});
    const auto dead = g.add_hole("Empty", Sort::Int);
    g.add_rule(n, Op::Mul, {n, dead});
    std::vector<Example> rows{{{std::int64_t{3}},std::int64_t{2}}};
    const auto expected = "(set-logic LIA)\n(synth-fun target ((x0 Int)) Int\n  ( (N0 Int) )\n"
                          "  ( (N0 Int ( x0 (- 1) (+ N0 N0) )) ))\n"
                          "(constraint (= (target 3) 2))\n(check-synth)\n";
    if (export_math(g, n, rows) != expected) return 1;
    auto r = import_math(g, n, rows, "((define-fun target ((arg Int)) Int (+ arg (- 1))))\n; comment");
    if (r.status != SearchStatus::Found || term_text(r.term) != "(+ i0 -1)") return 2;
    if (import_math(g,n,rows,"infeasible").status != SearchStatus::Unknown) return 3;
    try { (void)import_math(g,n,rows,"(define-fun target ((x0 Int)) Int (- x0 1))"); }
    catch (const std::invalid_argument&) {
        Grammar k;
        auto id = k.add_hole("Min", Sort::Int);
        k.add_leaf(id,Expr::literal(std::numeric_limits<std::int64_t>::min()));
        auto m = import_math(k,id,{},"((define-fun target () Int (- 9223372036854775808)))");
        if (m.status != SearchStatus::Found) return 5;
        return export_math(k,id,std::vector<Example>{{{},std::numeric_limits<std::int64_t>::min()}})
            .find("(constraint (= target (- 9223372036854775808)))") == std::string::npos ? 6 : 0;
    }
    return 4;
}
