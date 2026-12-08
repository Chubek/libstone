#include "CEGIS.hpp"
using namespace libstone::firestone::synth;
int main() {
    Grammar g({Sort::Int});
    auto n = g.add_hole("N", Sort::Int);
    auto x = Expr::input(0, Sort::Int), c = Expr::literal(std::int64_t{0});
    g.add_leaf(n, c);
    g.add_leaf(n, x);
    auto oracle = finite_reference_oracle(g.signature(), x, {{std::int64_t{0}, std::int64_t{3}}});
    auto r = cegis(g, n, {}, oracle, {1, 100, 100});
    if (r.search.status != SearchStatus::Found || r.search.term != x ||
        r.counterexamples.size() != 1 || r.oracle_calls != 2) return 1;
    auto unknown = cegis(g, n, {}, [](const Term&){return OracleAnswer{Verification::Unknown, {}};});
    if (unknown.search.status != SearchStatus::Unknown || unknown.search.term) return 2;
    if (cegis(g, n, {}, oracle, {1, 100, 100}, 1).search.status != SearchStatus::Limit) return 3;

    auto learned = cegis(g, n, {}, [&](const Term& t) {
        if (t == c) return OracleAnswer{Verification::Unknown, {}};
        return OracleAnswer{Verification::Counterexample, Example{{std::int64_t{1}}, std::int64_t{2}}};
    }, {1, 100, 100}, 2, Strategy::TypeDirected);
    if (learned.search.status != SearchStatus::Exhausted || learned.counterexamples.size() != 1)
        return 5;

    auto inc = Expr::apply(Op::Add, {x, Expr::literal(std::int64_t{1})});
    auto partial = finite_reference_oracle(g.signature(), inc,
                                           {{std::numeric_limits<std::int64_t>::max(), std::int64_t{0}}});
    auto response = partial(c);
    if (response.status != Verification::Counterexample || !response.counterexample ||
        response.counterexample->inputs != Inputs{std::int64_t{0}} ||
        partial(inc).status != Verification::Unknown) return 6;

    try {
        (void)cegis(g, n, {}, [](const Term&) {
            return OracleAnswer{Verification::Counterexample, Example{{std::int64_t{0}}, std::int64_t{0}}};
        });
    } catch (const std::invalid_argument&) { return 0; }
    return 4;
}
