#pragma once
// reals.hpp -- exact linear Real arithmetic (QF_LRA conjunction fragment).
//
// @implstring
// DECIDED FRAGMENT. `solve_lra` decides satisfiability of a finite CONJUNCTION
// of linear Real constraints over Real variables with Rational coefficients.
// Each constraint has the shape `sum_i c_i * x_i  OP  rhs` with c_i, rhs exact
// rationals and OP in { <=, <, >=, >, =, != }. `=` is a pair of inequalities;
// `!=` (binary disequality) and the multi-argument `distinct` (lowered to
// pairwise `!=` by `add_distinct`) are supported by exhaustive, budgeted case
// splitting on the sign of each disequality. All arithmetic is exact, using the
// Integer/Rational value layer from arithmetic.hpp; no host floating point is
// used anywhere. The decision core is Fourier-Motzkin elimination with explicit
// strictness propagation (a positive combination of a strict `<0` row with any
// `<=0`/`<0` rows is strict). A SAT answer carries an exact Rational model that
// solve_lra re-validates with the independent `check_lra_model` before use; an
// UNSAT answer carries one Farkas combination per disequality-sign branch that
// solve_lra re-validates with the independent `check_lra_certificate` before
// use. If either self-check fails, the result is downgraded to `unknown`.
//
// RETURNS UNKNOWN (never a fabricated sat/unsat) for:
//   * `has_disjunction_or_nonlinear == true` (any disjunction, nonlinear term,
//     quantifier, or other unsupported construct in the original assertion);
//   * a malformed problem (a coefficient vector whose width != num_vars);
//   * more than 16 disequalities (2^16 sign branches);
//   * exhaustion of the explicit `max_work` budget (Fourier-Motzkin pair
//     combinations and branch setups are counted);
//   * or any internal model/certificate validation failure.
// An exhausted or incomplete search is NEVER reported as `unsat`; an unknown is
// distinct from an error. `LraStatus::unknown` carries a human `reason`.
//
// LIMITS. Conjunctions only; no Boolean structure, no integer variables, no
// strict/non-strict disjunction composition beyond disequality splitting, no
// nonlinear or multiplication-of-variables terms, and no DPLL(T)/theory-plugin
// wiring (standalone opt-in, no Session wiring, not added to smtlib2.hpp).
// Fourier-Motzkin is worst-case exponential in variables/constraints; the work
// budget is the only resource guard. The certificate checker independently
// reconstructs the normalized rows from the problem and verifies each claimed
// Farkas combination by exact arithmetic; it does not trust the solver's
// decision. No global mutable state; all free functions are `inline` (ODR-safe),
// all state is per-call and deterministic.
//
// Public API (standalone opt-in; all names are inside `namespace smtlib2::lra`,
// i.e. `smtlib2::lra::LraStatus`, `smtlib2::lra::solve_lra`, ...). There is NO
// Session / solver.hpp wiring; this is a standalone opt-in facility:
//   enum class LraStatus { sat, unsat, unknown };
//   enum class LraOp { le, lt, ge, gt, eq, ne };
//   struct LraConstraint { LraOp op; std::vector<Rational> coeff; Rational rhs; };
//   struct LraLin { std::vector<Rational> coeff; Rational constant; };
//   struct LraProblem { std::size_t num_vars; std::vector<LraConstraint> constraints;
//                       bool has_disjunction_or_nonlinear; };
//   struct LraFarkasCombination { std::vector<int> signs;
//                                 std::vector<Rational> multipliers; };
//   struct LraCertificate { std::vector<LraFarkasCombination> branches; };
//   struct LraResult { LraStatus status; std::vector<Rational> model;
//                      LraCertificate certificate; std::string reason; };
//   void add_distinct(LraProblem&, const std::vector<LraLin>&);
//   LraResult solve_lra(const LraProblem&, std::size_t max_work);
//   bool check_lra_model(const LraProblem&, const std::vector<Rational>& model);
//   bool check_lra_certificate(const LraProblem&, const LraCertificate&, std::size_t max_work);

#include "arithmetic.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Everything in this header lives in the dedicated `smtlib2::lra` namespace so
// the standalone QF_LRA facility cannot collide with the other theory fragments
// (QF_BV, QF_LIA, arrays, ...) that share the `smtlib2` namespace.
namespace smtlib2 {
namespace lra {

enum class LraStatus { sat, unsat, unknown };
enum class LraOp { le, lt, ge, gt, eq, ne };

// A single linear constraint: sum_i coeff[i] * x_i  OP  rhs.
struct LraConstraint {
    LraOp op = LraOp::le;
    std::vector<Rational> coeff; // width == LraProblem::num_vars
    Rational rhs;                // exact Rational constant
};

// An affine expression sum_i coeff[i] * x_i + constant (for `distinct`).
struct LraLin {
    std::vector<Rational> coeff;
    Rational constant;
};

// The whole problem is a conjunction of the listed constraints. Set
// has_disjunction_or_nonlinear=true if the source assertion contained a
// disjunction, nonlinear term, or anything outside the decided fragment; solve
// then returns `unknown` rather than pretending to decide it.
struct LraProblem {
    std::size_t num_vars = 0;
    std::vector<LraConstraint> constraints;
    bool has_disjunction_or_nonlinear = false;
};

// A Farkas combination refuting one disequality-sign branch. `signs` has one
// entry per disequality (0 => e<0, 1 => e>0, i.e. -e<0). `multipliers` is a
// nonnegative multiplier per normalized row of that branch: first the base
// (<= / <) rows in canonical order, then one strict row per disequality.
struct LraFarkasCombination {
    std::vector<int> signs;
    std::vector<Rational> multipliers;
};

struct LraCertificate {
    std::vector<LraFarkasCombination> branches; // one refutation per sign vector
};

struct LraResult {
    LraStatus status = LraStatus::unknown;
    std::vector<Rational> model;        // valid iff status == sat
    LraCertificate certificate;        // valid iff status == unsat
    std::string reason;                // populated for unknown
};

namespace lra_detail {

constexpr std::size_t kMaxDisequalities = 16;

inline Rational rat_int(long long v) { return Rational(Integer(static_cast<std::int64_t>(v))); }

inline int rat_sign(const Rational& r) noexcept {
    const Integer& n = r.numerator();
    if (n.is_zero()) return 0;
    return n.negative() ? -1 : 1;
}
inline bool rat_is_zero(const Rational& r) noexcept { return r.numerator().is_zero(); }

// Normalized row: a.x + b  ( <= 0 if !strict, < 0 if strict ).
struct NormRow {
    std::vector<Rational> a;
    Rational b;
    bool strict = false;
};
struct Normalized {
    std::vector<NormRow> base;  // <= / < rows (an `=` becomes two rows)
    std::vector<NormRow> diseq; // e != 0 rows (a.x + b != 0); `strict` unused
    bool ok = true;
};

// Pure, deterministic normalization of the problem. Both the solver and the
// independent certificate checker reconstruct rows from this function so their
// row indexing agrees; the checker still verifies the linear combination by its
// own arithmetic rather than trusting any solver output.
inline Normalized normalize_problem(const LraProblem& p) {
    Normalized out;
    for (const auto& c : p.constraints) {
        if (c.coeff.size() != p.num_vars) { out.ok = false; return out; }
        // L = coeff.x - rhs.  Negated row is -coeff.x + rhs.
        std::vector<Rational> a = c.coeff;
        std::vector<Rational> aneg;
        aneg.reserve(a.size());
        for (const auto& e : a) aneg.push_back(-e);
        Rational b = -c.rhs;     // constant term of L
        Rational bneg = c.rhs;   // constant term of -L
        switch (c.op) {
            case LraOp::le: out.base.push_back({a, b, false}); break;
            case LraOp::lt: out.base.push_back({a, b, true}); break;
            case LraOp::ge: out.base.push_back({aneg, bneg, false}); break; // -coeff.x + rhs <= 0
            case LraOp::gt: out.base.push_back({aneg, bneg, true}); break;
            case LraOp::eq:
                out.base.push_back({a, b, false});
                out.base.push_back({aneg, bneg, false});
                break;
            case LraOp::ne: out.diseq.push_back({a, b, false}); break;
        }
    }
    return out;
}

// Fourier-Motzkin elimination row carrying its Farkas-combination certificate
// (a nonnegative multiplier per branch-initial row).
struct ElimRow {
    std::vector<Rational> a;   // width == num_vars
    Rational b;
    bool strict = false;
    std::vector<Rational> cert;
};

struct Work {
    std::size_t limit = 0, used = 0;
    bool exhausted = false;
    bool tick() {
        if (used >= limit) { exhausted = true; return false; }
        ++used;
        return true;
    }
};

enum class BranchOutcome { sat, unsat, unknown };
struct BranchResult {
    BranchOutcome outcome = BranchOutcome::unknown;
    std::vector<std::vector<ElimRow>> snapshots; // S_0..S_{n-1} for back-substitution
    std::vector<Rational> cert;                  // Farkas multipliers on unsat
};

inline bool row_is_contradiction(const ElimRow& row, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i)
        if (!rat_is_zero(row.a[i])) return false;
    // a.x + b (<=0 or <0) with a==0 is infeasible iff:
    //   strict  : b >= 0   (constraint b < 0 is false)
    //   nonstrict: b > 0   (constraint b <= 0 is false)
    return row.strict ? (row.b >= rat_int(0)) : (row.b > rat_int(0));
}

inline BranchResult fm_decide(std::vector<ElimRow> rows, std::size_t n,
                              std::size_t cert_width, Work& work) {
    BranchResult r;
    const std::size_t N = cert_width;

    auto find_contradiction = [&](const std::vector<ElimRow>& cur) -> bool {
        for (const auto& row : cur) {
            if (row_is_contradiction(row, n)) {
                r.outcome = BranchOutcome::unsat;
                r.cert = row.cert;
                return true;
            }
        }
        return false;
    };

    if (find_contradiction(rows)) return r;

    r.snapshots.assign(n, {});
    for (std::size_t k = 0; k < n; ++k) {
        r.snapshots[k] = rows; // S_k, before eliminating x_k
        std::vector<ElimRow> pos, neg, zero;
        for (auto& row : rows) {
            int s = rat_sign(row.a[k]);
            if (s > 0) pos.push_back(row);
            else if (s < 0) neg.push_back(row);
            else zero.push_back(row);
        }
        std::vector<ElimRow> next;
        next.reserve(zero.size() + pos.size() * neg.size());
        for (auto& z : zero) next.push_back(std::move(z));

        // Combine each upper bound (a_k>0) with each lower bound (a_k<0) using
        // positive multipliers mU=|a_k^lower|, mL=a_k^upper, cancelling x_k.
        for (const auto& U : pos) {
            const Rational mL = U.a[k]; // > 0
            for (const auto& L : neg) {
                const Rational mU = -L.a[k]; // > 0
                if (!work.tick()) { r.outcome = BranchOutcome::unknown; return r; }
                ElimRow c;
                c.a.assign(n, rat_int(0));
                for (std::size_t i = 0; i < n; ++i)
                    c.a[i] = mU * U.a[i] + mL * L.a[i];
                c.b = mU * U.b + mL * L.b;
                c.strict = U.strict || L.strict;
                c.cert.assign(N, rat_int(0));
                for (std::size_t i = 0; i < N; ++i)
                    c.cert[i] = mU * U.cert[i] + mL * L.cert[i];
                next.push_back(std::move(c));
            }
        }
        if (find_contradiction(next)) return r;
        rows = std::move(next);
    }
    r.outcome = BranchOutcome::sat;
    return r;
}

// Back-substitution over the stored elimination snapshots. Returns an empty
// vector on any (should-not-happen) infeasibility, which the caller treats as
// a reason to downgrade to unknown rather than fabricate a model.
inline std::vector<Rational> build_model(const std::vector<std::vector<ElimRow>>& snaps,
                                         std::size_t n) {
    std::vector<Rational> model(n, rat_int(0));
    for (std::size_t kk = n; kk-- > 0;) {
        const std::size_t k = kk;
        bool has_lo = false, has_hi = false, lo_strict = false, hi_strict = false;
        Rational lo = rat_int(0), hi = rat_int(0);
        for (const auto& row : snaps[k]) {
            const Rational& ak = row.a[k];
            int s = rat_sign(ak);
            if (s == 0) continue;
            Rational rest = row.b;
            for (std::size_t i = k + 1; i < n; ++i)
                rest = rest + row.a[i] * model[i];
            const Rational V = -rest / ak; // bound value on x_k
            const bool strict = row.strict;
            if (s > 0) { // upper bound x_k <= V (or < V)
                if (!has_hi || V < hi) { hi = V; hi_strict = strict; has_hi = true; }
                else if (V == hi) hi_strict = hi_strict || strict;
            } else { // lower bound x_k >= V (or > V)
                if (!has_lo || V > lo) { lo = V; lo_strict = strict; has_lo = true; }
                else if (V == lo) lo_strict = lo_strict || strict;
            }
        }
        if (has_lo && has_hi) {
            if (lo < hi) model[k] = (lo + hi) / rat_int(2);
            else if (lo == hi && !lo_strict && !hi_strict) model[k] = lo;
            else return {};
        } else if (has_lo) {
            model[k] = lo + rat_int(1); // > every lower bound, no upper bounds
        } else if (has_hi) {
            model[k] = hi - rat_int(1); // < every upper bound, no lower bounds
        } else {
            model[k] = rat_int(0);
        }
    }
    return model;
}

} // namespace lra_detail

// Lower an SMT-LIB `distinct` of affine terms into pairwise `!=` constraints.
// (distinct t) is vacuously true; (distinct t1 t2) is t1 != t2.
inline void add_distinct(LraProblem& p, const std::vector<LraLin>& terms) {
    for (std::size_t i = 0; i < terms.size(); ++i)
        for (std::size_t j = i + 1; j < terms.size(); ++j) {
            LraConstraint c;
            c.op = LraOp::ne;
            c.coeff.resize(p.num_vars, lra_detail::rat_int(0));
            for (std::size_t t = 0; t < p.num_vars; ++t) {
                const Rational ai = t < terms[i].coeff.size() ? terms[i].coeff[t] : lra_detail::rat_int(0);
                const Rational aj = t < terms[j].coeff.size() ? terms[j].coeff[t] : lra_detail::rat_int(0);
                c.coeff[t] = ai - aj;
            }
            // (ti - tj) != 0  <=>  (ci-cj).x != (dj - di)
            c.rhs = terms[j].constant - terms[i].constant;
            p.constraints.push_back(std::move(c));
        }
}

// Independent model checker: re-evaluate every original constraint against a
// candidate Rational assignment. Does not consult any solver state.
inline bool check_lra_model(const LraProblem& p, const std::vector<Rational>& model) {
    if (p.has_disjunction_or_nonlinear) return false;
    if (model.size() != p.num_vars) return false;
    for (const auto& c : p.constraints) {
        if (c.coeff.size() != p.num_vars) return false;
        Rational lhs = lra_detail::rat_int(0);
        for (std::size_t i = 0; i < p.num_vars; ++i)
            lhs = lhs + c.coeff[i] * model[i];
        bool holds = false;
        switch (c.op) {
            case LraOp::le: holds = lhs <= c.rhs; break;
            case LraOp::lt: holds = lhs < c.rhs; break;
            case LraOp::ge: holds = lhs >= c.rhs; break;
            case LraOp::gt: holds = lhs > c.rhs; break;
            case LraOp::eq: holds = lhs == c.rhs; break;
            case LraOp::ne: holds = lhs != c.rhs; break;
        }
        if (!holds) return false;
    }
    return true;
}

// Independent UNSAT certificate checker. Reconstructs the normalized rows from
// the problem, enumerates every disequality-sign branch, and for each requires
// a matching Farkas combination whose nonnegative linear combination collapses
// to an infeasible constant inequality. Pure exact arithmetic; never runs the
// solver and never trusts its decision. `max_work` bounds branch enumeration.
inline bool check_lra_certificate(const LraProblem& p, const LraCertificate& cert,
                                  std::size_t max_work) {
    using namespace lra_detail;
    if (p.has_disjunction_or_nonlinear) return false;
    Normalized nm = normalize_problem(p);
    if (!nm.ok) return false;
    const std::size_t m = nm.diseq.size();
    if (m > kMaxDisequalities) return false;
    const std::size_t B = nm.base.size();
    const std::size_t N = B + m;
    const std::size_t total = std::size_t(1) << m;
    std::size_t work = 0;
    for (std::size_t mask = 0; mask < total; ++mask) {
        if (++work > max_work) return false;
        std::vector<int> signs(m);
        for (std::size_t j = 0; j < m; ++j) signs[j] = static_cast<int>((mask >> j) & 1);

        const LraFarkasCombination* ref = nullptr;
        for (const auto& br : cert.branches) {
            if (br.signs.size() != m) continue;
            bool same = true;
            for (std::size_t j = 0; j < m; ++j)
                if (br.signs[j] != signs[j]) { same = false; break; }
            if (same) { ref = &br; break; }
        }
        if (!ref) return false;
        if (ref->multipliers.size() != N) return false;
        for (const auto& mu : ref->multipliers)
            if (mu < rat_int(0)) return false;

        std::vector<Rational> A(p.num_vars, rat_int(0));
        Rational Bc = rat_int(0);
        bool combo_strict = false;
        for (std::size_t i = 0; i < B; ++i) {
            const Rational mu = ref->multipliers[i];
            if (rat_is_zero(mu)) continue;
            for (std::size_t t = 0; t < p.num_vars; ++t)
                A[t] = A[t] + mu * nm.base[i].a[t];
            Bc = Bc + mu * nm.base[i].b;
            if (nm.base[i].strict) combo_strict = true;
        }
        for (std::size_t j = 0; j < m; ++j) {
            const Rational mu = ref->multipliers[B + j];
            if (rat_is_zero(mu)) continue;
            const int s = signs[j];
            for (std::size_t t = 0; t < p.num_vars; ++t) {
                const Rational coeff = s == 0 ? nm.diseq[j].a[t] : -nm.diseq[j].a[t];
                A[t] = A[t] + mu * coeff;
            }
            const Rational bb = s == 0 ? nm.diseq[j].b : -nm.diseq[j].b;
            Bc = Bc + mu * bb;
            combo_strict = true; // disequality branch rows are strict
        }
        for (const auto& e : A)
            if (!rat_is_zero(e)) return false; // must collapse to a constant
        const bool bad = combo_strict ? (Bc >= rat_int(0)) : (Bc > rat_int(0));
        if (!bad) return false;
    }
    return true;
}

// Decide a QF_LRA conjunction with an explicit work budget. See @implstring.
inline LraResult solve_lra(const LraProblem& p, std::size_t max_work) {
    using namespace lra_detail;
    LraResult res;
    if (p.has_disjunction_or_nonlinear) {
        res.status = LraStatus::unknown;
        res.reason = "disjunction / nonlinear / unsupported construct";
        return res;
    }
    Normalized nm = normalize_problem(p);
    if (!nm.ok) {
        res.status = LraStatus::unknown;
        res.reason = "malformed problem (coefficient width mismatch)";
        return res;
    }
    const std::size_t m = nm.diseq.size();
    if (m > kMaxDisequalities) {
        res.status = LraStatus::unknown;
        res.reason = "too many disequalities";
        return res;
    }
    const std::size_t B = nm.base.size();
    const std::size_t N = B + m;
    const std::size_t total = std::size_t(1) << m;
    Work work;
    work.limit = max_work;
    LraCertificate cert;

    for (std::size_t mask = 0; mask < total; ++mask) {
        if (!work.tick()) {
            res.status = LraStatus::unknown;
            res.reason = "work budget exhausted (branch setup)";
            return res;
        }
        std::vector<int> signs(m);
        for (std::size_t j = 0; j < m; ++j) signs[j] = static_cast<int>((mask >> j) & 1);

        // Build branch-initial rows with unit certificates.
        std::vector<ElimRow> rows;
        rows.reserve(N);
        for (std::size_t i = 0; i < B; ++i) {
            ElimRow r;
            r.a = nm.base[i].a;
            r.b = nm.base[i].b;
            r.strict = nm.base[i].strict;
            r.cert.assign(N, rat_int(0));
            r.cert[i] = rat_int(1);
            rows.push_back(std::move(r));
        }
        for (std::size_t j = 0; j < m; ++j) {
            ElimRow r;
            r.a.resize(p.num_vars);
            for (std::size_t t = 0; t < p.num_vars; ++t)
                r.a[t] = signs[j] == 0 ? nm.diseq[j].a[t] : -nm.diseq[j].a[t];
            r.b = signs[j] == 0 ? nm.diseq[j].b : -nm.diseq[j].b;
            r.strict = true;
            r.cert.assign(N, rat_int(0));
            r.cert[B + j] = rat_int(1);
            rows.push_back(std::move(r));
        }

        BranchResult br = fm_decide(std::move(rows), p.num_vars, N, work);
        if (br.outcome == BranchOutcome::unknown) {
            res.status = LraStatus::unknown;
            res.reason = "work budget exhausted / incomplete elimination";
            return res;
        }
        if (br.outcome == BranchOutcome::sat) {
            std::vector<Rational> model = build_model(br.snapshots, p.num_vars);
            if (model.size() != p.num_vars || !check_lra_model(p, model)) {
                res.status = LraStatus::unknown;
                res.reason = "model construction/validation failed";
                return res;
            }
            res.status = LraStatus::sat;
            res.model = std::move(model);
            return res;
        }
        LraFarkasCombination fc;
        fc.signs = std::move(signs);
        fc.multipliers = std::move(br.cert);
        cert.branches.push_back(std::move(fc));
    }

    // Every disequality-sign branch was refuted; verify the whole certificate
    // independently before claiming UNSAT.
    if (!check_lra_certificate(p, cert, max_work)) {
        res.status = LraStatus::unknown;
        res.reason = "UNSAT certificate failed independent validation";
        return res;
    }
    res.status = LraStatus::unsat;
    res.certificate = std::move(cert);
    return res;
}

} // namespace lra
} // namespace smtlib2
