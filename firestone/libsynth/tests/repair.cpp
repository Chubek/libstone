#include "ProgramRepair.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto constants = g.add_hole("K", Sort::Int);
    auto zero = Expr::literal(std::int64_t{0}), one = Expr::literal(std::int64_t{1});
    auto two = Expr::literal(std::int64_t{2}), input = Expr::input(0, Sort::Int);
    g.add_leaf(constants,zero); g.add_leaf(constants,one); g.add_leaf(constants,two);
    auto original = Expr::apply(Op::Add,{input,two});
    std::vector<Example> tests{{{std::int64_t{2}},std::int64_t{3}},{{std::int64_t{-1}},std::int64_t{0}}};
    std::vector<RepairSite> sites{{{1},constants},{{},constants}};
    auto r = repair_program(g, original, sites, tests);
    if (r.status != SearchStatus::Found || r.cost != 1 || r.edited != TermPath{1} ||
        term_text(r.term) != "(+ i0 1)" || term_text(original) != "(+ i0 2)") return 1;
    auto p = repair_program(g, original, sites, tests, {1, 100, 2});
    if (p.status != SearchStatus::Limit || !agrees_all(p.term, tests)) return 2;
    auto same = repair_program(g,r.term,sites,tests);
    if (same.status != SearchStatus::Found || same.edited || same.work) return 3;
    auto typed = repair_program(g, original, sites, tests, {}, Strategy::TypeDirected);
    if (typed.status != SearchStatus::Found || typed.edited != r.edited ||
        term_text(typed.term) != term_text(r.term)) return 4;
    return 0;
}
