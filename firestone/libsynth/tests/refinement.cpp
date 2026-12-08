#include "SymbolicRefinement.hpp"
using namespace libstone::firestone::synth;
int main() {
    auto x = Expr::input(0, Sort::Int), y = Expr::input(1, Sort::Int);
    auto one = Expr::literal(std::int64_t{1});
    auto inc = Expr::apply(Op::Add, {x, one});
    Contract c{{Sort::Int}, Sort::Int, {}, Expr::apply(Op::Eq, {y, inc})};
    FiniteDomain domain{{std::int64_t{-1}, std::int64_t{0}, std::int64_t{5}}};
    auto good = verify_refinement(c, inc, domain);
    if (good.status != Verification::Valid || good.applicable != 3) return 1;
    auto bad = verify_refinement(c, x, domain);
    if (bad.status != Verification::Counterexample || !bad.witness ||
        bad.reason != Violation::FalsePostcondition || bad.checked != 1) return 2;
    if (verify_refinement(c, inc, domain, 2).status != Verification::Unknown) return 3;

    Grammar g(c.inputs);
    const auto root = g.add_hole("Result", Sort::Int);
    g.add_leaf(root, x);
    g.add_leaf(root, one);
    g.add_rule(root, Op::Add, {root, root});
    for (auto strategy : {Strategy::BottomUp, Strategy::TypeDirected}) {
        auto result = synthesize_refinement(g, root, c, domain, {3, 1000, 100}, strategy);
        if (result.status != SearchStatus::Found || result.term->size() != 3 ||
            verify_refinement(c, result.term, domain).status != Verification::Valid) return 6;
        if (synthesize_refinement(g, root, c, domain, {3, 1000, 100}, strategy, 0).status !=
            SearchStatus::Unknown) return 7;
    }

    FiniteDomain partial{{std::numeric_limits<std::int64_t>::max(), std::int64_t{0}}};
    auto undecided = verify_refinement(c, x, partial, 1);
    if (undecided.status != Verification::Unknown ||
        undecided.reason != Violation::UndefinedPostcondition) return 8;
    auto refuted = verify_refinement(c, x, partial);
    if (refuted.status != Verification::Counterexample || refuted.checked != 2 ||
        refuted.witness != Inputs{std::int64_t{0}}) return 9;

    Contract product{{Sort::Int, Sort::Bool}, Sort::Int, {}, Expr::input(1, Sort::Bool)};
    FiniteDomain grid{{std::int64_t{0}, std::int64_t{1}}, {true, false}};
    auto grid_result = verify_refinement(product, x, grid);
    if (grid_result.checked != 2 || grid_result.witness != Inputs{std::int64_t{0}, false}) return 10;
    product.ensures_term = {};
    if (verify_refinement(product, x, grid, 4).status != Verification::Valid ||
        verify_refinement(product, x, grid, 3).status != Verification::Unknown) return 11;
    grid.back().clear();
    if (verify_refinement(product, x, grid, 0).status != Verification::Valid) return 12;

    auto queries = export_refinement_smt(c, inc);
    if (!queries.violations.starts_with("(set-logic QF_BV)\n(declare-fun x0 () (_ BitVec 64))\n") ||
        queries.violations.find("(_ sign_extend 1)") == std::string::npos ||
        !queries.undefined_predicates.ends_with("(check-sat)\n")) return 13;
    int calls = 0;
    auto status = verify_symbolic_refinement(c, inc, [&](std::string_view query) {
        ++calls;
        return query == queries.violations ? SmtStatus::Unsat : SmtStatus::Sat;
    });
    if (status != Verification::Unknown || calls != 2) return 14;
    status = verify_symbolic_refinement(c, inc, [&](std::string_view) {
        ++calls;
        return SmtStatus::Sat;
    });
    if (status != Verification::Counterexample || calls != 3) return 15;

    Contract identity{{Sort::Int}, Sort::Int, {}, Expr::apply(Op::Eq, {x, y})};
    auto identity_queries = export_refinement_smt(identity, x);
    auto symbolic = synthesize_symbolic_refinement(g, root, identity, [&](std::string_view query) {
        return query == identity_queries.violations || query == identity_queries.undefined_predicates
            ? SmtStatus::Unsat : SmtStatus::Unknown;
    }, {1, 100, 100}, Strategy::TypeDirected);
    if (symbolic.status != SearchStatus::Found || symbolic.term != x) return 16;

    c.requires_term = Expr::literal(false);
    if (verify_refinement(c, x, domain).applicable) return 4;
    return verify_refinement({{}, Sort::Int, {}, {}}, one, {}).checked == 1 ? 0 : 5;
}
