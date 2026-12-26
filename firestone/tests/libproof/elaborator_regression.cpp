#include "Test.hpp"

int main() {
    const auto ty = Type::integer();
    Theory theory;
    Budget b;

    // Two-argument push must isolate its local from external terms introduced
    // afterwards, even if an external caller observes and reuses its spelling.
    {
        Elaborator el(theory);
        const auto local = el.push("x", ty);
        CHECK(el.lookup("x") == local);
        std::optional<Term> external;
        try { external = Term::free(local.symbol(), ty); } catch (const Error&) {}
        if (external) {
            CHECK(*external != local);
            const auto result = el.pop_bind(Op::Lambda, binary(Op::Add, local, *external), b);
            CHECK(result == Term::bind(Op::Lambda, ty,
                                      binary(Op::Add, Term::bound(0, ty), *external)));
        } else {
            // Reserving the internal spelling from public free construction is
            // also safe, provided scope is still intact.
            CHECK(el.lookup("x") == local);
            CHECK(el.pop_bind(Op::Lambda, local, b) ==
                  Term::bind(Op::Lambda, ty, Term::bound(0, ty)));
        }
    }

    // A subsequently declared metavariable must not alias a lexical local.
    {
        Elaborator el(theory);
        const auto local = el.push("x", ty);
        std::optional<Term> meta;
        try { meta = el.metas().declare(local.symbol(), ty); } catch (const Error&) {}
        if (meta) {
            CHECK(*meta != local);
            CHECK(!el.metas().declared(local));
            const auto result = el.pop_bind(Op::Lambda, binary(Op::Add, local, *meta), b);
            CHECK(result == Term::bind(Op::Lambda, ty,
                                      binary(Op::Add, Term::bound(0, ty), *meta)));
        } else {
            CHECK(el.lookup("x") == local);
            CHECK(el.pop_bind(Op::Lambda, local, b) ==
                  Term::bind(Op::Lambda, ty, Term::bound(0, ty)));
        }
    }

    // Nested shadowing binds the intended identities, not the source names.
    {
        Elaborator el(theory);
        const auto outer = el.push("x", ty);
        const auto inner = el.push("x", ty);
        CHECK(outer != inner);
        CHECK(el.lookup("x") == inner);
        const auto inner_lambda = el.pop_bind(Op::Lambda, binary(Op::Add, outer, inner), b);
        CHECK(el.lookup("x") == outer);
        const auto both = el.pop_bind(Op::Lambda, inner_lambda, b);
        CHECK(both == Term::bind(Op::Lambda, ty, Term::bind(Op::Lambda, ty,
                      binary(Op::Add, Term::bound(1, ty), Term::bound(0, ty)))));
    }

    // Both push overloads keep ordinary free variables distinct, including
    // when substitution and unification operate on the same pair of terms.
    {
        Elaborator el(theory);
        const auto free = Term::free("outside", ty);
        const auto local = el.push("x", ty, {free});
        // An unresolved lexical local must not escape as a finished term.
        throws_error([&] { (void)el.finish(local); });
        const auto same_spelling = Term::free(local.symbol(), ty);
        CHECK(substitute(binary(Op::Add, local, same_spelling),
                         {{same_spelling, free}}, b) == binary(Op::Add, local, free));
        Metavariables metas;
        CHECK(!unify(theory, metas, local, same_spelling, b));
        throws_error([&] { (void)el.pop_bind(Op::Forall, local, b); });
        CHECK(el.lookup("x") == local); // failed binding leaves the scope intact
        const auto closed = el.pop_bind(Op::Lambda, binary(Op::Add, local, free), b);
        CHECK(el.finish(closed) == closed);
    }

    // Bound-variable occurrences cannot be exported as a metavariable solution.
    {
        Metavariables metas;
        const auto m = metas.declare("m", ty);
        const auto left = Term::bind(Op::Lambda, ty, m);
        const auto right = Term::bind(Op::Lambda, ty, Term::bound(0, ty));
        CHECK(!unify(theory, metas, left, right, b));
        CHECK(metas.bindings().empty());
    }
    std::cout << "elaborator regressions passed\n";
}
