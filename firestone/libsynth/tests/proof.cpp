#include "ProofExtraction.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto a = g.add_hole("A", Sort::Int), b = g.add_hole("B", Sort::Int);
    auto x = Expr::input(0, Sort::Int), c = Expr::literal(std::int64_t{1});
    g.add_leaf(a,x); g.add_leaf(b,c); g.add_rule(a,Op::Add,{a,b});
    auto t = Expr::apply(Op::Add,{x,c});
    auto p = extract_derivation(g,a,t);
    if (!p || !check_derivation(g,a,t,p) || extract_derivation(g,b,t)) return 1;
    auto fake = std::make_shared<DerivationProof>(DerivationProof{a, 500, p->premises});
    if (check_derivation(g,a,t,fake)) return 2;
    auto swapped = Expr::apply(Op::Add,{c,x});
    return check_derivation(g,a,swapped,p) ? 3 : 0;
}
