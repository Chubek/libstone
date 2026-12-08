#include "DecisionTree.hpp"
using namespace libstone::firestone::synth;
int main() {
    auto x = Expr::input(0, Sort::Int), y = Expr::input(1, Sort::Int);
    std::vector<Term> predicates{Expr::apply(Op::Lt, {x, y})}, leaves{x, y};
    std::vector<Example> rows{{{std::int64_t{1}, std::int64_t{3}}, std::int64_t{3}},
                              {{std::int64_t{4}, std::int64_t{2}}, std::int64_t{4}}};
    Signature sig{Sort::Int, Sort::Int};
    auto r = learn_decision_tree(sig, Sort::Int, rows, predicates, leaves);
    if (r.status != SearchStatus::Found || term_text(r.term) != "(ite (< i0 i1) i1 i0)") return 1;
    if (learn_decision_tree(sig, Sort::Int, rows, predicates, leaves, {0, 100}).status !=
        SearchStatus::Exhausted) return 2;
    return learn_decision_tree(sig, Sort::Int, rows, predicates, leaves, {6, 1}).status ==
           SearchStatus::Limit ? 0 : 3;
}
