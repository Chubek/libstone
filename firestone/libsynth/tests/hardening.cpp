#include "LibSynth.hpp"
using namespace libstone::firestone::synth;
int main() {
    using I = std::int64_t;
    auto x = Expr::input(0, Sort::Int);
    auto a = Expr::literal(I{1}), b = Expr::literal(I{1});
    auto left = Expr::apply(Op::Add, {x,a}), same = Expr::apply(Op::Add, {x,b});
    if (left == same || !TermEqual{}(left, same) || left->structural_key() != same->structural_key() ||
        TermEqual{}(left, Expr::apply(Op::Add,{a,x}))) return 1;

    Grammar g({Sort::Int});
    const auto root = g.add_hole("E",Sort::Int);
    g.add_leaf(root,a); g.add_leaf(root,b); g.add_leaf(root,x);
    for (auto strategy : {Strategy::BottomUp, Strategy::TypeDirected}) {
        auto r = enumerate_candidates(g,root,{1,100,100},strategy,[](const Term&){return false;});
        if (r.status != SearchStatus::Exhausted || r.retained != 2) return 2;
        SearchBudget deadline{1,100,100};
        deadline.deadline = std::chrono::steady_clock::time_point::min();
        r = enumerate_candidates(g,root,deadline,strategy,[](const Term&){return true;});
        if (r.status != SearchStatus::Limit || r.work != 0) return 3;
    }

    auto contract = Contract{{Sort::Int},Sort::Int,{},Expr::literal(true)};
    std::size_t calls = 0;
    SearchBudget cap{1,100,100};
    cap.max_solver_calls = 1;
    auto limited = synthesize_symbolic_refinement(g,root,contract,[&](std::string_view) {
        ++calls;
        return SmtStatus::Unsat;
    },cap);
    if (limited.status != SearchStatus::Limit || limited.term || calls != 1 || limited.solver_calls != 1)
        return 4;
    cap.max_solver_calls = 0;
    auto capped = symbolic_reference_oracle(g.signature(),x,[&](auto,auto) {
        ++calls;
        return SmtModelAnswer{SmtStatus::Unknown};
    },cap);
    if (cegis(g,root,{},capped).search.status != SearchStatus::Limit || calls != 1) return 5;

    if (!export_sygus(g,root,{}).starts_with("(set-logic BV)\n")) return 6;
    auto parsed = import_sygus(g,root,{},
        "(define-fun target ((x0 (_ BitVec 65))) (_ BitVec 65) (_ bv18446744073709551617 65))");
    if (parsed.term->value() != Value{I{1}}) return 7;
    try {
        (void)import_sygus(g,root,{},
            "(define-fun target ((x0 (_ BitVec 65))) (_ BitVec 65) (_ bv1 65))");
        return 8;
    } catch (const std::invalid_argument&) {}
    try {
        auto stale = symbolic_reference_oracle(g.signature(),x,[](auto,auto) {
            return SmtModelAnswer{SmtStatus::Sat,Inputs{I{1}}}; // 1 does not refute constant 1.
        });
        (void)stale(a);
        return 9;
    } catch (const std::invalid_argument&) {}
    return 0;
}
