#include "Test.hpp"
#include <limits>

int main() {
    Budget b;
    const auto ty = Type::integer();
    const auto x = Term::free("x", ty), y = Term::free("y", ty);
    const auto zero = integer(0);
    const auto bound0 = Term::bound(0, ty);
    const auto id = Term::bind(Op::Lambda, ty, bound0);
    const auto max = std::numeric_limits<std::size_t>::max();

    // Cutoffs and levels must not wrap on entry to a binder.
    throws_error([&] { (void)shift(id, 1, max, b); });
    throws_error([&] { (void)instantiate_at(id, zero, max, b); });
    throws_error([&] { (void)abstract_at(id, x, max, b); });
    CHECK(shift(id, 1, 0, b) == id);
    throws_error([&] { (void)shift(bound0, -1, 0, b); });
    CHECK(!occurs_free(id, bound0, b));
    CHECK(!occurs_free(zero, zero, b));
    CHECK(occurs_free(binary(Op::Add, x, y), x, b));

    // Substitution under binders lifts open replacement terms.
    const auto body = Term::bind(Op::Lambda, ty, binary(Op::Add, x, bound0));
    const auto replaced = substitute(body, {{x, bound0}}, b);
    CHECK(replaced == Term::bind(Op::Lambda, ty,
                                  binary(Op::Add, Term::bound(1, ty), bound0)));
    CHECK(substitute(binary(Op::Add, x, y), {{x, y}, {y, zero}}, b) ==
          binary(Op::Add, y, zero)); // simultaneous, not recursive
    throws_error([&] { (void)substitute(x, {{x, Term::truth(true)}}, b); });
    CHECK(instantiate(lambda(x, body, b), y, b) ==
          Term::bind(Op::Lambda, ty, binary(Op::Add, y, bound0)));

    // Failed unification must not commit an earlier tentative binding.
    Theory theory;
    Metavariables metas;
    const auto m = metas.declare("m", ty);
    const auto lhs = binary(Op::Add, zero, m);
    const auto rhs = binary(Op::Add, integer(1), y);
    CHECK(!unify(theory, metas, lhs, rhs, b));
    CHECK(metas.bindings().empty());
    CHECK(!unify(theory, metas, m, binary(Op::Add, m, zero), b));
    CHECK(metas.bindings().empty());
    CHECK(unify(theory, metas, m, y, b));
    CHECK(metas.finalize(m, b) == y);

    // A metavariable cannot escape a binder by being solved with its index.
    Metavariables scoped;
    const auto n = scoped.declare("n", ty);
    CHECK(!unify(theory, scoped, Term::bind(Op::Lambda, ty, n), id, b));
    CHECK(scoped.bindings().empty());
    std::cout << "term and substitution regressions passed\n";
}
