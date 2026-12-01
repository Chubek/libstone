#ifdef NDEBUG
#undef NDEBUG
#endif
// Standalone test for the bounded string fragment. This translation unit only
// includes the two owned headers' public surface plus the C++17 stdlib; it does
// not touch Session, solver.hpp, or any other theory header. Coordinated build
// wiring (a CTest target) is added separately by the coordinator.
#include <smtlib2/strings.hpp>
#include <cassert>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace smtlib2::strings;

// ---------- small builders ----------
static StringTerm Var(std::size_t i) {
    StringTerm t; t.is_variable = true; t.variable = i; return t;
}
static StringTerm Lit(std::string s) {
    StringTerm t; t.is_variable = false; t.literal = std::move(s); return t;
}
static StringAtom WordEq(std::vector<StringTerm> left, std::vector<StringTerm> right,
                         bool disequality = false) {
    StringAtom a; a.kind = StringAtomKind::word;
    a.word.left = std::move(left); a.word.right = std::move(right);
    a.word.disequality = disequality;
    return a;
}
static StringAtom Len(std::size_t v, LengthRelation rel, std::size_t value) {
    StringAtom a; a.kind = StringAtomKind::length;
    a.length.variable = v; a.length.relation = rel; a.length.value = value;
    return a;
}
static std::string Alphabet(std::size_t m) {
    static const char pool[] = "abcdefghijklmnopqrstuvwxyz";
    return std::string(pool, m < 26 ? m : 26);
}
static StringProblem Base(std::string alphabet, std::size_t n, std::size_t L) {
    StringProblem p; p.alphabet = std::move(alphabet);
    p.num_variables = n; p.max_total_length = L; return p;
}

// A fixed, genuinely UNSAT problem (unbounded too): X = "a" AND X = "b".
static StringProblem make_unsat() {
    StringProblem p = Base("ab", 1, 3);
    p.atoms.push_back(WordEq({Var(0)}, {Lit("a")})); // atom 0
    p.atoms.push_back(WordEq({Var(0)}, {Lit("b")})); // atom 1
    return p;
}

int main() {
    // ---------------------------------------------------------------
    // 1. Enumerator completeness vs. the INDEPENDENT DP cardinality.
    //    (white-box check that the space is fully & exactly enumerated)
    // ---------------------------------------------------------------
    for (std::size_t n = 0; n <= 3; ++n)
        for (std::size_t m = 1; m <= 3; ++m)
            for (std::size_t L = 0; L <= 3; ++L) {
                StringProblem p = Base(Alphabet(m), n, L);
                std::size_t work = 100000000;
                std::size_t count = 0;
                auto er = strings_detail::enumerate(
                    p, work, [&](const StringsModel&) { ++count; return true; });
                assert(er == strings_detail::EnumResult::completed);
                assert(count == strings_detail::space_size(n, m, L, 100000000));
            }
    // A few hand-computed values: N = sum_{t=0..L} m^t * C(t+n-1, n-1).
    assert(strings_detail::space_size(2, 2, 1, 1000000) == 5);   // 1 + 2*2
    assert(strings_detail::space_size(1, 2, 2, 1000000) == 7);   // 1+2+4
    assert(strings_detail::space_size(2, 2, 2, 1000000) == 17);  // 1 +4 +12
    assert(strings_detail::space_size(0, 3, 5, 1000000) == 1);   // no variables

    // ---------------------------------------------------------------
    // 2. Concatenation SAT + independent model validation.
    // ---------------------------------------------------------------
    {
        // X ++ Y == "ab"
        StringProblem p = Base("ab", 2, 2);
        p.atoms.push_back(WordEq({Var(0), Var(1)}, {Lit("ab")}));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(r.model.size() == 2);
        assert(r.model[0] + r.model[1] == "ab");
        assert(check_strings_model(p, r.model));          // independent re-check
        assert(r.reason == StringsUnknownReason::none);
        // determinism
        StringsResult r2 = solve_strings(p);
        assert(r2.status == StringsStatus::sat && r2.model == r.model);
    }
    {
        // X ++ "b" == "ab"  => X == "a"
        StringProblem p = Base("ab", 1, 3);
        p.atoms.push_back(WordEq({Var(0), Lit("b")}, {Lit("ab")}));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(r.model.size() == 1 && r.model[0] == "a");
        assert(check_strings_model(p, r.model));
    }

    // ---------------------------------------------------------------
    // 3. Concatenation UNSAT + checkable exhaustive certificate.
    //    X ++ X == "a" is impossible (even length vs length 1).
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("ab", 1, 4);
        p.atoms.push_back(WordEq({Var(0), Var(0)}, {Lit("a")}));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        assert(r.model.empty());
        assert(!r.certificate.violated.empty());
        assert(check_strings_certificate(p, r.certificate)); // independent checker
        StringsResult r2 = solve_strings(p);
        assert(r2.status == StringsStatus::unsat &&
               r2.certificate.violated == r.certificate.violated);
    }
    {
        // The canonical contradiction: X = "a" AND X = "b".
        StringProblem p = make_unsat();
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        assert(check_strings_certificate(p, r.certificate));
        assert(r.certificate.violated.size() ==
               strings_detail::space_size(1, 2, 3, 1000000)); // 15 assignments
    }

    // ---------------------------------------------------------------
    // 4. Length constraints (sat, contradictory length unsat, combined).
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("ab", 1, 4);
        p.atoms.push_back(Len(0, LengthRelation::eq, 2));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(r.model[0].size() == 2);
        assert(check_strings_model(p, r.model));
    }
    {
        // len(X) == 2 AND len(X) == 3 is contradictory in ANY bound.
        StringProblem p = Base("ab", 1, 4);
        p.atoms.push_back(Len(0, LengthRelation::eq, 2));
        p.atoms.push_back(Len(0, LengthRelation::eq, 3));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        assert(check_strings_certificate(p, r.certificate));
    }
    {
        // X == "ab" AND len(X) == 2 -> sat; model is forced.
        StringProblem p = Base("ab", 1, 3);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("ab")}));
        p.atoms.push_back(Len(0, LengthRelation::eq, 2));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(r.model[0] == "ab");
        assert(check_strings_model(p, r.model));
        // len(X) == 1 with the same equation -> UNSAT (no length-1 word = "ab").
        p.atoms[1] = Len(0, LengthRelation::eq, 1);
        StringsResult r2 = solve_strings(p);
        assert(r2.status == StringsStatus::unsat);
        assert(check_strings_certificate(p, r2.certificate));
    }

    // ---------------------------------------------------------------
    // 5. Word disequality + length -> UNSAT, and disequality SAT.
    // ---------------------------------------------------------------
    {
        // X != "a"  -> sat (X = "").
        StringProblem p = Base("ab", 1, 2);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("a")}, /*disequality=*/true));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(check_strings_model(p, r.model));
        assert(r.model[0] != "a");
    }
    {
        // len(X)==1 AND X!="a" AND X!="b" over {a,b} -> UNSAT.
        StringProblem p = Base("ab", 1, 1);
        p.atoms.push_back(Len(0, LengthRelation::eq, 1));
        p.atoms.push_back(WordEq({Var(0)}, {Lit("a")}, true));
        p.atoms.push_back(WordEq({Var(0)}, {Lit("b")}, true));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        assert(check_strings_certificate(p, r.certificate));
    }

    // ---------------------------------------------------------------
    // 6. Ground (no-variable) word equations: n = 0 edge case.
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("abc", 0, 0);
        p.atoms.push_back(WordEq({Lit("ab"), Lit("c")}, {Lit("abc")}));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(r.model.empty());
        assert(check_strings_model(p, r.model));
    }
    {
        StringProblem p = Base("abc", 0, 0);
        p.atoms.push_back(WordEq({Lit("a")}, {Lit("b")}));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        assert(r.certificate.violated.size() == 1); // exactly one assignment
        assert(check_strings_certificate(p, r.certificate));
    }

    // ---------------------------------------------------------------
    // 7. Model checker REJECTS bad models (independent re-evaluation).
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("ab", 1, 3);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("ab")}));
        assert(check_strings_model(p, {"ab"}));            // the real model
        assert(!check_strings_model(p, {"ba"}));           // wrong word
        assert(!check_strings_model(p, {"ac"}));           // byte outside alphabet
        assert(!check_strings_model(p, {"aaaa"}));         // length exceeds L=3
        assert(!check_strings_model(p, {}));               // wrong arity
        assert(!check_strings_model(p, {"ab"}, 1));        // budget-exhausted -> reject
        // A model for an UNSAT problem must also be rejected.
        StringProblem u = make_unsat();
        assert(!check_strings_model(u, {"a"}));
        assert(!check_strings_model(u, {"b"}));
    }

    // ---------------------------------------------------------------
    // 8. Certificate checker REJECTS forged / incomplete certificates.
    // ---------------------------------------------------------------
    {
        StringProblem p = make_unsat();
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        const StringsCertificate good = r.certificate;
        assert(check_strings_certificate(p, good));

        StringsCertificate forged;
        // (a) truncated
        forged = good; forged.violated.pop_back();
        assert(!check_strings_certificate(p, forged));
        // (b) extra trailing entry
        forged = good; forged.violated.push_back(0);
        assert(!check_strings_certificate(p, forged));
        // (c) out-of-range atom index
        forged = good; forged.violated[0] = 9999;
        assert(!check_strings_certificate(p, forged));
        // (d) wrong-arity certificate (size mismatch with |D_L|)
        forged.violated.assign(2, 0);
        assert(!check_strings_certificate(p, forged));
        // (e) budget-exhausted verification is a rejection, never acceptance
        assert(!check_strings_certificate(p, good, 1));
    }
    {
        // No valid certificate can exist for a SAT problem: a satisfying
        // assignment makes its cited atom HOLD, which the checker rejects.
        StringProblem p = Base("ab", 1, 3);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("ab")}));
        assert(solve_strings(p).status == StringsStatus::sat);
        const std::size_t N = strings_detail::space_size(1, 2, 3, 1000000);
        StringsCertificate fake; fake.violated.assign(N, 0); // cite atom 0 everywhere
        assert(!check_strings_certificate(p, fake));
    }

    // ---------------------------------------------------------------
    // 9. Bound / budget EXCEEDED -> UNKNOWN, NEVER unsat.
    // ---------------------------------------------------------------
    {
        // (a) configured max_total_length exceeds the hard enumeration cap.
        StringProblem p = Base("ab", 1, kStringsMaxTotalLength + 5);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("a")}));
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unknown);
        assert(r.reason == StringsUnknownReason::bound_exceeded);
        assert(r.model.empty() && r.certificate.violated.empty());
    }
    {
        // (b) work budget too small to FINISH the search -> incomplete, NOT unsat.
        StringProblem p = make_unsat();
        StringsResult small = solve_strings(p, 30);
        assert(small.status == StringsStatus::unknown);
        assert(small.reason == StringsUnknownReason::incomplete_search);
        // control: the SAME problem with a sufficient budget is a certified UNSAT.
        StringsResult full = solve_strings(p, 1000000);
        assert(full.status == StringsStatus::unsat);
        assert(check_strings_certificate(p, full.certificate));
    }

    // ---------------------------------------------------------------
    // 10. Invalid / out-of-fragment constructs -> UNKNOWN (distinct reason).
    // ---------------------------------------------------------------
    {
        // empty alphabet
        StringProblem p = Base("", 1, 2);
        p.atoms.push_back(Len(0, LengthRelation::eq, 1));
        assert(solve_strings(p).status == StringsStatus::unknown);
        assert(solve_strings(p).reason == StringsUnknownReason::invalid_problem);
    }
    {
        // duplicate alphabet bytes
        StringProblem p = Base("aa", 1, 2);
        p.atoms.push_back(Len(0, LengthRelation::eq, 1));
        assert(solve_strings(p).reason == StringsUnknownReason::invalid_problem);
    }
    {
        // literal containing a byte outside the alphabet
        StringProblem p = Base("ab", 1, 2);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("c")}));
        assert(solve_strings(p).reason == StringsUnknownReason::invalid_problem);
    }
    {
        // variable term index out of range
        StringProblem p = Base("ab", 1, 2);
        p.atoms.push_back(WordEq({Var(5)}, {Lit("a")}));
        assert(solve_strings(p).reason == StringsUnknownReason::invalid_problem);
    }
    {
        // length atom variable index out of range
        StringProblem p = Base("ab", 1, 2);
        p.atoms.push_back(Len(5, LengthRelation::eq, 1));
        assert(solve_strings(p).reason == StringsUnknownReason::invalid_problem);
    }

    // ---------------------------------------------------------------
    // 11. No atoms: vacuously satisfiable; empty model is a valid SAT model.
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("ab", 2, 2);
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::sat);
        assert(r.model.size() == 2 && r.model[0].empty() && r.model[1].empty());
        assert(check_strings_model(p, r.model));
    }

    // ---------------------------------------------------------------
    // 12. Unsupported-construct flag -> UNKNOWN (unsupported_construct),
    //     distinct from a structural error; both independent checkers reject
    //     the flagged problem even when handed a plausible model/certificate.
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("ab", 1, 2);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("a")}));
        p.has_unsupported_construct = true; // e.g. a str.contains in the source
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unknown);
        assert(r.reason == StringsUnknownReason::unsupported_construct);
        assert(r.model.empty() && r.certificate.violated.empty());
        assert(!check_strings_model(p, {"a"}));
        StringsCertificate dummy;
        assert(!check_strings_certificate(p, dummy));
    }

    // ---------------------------------------------------------------
    // 13. Variable-count cap -> UNKNOWN (invalid_problem); the cap also bounds
    //     enumerator recursion depth. Just under the cap with L=0 is a single
    //     vacuously-satisfiable assignment.
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("a", kStringsMaxVariables + 1, 0);
        StringsResult over = solve_strings(p);
        assert(over.status == StringsStatus::unknown);
        assert(over.reason == StringsUnknownReason::invalid_problem);
        StringProblem q = Base("a", kStringsMaxVariables, 0);
        StringsResult under = solve_strings(q, 1000000);
        assert(under.status == StringsStatus::sat);
        assert(under.model.size() == kStringsMaxVariables);
        assert(check_strings_model(q, under.model));
    }

    // ---------------------------------------------------------------
    // 14. Bogus-witness rejection: the independent checker re-evaluates ALL
    //     atoms, so a model satisfying the word equation but violating a length
    //     constraint (or a word disequality) is rejected. Injecting a fake
    //     model into a result does not fool the checker.
    // ---------------------------------------------------------------
    {
        StringProblem p = Base("ab", 1, 4);
        p.atoms.push_back(WordEq({Var(0)}, {Lit("ab")})); // X == "ab"
        p.atoms.push_back(Len(0, LengthRelation::le, 1)); // len(X) <= 1
        assert(!check_strings_model(p, {"ab"})); // fits eq, violates length
        StringsResult r = solve_strings(p);
        assert(r.status == StringsStatus::unsat);
        assert(check_strings_certificate(p, r.certificate));
        StringsResult forged = r;                 // forge a SAT-shaped witness
        forged.status = StringsStatus::sat;
        forged.model = {"ab"};
        assert(!check_strings_model(p, forged.model));
    }
    {
        StringProblem p = Base("ab", 1, 2);
        p.atoms.push_back(Len(0, LengthRelation::eq, 1));
        p.atoms.push_back(WordEq({Var(0)}, {Lit("a")}, true)); // X != "a"
        assert(!check_strings_model(p, {"a"})); // violates disequality
        assert(check_strings_model(p, {"b"})); // satisfies both atoms
    }

    std::puts("strings: all bounded-fragment checks passed");
    return 0;
}
