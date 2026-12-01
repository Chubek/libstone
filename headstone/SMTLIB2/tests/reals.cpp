// Standalone test for include/smtlib2/reals.hpp (QF_LRA exact decision procedure).
// Self-contained: only arithmetic.hpp + the C++17 standard library are used.
// Build:
//   c++ -std=c++17 -O1 -I.../include tests/reals.cpp -o gap_reals && ./gap_reals
//   clang++ -std=c++17 -O1 -g -fsanitize=address,undefined \
//       -I.../include tests/reals.cpp -o gap_reals && ./gap_reals
#include "smtlib2/reals.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <vector>

using namespace smtlib2;       // Rational, Integer
using namespace smtlib2::lra;  // the standalone QF_LRA facility

static Rational R(long long n) {
    return Rational(Integer(static_cast<std::int64_t>(n)));
}
static Rational Q(long long n, long long d) {
    return Rational(Integer(static_cast<std::int64_t>(n)),
                    Integer(static_cast<std::int64_t>(d)));
}
static LraConstraint mk(LraOp op, std::vector<Rational> coeff, Rational rhs) {
    LraConstraint c;
    c.op = op;
    c.coeff = std::move(coeff);
    c.rhs = rhs;
    return c;
}
static LraLin lin(std::initializer_list<long long> coeffs, long long constant = 0) {
    LraLin l;
    for (long long x : coeffs) l.coeff.push_back(R(x));
    l.constant = R(constant);
    return l;
}
static LraProblem one(LraOp op, std::vector<Rational> coeff, Rational rhs) {
    LraProblem p;
    p.num_vars = coeff.size();
    p.constraints.push_back(mk(op, std::move(coeff), rhs));
    return p;
}

static void expect_sat(const LraProblem& p, std::size_t work = 100000) {
    LraResult r = solve_lra(p, work);
    assert(r.status == LraStatus::sat);
    assert(r.model.size() == p.num_vars);
    assert(check_lra_model(p, r.model));
}
static void expect_unsat(const LraProblem& p, std::size_t work = 100000) {
    LraResult r = solve_lra(p, work);
    assert(r.status == LraStatus::unsat);
    assert(check_lra_certificate(p, r.certificate, work));
}
static void expect_unknown(const LraProblem& p, std::size_t work) {
    LraResult r = solve_lra(p, work);
    assert(r.status == LraStatus::unknown);
    assert(!r.reason.empty());
}

// 1. Simple SAT, model validated independently.
static void test_sat_simple() {
    LraProblem p = one(LraOp::le, {R(1)}, R(5)); // x <= 5
    expect_sat(p);
    LraResult r = solve_lra(p, 1000);
    assert(r.model.size() == 1 && r.model[0] <= R(5));
    assert(check_lra_model(p, {R(5)}));
    assert(check_lra_model(p, {R(-100)}));
    assert(!check_lra_model(p, {R(6)}));
}

// 2. Model checker exercises every operator with exact Rational arithmetic.
static void test_all_operators_model_checker() {
    assert(check_lra_model(one(LraOp::le, {R(1)}, R(5)), {R(5)}));
    assert(!check_lra_model(one(LraOp::le, {R(1)}, R(5)), {R(6)}));
    assert(check_lra_model(one(LraOp::lt, {R(1)}, R(5)), {R(4)}));
    assert(!check_lra_model(one(LraOp::lt, {R(1)}, R(5)), {R(5)}));
    assert(check_lra_model(one(LraOp::ge, {R(1)}, R(5)), {R(5)}));
    assert(!check_lra_model(one(LraOp::ge, {R(1)}, R(5)), {R(4)}));
    assert(check_lra_model(one(LraOp::gt, {R(1)}, R(5)), {R(6)}));
    assert(!check_lra_model(one(LraOp::gt, {R(1)}, R(5)), {R(5)}));
    assert(check_lra_model(one(LraOp::eq, {R(1)}, R(5)), {R(5)}));
    assert(!check_lra_model(one(LraOp::eq, {R(1)}, R(5)), {R(6)}));
    assert(check_lra_model(one(LraOp::ne, {R(1)}, R(5)), {R(6)}));
    assert(!check_lra_model(one(LraOp::ne, {R(1)}, R(5)), {R(5)}));
    // fractional values and boundaries
    assert(check_lra_model(one(LraOp::le, {R(1)}, Q(7, 2)), {Q(7, 2)}));
    assert(!check_lra_model(one(LraOp::le, {R(1)}, Q(7, 2)), {R(4)}));
    assert(check_lra_model(one(LraOp::ge, {Q(1, 2)}, R(1)), {R(3)}));
    assert(!check_lra_model(one(LraOp::ge, {Q(1, 2)}, R(1)), {R(1)}));
    // wrong arity is always rejected
    LraProblem p2 = one(LraOp::le, {R(1), R(0)}, R(5));
    assert(check_lra_model(p2, {R(1), R(99)}));
    assert(!check_lra_model(p2, {R(1)}));
    assert(!check_lra_model(p2, {R(1), R(2), R(3)}));
    // a model satisfying all but one of several constraints is rejected
    LraProblem box;
    box.num_vars = 1;
    box.constraints.push_back(mk(LraOp::ge, {R(1)}, R(1)));
    box.constraints.push_back(mk(LraOp::le, {R(1)}, R(5)));
    box.constraints.push_back(mk(LraOp::le, {R(1)}, R(10)));
    assert(check_lra_model(box, {R(3)}));
    assert(!check_lra_model(box, {R(0)}));  // violates x >= 1
    assert(!check_lra_model(box, {R(7)}));  // violates x <= 5
}

// 3. Solver decides each operator, plus equality contradictions.
static void test_operators_solve() {
    expect_sat(one(LraOp::le, {R(1)}, R(5)));
    expect_sat(one(LraOp::lt, {R(1)}, R(5)));
    expect_sat(one(LraOp::ge, {R(1)}, R(5)));
    expect_sat(one(LraOp::gt, {R(1)}, R(5)));
    expect_sat(one(LraOp::eq, {R(1)}, R(5)));
    expect_sat(one(LraOp::ne, {R(1)}, R(5)));
    {
        LraResult r = solve_lra(one(LraOp::eq, {R(1)}, R(5)), 1000);
        assert(r.status == LraStatus::sat && r.model[0] == R(5));
    }
    {
        LraProblem p; p.num_vars = 1; // x=5 AND x=6
        p.constraints.push_back(mk(LraOp::eq, {R(1)}, R(5)));
        p.constraints.push_back(mk(LraOp::eq, {R(1)}, R(6)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x=5 AND x<=4
        p.constraints.push_back(mk(LraOp::eq, {R(1)}, R(5)));
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(4)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x=5 AND x>=2 AND x<=9 -> SAT
        p.constraints.push_back(mk(LraOp::eq, {R(1)}, R(5)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(2)));
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(9)));
        expect_sat(p);
    }
}

// 4. Strict vs non-strict boundaries (needs strictness propagation).
static void test_strict_boundary() {
    {
        LraProblem p; p.num_vars = 1; // x < 3 AND x >= 3 -> UNSAT
        p.constraints.push_back(mk(LraOp::lt, {R(1)}, R(3)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x <= 3 AND x >= 3 -> SAT at 3
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(3)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat && r.model[0] == R(3));
        assert(check_lra_model(p, r.model));
    }
    {
        LraProblem p; p.num_vars = 1; // x <= 3 AND x > 3 -> UNSAT
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(3)));
        p.constraints.push_back(mk(LraOp::gt, {R(1)}, R(3)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x < 3 AND x > 3 -> UNSAT
        p.constraints.push_back(mk(LraOp::lt, {R(1)}, R(3)));
        p.constraints.push_back(mk(LraOp::gt, {R(1)}, R(3)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x > 2 AND x < 3 -> SAT strictly inside
        p.constraints.push_back(mk(LraOp::gt, {R(1)}, R(2)));
        p.constraints.push_back(mk(LraOp::lt, {R(1)}, R(3)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] > R(2) && r.model[0] < R(3));
    }
    {
        LraProblem p; p.num_vars = 1; // x >= 1 AND x <= 1 -> SAT at boundary
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(1)));
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(1)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat && r.model[0] == R(1));
        assert(check_lra_model(p, r.model));
    }
}

// 5. Strict SAT needs a point strictly inside the bounds (midpoint / offset).
static void test_strict_sat_midpoint() {
    {
        LraProblem p; p.num_vars = 1;
        p.constraints.push_back(mk(LraOp::gt, {R(1)}, R(1)));
        p.constraints.push_back(mk(LraOp::lt, {R(1)}, R(3)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] > R(1) && r.model[0] < R(3));
    }
    {
        LraProblem p; p.num_vars = 1; // tight strict interval (1,2)
        p.constraints.push_back(mk(LraOp::gt, {R(1)}, R(1)));
        p.constraints.push_back(mk(LraOp::lt, {R(1)}, R(2)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] > R(1) && r.model[0] < R(2));
    }
}

// 6. Exact rational coefficients (no host floating point).
static void test_rational_coefficients() {
    {
        LraProblem p; p.num_vars = 1; // (1/2)x <= 1 -> x <= 2, x >= 3 -> UNSAT
        p.constraints.push_back(mk(LraOp::le, {Q(1, 2)}, R(1)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // (3/2)x <= 3 -> x <= 2, x >= 5 -> UNSAT
        p.constraints.push_back(mk(LraOp::le, {Q(3, 2)}, R(3)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(5)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x <= 1/2 AND x >= 1/2 -> SAT at 1/2
        p.constraints.push_back(mk(LraOp::le, {R(1)}, Q(1, 2)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, Q(1, 2)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(r.model[0] == Q(1, 2));
        assert(check_lra_model(p, r.model));
    }
    {
        LraProblem p; p.num_vars = 1; // (1/3)x <= 1 AND 0<=x<=100 -> SAT
        p.constraints.push_back(mk(LraOp::le, {Q(1, 3)}, R(1)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(0)));
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(100)));
        expect_sat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // (2/3)x = 4/3 -> x = 2
        p.constraints.push_back(mk(LraOp::eq, {Q(2, 3)}, Q(4, 3)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] == R(2));
    }
}

// 7. UNSAT certificate: accept the real one, reject every bogus variant.
static void test_unsat_certificate_tamper() {
    LraProblem p; p.num_vars = 1; // x >= 3 AND x <= 2
    p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
    p.constraints.push_back(mk(LraOp::le, {R(1)}, R(2)));
    LraResult r = solve_lra(p, 1000);
    assert(r.status == LraStatus::unsat);
    assert(check_lra_certificate(p, r.certificate, 1000));
    assert(r.certificate.branches.size() == 1);
    assert(r.certificate.branches[0].multipliers.size() == 2);
    // real Farkas multipliers are [1, 1]
    assert(r.certificate.branches[0].multipliers[0] == R(1));
    assert(r.certificate.branches[0].multipliers[1] == R(1));

    { LraCertificate c = r.certificate; // negative multiplier
      c.branches[0].multipliers[0] = R(-1);
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // all-zero: not a contradiction
      c.branches[0].multipliers = {R(0), R(0)};
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // does not collapse to a constant (A != 0)
      c.branches[0].multipliers[0] = R(2); // {2,1} -> A = -1
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // too few multipliers
      c.branches[0].multipliers.pop_back();
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // too many multipliers
      c.branches[0].multipliers.push_back(R(1));
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraProblem q = one(LraOp::le, {R(1)}, R(9)); // cert for p applied to a different problem
      assert(!check_lra_certificate(q, r.certificate, 1000)); }
    { LraCertificate empty; // empty certificate
      assert(!check_lra_certificate(p, empty, 1000)); }
    // A certificate for a SAT problem must be rejected.
    {
        LraProblem satp = one(LraOp::le, {R(1)}, R(5));
        LraCertificate bogus;
        LraFarkasCombination fc;
        fc.signs = {};
        fc.multipliers = {R(1)};
        bogus.branches.push_back(fc);
        assert(!check_lra_certificate(satp, bogus, 1000));
    }
}

// 8. A combination that collapses to a constant but is NOT a contradiction
//    (Bc <= 0) must be rejected, even though the problem is genuinely UNSAT.
static void test_certificate_collapses_but_not_contradiction() {
    LraProblem p; p.num_vars = 1;
    p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));   // base0 {-1, 3}
    p.constraints.push_back(mk(LraOp::le, {R(1)}, R(2)));   // base1 {1, -2}
    p.constraints.push_back(mk(LraOp::le, {R(1)}, R(100))); // base2 {1, -100}
    expect_unsat(p);
    LraCertificate fake;
    LraFarkasCombination fc;
    fc.signs = {};
    fc.multipliers = {R(1), R(0), R(1)}; // base0 + base2 -> A=0, Bc=-97 (<=0)
    fake.branches.push_back(fc);
    assert(!check_lra_certificate(p, fake, 1000));
}

// 9. Disequality SAT.
static void test_diseq_sat() {
    {
        LraProblem p = one(LraOp::ne, {R(1)}, R(5)); // x != 5
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] != R(5));
    }
    {
        LraProblem p; p.num_vars = 1; // x != 5 AND 1 <= x <= 10 -> SAT
        p.constraints.push_back(mk(LraOp::ne, {R(1)}, R(5)));
        p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(1)));
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(10)));
        expect_sat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // x != 0 AND x != 1 AND x <= 5 -> SAT
        p.constraints.push_back(mk(LraOp::ne, {R(1)}, R(0)));
        p.constraints.push_back(mk(LraOp::ne, {R(1)}, R(1)));
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(5)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] != R(0) && r.model[0] != R(1));
    }
}

// 10. Only one disequality-sign branch is infeasible; the other is SAT.
static void test_diseq_partial_branch_sat() {
    LraProblem p; p.num_vars = 1; // x > 5 AND x != 5
    p.constraints.push_back(mk(LraOp::gt, {R(1)}, R(5)));
    p.constraints.push_back(mk(LraOp::ne, {R(1)}, R(5)));
    LraResult r = solve_lra(p, 1000);
    assert(r.status == LraStatus::sat);
    assert(check_lra_model(p, r.model));
    assert(r.model[0] > R(5) && r.model[0] != R(5));
}

// 11. Disequality UNSAT: x = 5 AND x != 5. Both sign branches refuted,
//     and every tampering of the two-branch certificate is rejected.
static void test_diseq_unsat_certificate_tamper() {
    LraProblem p; p.num_vars = 1;
    p.constraints.push_back(mk(LraOp::eq, {R(1)}, R(5)));
    p.constraints.push_back(mk(LraOp::ne, {R(1)}, R(5)));
    LraResult r = solve_lra(p, 1000);
    assert(r.status == LraStatus::unsat);
    assert(r.certificate.branches.size() == 2);
    assert(check_lra_certificate(p, r.certificate, 1000));

    { LraCertificate c = r.certificate; // dropped branch -> uncovered sign vector
      c.branches.pop_back();
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // invalid sign value
      c.branches[0].signs = {7};
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // wrong signs width
      c.branches[0].signs = {};
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // both branches claim the same sign
      c.branches[1].signs = c.branches[0].signs;
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // negative multiplier in a branch
      c.branches[0].multipliers[0] = R(-5);
      assert(!check_lra_certificate(p, c, 1000)); }
    { LraCertificate c = r.certificate; // wrong multiplier width in a branch
      c.branches[1].multipliers.push_back(R(1));
      assert(!check_lra_certificate(p, c, 1000)); }

    // x = 5 AND x != 6 -> SAT (disequality does not conflict with equality)
    LraProblem q; q.num_vars = 1;
    q.constraints.push_back(mk(LraOp::eq, {R(1)}, R(5)));
    q.constraints.push_back(mk(LraOp::ne, {R(1)}, R(6)));
    expect_sat(q);
}

// 12. Multi-argument distinct (pairwise disequalities): SAT / UNSAT / vacuous
//     / self-distinct contradiction.
static void test_distinct() {
    {
        LraProblem p; p.num_vars = 2; // distinct x y -> x != y (SAT)
        add_distinct(p, {lin({1, 0}), lin({0, 1})});
        expect_sat(p);
    }
    {
        LraProblem p; p.num_vars = 2; // x != y AND x - y = 0 -> UNSAT
        add_distinct(p, {lin({1, 0}), lin({0, 1})});
        p.constraints.push_back(mk(LraOp::eq, {R(1), R(-1)}, R(0)));
        expect_unsat(p);
    }
    {
        LraProblem p; p.num_vars = 3; // distinct x y z -> all pairwise != (SAT)
        add_distinct(p, {lin({1, 0, 0}), lin({0, 1, 0}), lin({0, 0, 1})});
        LraResult r = solve_lra(p, 100000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] != r.model[1]);
        assert(r.model[0] != r.model[2]);
        assert(r.model[1] != r.model[2]);
    }
    {
        LraProblem p; p.num_vars = 2; // (distinct t) is vacuous
        add_distinct(p, {lin({1, 0})});
        expect_sat(p);
    }
    {
        LraProblem p; p.num_vars = 1; // (distinct x x) -> 0 != 0 -> UNSAT
        add_distinct(p, {lin({1}), lin({1})});
        expect_unsat(p);
    }
}

// 13. Fourier-Motzkin strictness propagation through a combination.
static void test_farkas_strict_propagation() {
    {
        LraProblem p; p.num_vars = 2; // x+y < 2, x>=1, y>=1 -> UNSAT
        p.constraints.push_back(mk(LraOp::lt, {R(1), R(1)}, R(2)));
        p.constraints.push_back(mk(LraOp::ge, {R(1), R(0)}, R(1)));
        p.constraints.push_back(mk(LraOp::ge, {R(0), R(1)}, R(1)));
        expect_unsat(p);
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::unsat);
        assert(check_lra_certificate(p, r.certificate, 1000));
    }
    {
        LraProblem p; p.num_vars = 2; // non-strict counterpart -> SAT at (1,1)
        p.constraints.push_back(mk(LraOp::le, {R(1), R(1)}, R(2)));
        p.constraints.push_back(mk(LraOp::ge, {R(1), R(0)}, R(1)));
        p.constraints.push_back(mk(LraOp::ge, {R(0), R(1)}, R(1)));
        LraResult r = solve_lra(p, 1000);
        assert(r.status == LraStatus::sat);
        assert(check_lra_model(p, r.model));
        assert(r.model[0] == R(1) && r.model[1] == R(1));
    }
}

// 14. Determinism: repeated solves produce identical results.
static void test_determinism() {
    LraProblem satp; satp.num_vars = 2;
    satp.constraints.push_back(mk(LraOp::le, {R(1), R(1)}, R(10)));
    satp.constraints.push_back(mk(LraOp::ge, {R(1), R(0)}, R(1)));
    LraResult a = solve_lra(satp, 100000);
    LraResult b = solve_lra(satp, 100000);
    assert(a.status == LraStatus::sat && b.status == LraStatus::sat);
    assert(a.model == b.model);

    LraProblem up; up.num_vars = 1;
    up.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
    up.constraints.push_back(mk(LraOp::le, {R(1)}, R(2)));
    LraResult c = solve_lra(up, 100000);
    LraResult d = solve_lra(up, 100000);
    assert(c.status == LraStatus::unsat && d.status == LraStatus::unsat);
    assert(c.certificate.branches.size() == d.certificate.branches.size());
    for (std::size_t i = 0; i < c.certificate.branches.size(); ++i) {
        assert(c.certificate.branches[i].signs == d.certificate.branches[i].signs);
        assert(c.certificate.branches[i].multipliers ==
               d.certificate.branches[i].multipliers);
    }
}

// 15. Unsupported constructs (disjunction / nonlinear) return unknown.
static void test_unsupported_unknown() {
    LraProblem satp = one(LraOp::le, {R(1)}, R(5));
    LraProblem unsatp; unsatp.num_vars = 1;
    unsatp.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
    unsatp.constraints.push_back(mk(LraOp::le, {R(1)}, R(2)));
    LraProblem flagged = satp;
    flagged.has_disjunction_or_nonlinear = true;
    expect_unknown(flagged, 1000);
    LraProblem flagged2 = unsatp;
    flagged2.has_disjunction_or_nonlinear = true;
    expect_unknown(flagged2, 1000); // genuinely UNSAT core still returns unknown
    assert(!check_lra_model(flagged, {R(1)}));
    LraCertificate empty;
    assert(!check_lra_certificate(flagged, empty, 1000));
    assert(!check_lra_certificate(flagged2, empty, 1000));
}

// 16. Malformed problem (coefficient width mismatch) returns unknown.
static void test_malformed_unknown() {
    {
        LraProblem p; p.num_vars = 2;
        p.constraints.push_back(mk(LraOp::le, {R(1)}, R(5))); // width 1, expected 2
        expect_unknown(p, 1000);
        assert(!check_lra_model(p, {R(1), R(2)}));
    }
    {
        LraProblem p; p.num_vars = 2;
        p.constraints.push_back(mk(LraOp::le, {R(1), R(0)}, R(5)));         // ok
        p.constraints.push_back(mk(LraOp::ge, {R(1), R(0), R(0)}, R(0))); // width 3 > 2
        expect_unknown(p, 1000);
        assert(!check_lra_model(p, {R(1), R(2)}));
    }
}

// 17. Budget exhaustion must be unknown, never a fabricated unsat/sat.
static void test_budget_exhaustion() {
    LraProblem p; p.num_vars = 1; // genuinely UNSAT
    p.constraints.push_back(mk(LraOp::ge, {R(1)}, R(3)));
    p.constraints.push_back(mk(LraOp::le, {R(1)}, R(2)));
    expect_unsat(p);
    expect_unknown(p, 0);
    expect_unknown(p, 1);

    LraProblem big; big.num_vars = 4; // larger SAT problem
    for (int i = 0; i < 4; ++i) {
        std::vector<Rational> c(4, R(0));
        c[i] = R(1);
        big.constraints.push_back(mk(LraOp::ge, c, R(0)));
        big.constraints.push_back(mk(LraOp::le, c, R(10)));
    }
    big.constraints.push_back(mk(LraOp::le, {R(1), R(1), R(1), R(1)}, R(20)));
    expect_sat(big);
    expect_unknown(big, 2);

    LraProblem bigu; bigu.num_vars = 2; // genuinely UNSAT multi-var problem
    bigu.constraints.push_back(mk(LraOp::le, {R(1), R(1)}, R(1)));
    bigu.constraints.push_back(mk(LraOp::ge, {R(1), R(0)}, R(3)));
    bigu.constraints.push_back(mk(LraOp::ge, {R(0), R(1)}, R(3)));
    expect_unsat(bigu);
    expect_unknown(bigu, 2); // exhausted budget never masquerades as unsat
}

// 18. Empty problem is SAT with a correctly sized model (including 0 vars).
static void test_empty_sat() {
    { LraProblem p; p.num_vars = 3;
      LraResult r = solve_lra(p, 1000);
      assert(r.status == LraStatus::sat && r.model.size() == 3);
      assert(check_lra_model(p, r.model)); }
    { LraProblem p; p.num_vars = 0;
      LraResult r = solve_lra(p, 1000);
      assert(r.status == LraStatus::sat && r.model.empty());
      assert(check_lra_model(p, r.model)); }
}

// 19. Two-variable problem exercising elimination back-substitution.
static void test_two_variable_backsubst() {
    {
        LraProblem p; p.num_vars = 2; // x+y<=10, x>=1, y>=2 -> SAT
        p.constraints.push_back(mk(LraOp::le, {R(1), R(1)}, R(10)));
        p.constraints.push_back(mk(LraOp::ge, {R(1), R(0)}, R(1)));
        p.constraints.push_back(mk(LraOp::ge, {R(0), R(1)}, R(2)));
        expect_sat(p);
    }
    {
        LraProblem q; q.num_vars = 2; // x+y<=1, x>=3, y>=3 -> UNSAT
        q.constraints.push_back(mk(LraOp::le, {R(1), R(1)}, R(1)));
        q.constraints.push_back(mk(LraOp::ge, {R(1), R(0)}, R(3)));
        q.constraints.push_back(mk(LraOp::ge, {R(0), R(1)}, R(3)));
        expect_unsat(q);
    }
    {
        LraProblem q; q.num_vars = 3; // x+y+z<=3, x,y,z>=2 -> UNSAT
        q.constraints.push_back(mk(LraOp::le, {R(1), R(1), R(1)}, R(3)));
        q.constraints.push_back(mk(LraOp::ge, {R(1), R(0), R(0)}, R(2)));
        q.constraints.push_back(mk(LraOp::ge, {R(0), R(1), R(0)}, R(2)));
        q.constraints.push_back(mk(LraOp::ge, {R(0), R(0), R(1)}, R(2)));
        expect_unsat(q);
    }
    {
        LraProblem p; p.num_vars = 3; // x+y+z<=100, x,y,z>=0 -> SAT
        p.constraints.push_back(mk(LraOp::le, {R(1), R(1), R(1)}, R(100)));
        p.constraints.push_back(mk(LraOp::ge, {R(1), R(0), R(0)}, R(0)));
        p.constraints.push_back(mk(LraOp::ge, {R(0), R(1), R(0)}, R(0)));
        p.constraints.push_back(mk(LraOp::ge, {R(0), R(0), R(1)}, R(0)));
        expect_sat(p);
    }
}

// 20. Constant-only contradiction / tautology (zero coefficients).
static void test_constant_rows() {
    { LraProblem p; p.num_vars = 1; // 0 <= -1, false -> UNSAT
      p.constraints.push_back(mk(LraOp::le, {R(0)}, R(-1)));
      expect_unsat(p); }
    { LraProblem p; p.num_vars = 1; // 0 <= 1, true -> SAT
      p.constraints.push_back(mk(LraOp::le, {R(0)}, R(1)));
      expect_sat(p); }
    { LraProblem p; p.num_vars = 1; // 0 < 0, false -> UNSAT (strict)
      p.constraints.push_back(mk(LraOp::lt, {R(0)}, R(0)));
      expect_unsat(p); }
    { LraProblem p; p.num_vars = 1; // 0 < 1, true -> SAT (strict)
      p.constraints.push_back(mk(LraOp::lt, {R(0)}, R(1)));
      expect_sat(p); }
    { LraProblem p; p.num_vars = 1; // 0 > 0, false -> UNSAT
      p.constraints.push_back(mk(LraOp::gt, {R(0)}, R(0)));
      expect_unsat(p); }
    { LraProblem p; p.num_vars = 1; // 0 >= 0, true -> SAT
      p.constraints.push_back(mk(LraOp::ge, {R(0)}, R(0)));
      expect_sat(p); }
}

int main() {
    test_sat_simple();
    test_all_operators_model_checker();
    test_operators_solve();
    test_strict_boundary();
    test_strict_sat_midpoint();
    test_rational_coefficients();
    test_unsat_certificate_tamper();
    test_certificate_collapses_but_not_contradiction();
    test_diseq_sat();
    test_diseq_partial_branch_sat();
    test_diseq_unsat_certificate_tamper();
    test_distinct();
    test_farkas_strict_propagation();
    test_determinism();
    test_unsupported_unknown();
    test_malformed_unknown();
    test_budget_exhaustion();
    test_empty_sat();
    test_two_variable_backsubst();
    test_constant_rows();
    std::printf("reals: all tests passed\n");
    return 0;
}
