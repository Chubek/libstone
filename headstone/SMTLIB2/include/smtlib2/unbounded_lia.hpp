#pragma once
// @implstring Standalone, exact, UNBOUNDED quantifier-free linear INTEGER
// arithmetic (QF_LIA) over a CONJUNCTION of affine constraints. Decides
// satisfiability of `sum(a_i * x_i) + c  R  0` with R in {<=,<,>=,>,=}, for
// integer variables x_i and arbitrary-precision Integer coefficients, using
// no host floating point (exact Rational/Fourier-Motzkin + branch-and-bound).
// A completeness-preserving hyper-box [-B,B]^n (B a documented sufficient
// small-solution bound) makes the branch-and-bound search finite. SAT returns
// an integer model validated by the independent check_model(); UNSAT returns a
// Farkas/branch refutation tree validated by the independent
// check_certificate(). `unknown` is returned ONLY on explicit work/depth budget
// exhaustion (never a fabricated unsat). Boolean structure (or/ite/xor/=>
// negation of conjunctions), disequalities (distinct), nonlinear terms, reals
// and quantifiers are OUT of this fragment -- feed only pure conjunctions.
// Header-only C++17, ODR-safe (all free functions inline), per-instance state,
// deterministic. This is a QF_LIA solver, not a whole SMT solver; it does not
// compose with bit-vectors and does not claim SMT-LIB 2.6 conformance.
#include "arithmetic.hpp"
#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace smtlib2 {
namespace ulira {

enum class Status { sat, unsat, unknown };
enum class Rel { le, lt, ge, gt, eq }; // expr  R  0

struct Constraint {
    std::vector<Integer> coeff; // length = nvars
    Integer constant;
    Rel rel = Rel::ge;
};
struct Problem {
    std::size_t nvars = 0;
    std::vector<Constraint> constraints;
};
struct Model { std::vector<Integer> values; };

// A branch row: either x_var <= cut (upper) or x_var >= cut+1 (lower=true).
struct BranchRow { std::size_t var; Integer cut; bool lower; };
struct CertNode {
    bool leaf = false;
    // branch node:
    std::size_t var = 0;
    Integer cut = 0;
    int left = -1, right = -1;
    // leaf node:
    std::vector<Integer> farkas; // multipliers over [base rows + path rows]
};
struct Certificate {
    int root = -1;
    Integer box;                 // the sufficient bound B
    std::vector<CertNode> nodes;
};
struct Result {
    Status status = Status::unknown;
    Model model;
    Certificate certificate;
};

// Independent SAT model checker: verifies every original constraint holds
// for the claimed integer assignment. Does not trust the solver.
inline bool check_model(const Problem& p, const Model& m) {
    if (m.values.size() != p.nvars) return false;
    for (const auto& c : p.constraints) {
        Integer v = c.constant;
        const std::size_t k = std::min(c.coeff.size(), p.nvars);
        for (std::size_t j = 0; j < k; ++j)
            if (c.coeff[j] != Integer(0)) v += c.coeff[j] * m.values[j];
        bool ok = false;
        switch (c.rel) {
        case Rel::le: ok = v <= Integer(0); break;
        case Rel::lt: ok = v < Integer(0); break;
        case Rel::ge: ok = v >= Integer(0); break;
        case Rel::gt: ok = v > Integer(0); break;
        case Rel::eq: ok = v == Integer(0); break;
        }
        if (!ok) return false;
    }
    return true;
}

namespace detail {

struct Shape { std::vector<Integer> a; Integer c; }; // a.x + c >= 0

inline Shape neg_shape(const Shape& s) {
    Shape r = s;
    for (auto& x : r.a) x = -x;
    r.c = -r.c;
    return r;
}

// Normalize a constraint into >=0 shapes. eq splits into two.
inline void normalize(const Constraint& c, std::size_t n, std::vector<Shape>& out) {
    Shape s{c.coeff, c.constant};
    if (s.a.size() != n) s.a.resize(n, Integer(0));
    switch (c.rel) {
    case Rel::ge: out.push_back(s); break;
    case Rel::le: out.push_back(neg_shape(s)); break;
    case Rel::gt: { Shape t = s; t.c -= Integer(1); out.push_back(t); break; }       // >= 1
    case Rel::lt: { Shape t = neg_shape(s); t.c -= Integer(1); out.push_back(t); break; } // <= -1
    case Rel::eq: out.push_back(s); out.push_back(neg_shape(s)); break;
    }
}

inline Integer ipow(Integer base, std::size_t e) {
    Integer r(1);
    while (e) { if (e & 1) r = r * base; e >>= 1; if (e) base = base * base; }
    return r;
}

// Sufficient small-solution bound (Schrijver-style): any integer solution can
// be moved into [-B,B]^n. Generous super-polynomial factor keeps it sound.
inline Integer box_bound(const Problem& p) {
    Integer M(1);
    for (const auto& c : p.constraints) {
        for (const auto& a : c.coeff) { auto q = a.abs(); if (q > M) M = q; }
        auto q = c.constant.abs(); if (q > M) M = q;
    }
    const std::size_t n = p.nvars;
    Integer fact(1);
    for (std::size_t i = 2; i <= n + 2; ++i) fact = fact * Integer(static_cast<long long>(i));
    Integer M2 = M + Integer(2);
    return fact * ipow(M2, 2 * (n + 2));
}

// base rows = normalized constraints (in order) + 2*n box rows.
inline std::vector<Shape> base_shapes(const Problem& p, const Integer& B) {
    std::vector<Shape> base;
    for (const auto& c : p.constraints) normalize(c, p.nvars, base);
    for (std::size_t j = 0; j < p.nvars; ++j) {
        Shape lo, hi;
        lo.a.assign(p.nvars, Integer(0)); hi.a.assign(p.nvars, Integer(0));
        lo.a[j] = Integer(1); lo.c = B;      // x_j + B >= 0  => x_j >= -B
        hi.a[j] = Integer(-1); hi.c = B;     // -x_j + B >= 0 => x_j <= B
        base.push_back(std::move(lo));
        base.push_back(std::move(hi));
    }
    return base;
}

inline Shape branch_shape(const BranchRow& b, std::size_t n) {
    Shape s;
    s.a.assign(n, Integer(0));
    if (b.lower) { s.a[b.var] = Integer(1); s.c = -(b.cut + Integer(1)); }
    else { s.a[b.var] = Integer(-1); s.c = b.cut; }
    return s;
}

struct Row { // >=0 row with Farkas multipliers over the node's rows
    std::vector<Integer> a, c_mult;
    Integer c;
};

struct Fme {
    bool exhausted = false;
    bool feasible = false;                 // rationally feasible
    std::vector<Integer> farkas;          // if !feasible: multipliers over node rows
    std::vector<Rational> point;         // if feasible: rational point (length n)
};

// Exact rational Fourier-Motzkin elimination with Farkas tracking and
// back-substitution. All row coefficients stay integral; only the constructed
// point uses Rational. `work` is charged per combination and per row.
inline Fme fme(const std::vector<Shape>& shapes, std::size_t n,
               std::size_t& work, std::size_t row_cap) {
    Fme out;
    const std::size_t K = shapes.size();
    std::vector<Row> cur;
    cur.reserve(K);
    for (std::size_t i = 0; i < K; ++i) {
        Row r; r.a = shapes[i].a; r.c = shapes[i].c;
        r.c_mult.assign(K, Integer(0)); r.c_mult[i] = Integer(1);
        cur.push_back(std::move(r));
    }
    std::vector<std::vector<Row>> steps(n);
    for (std::size_t j = 0; j < n; ++j) {
        if (cur.size() > row_cap) { out.exhausted = true; return out; }
        steps[j] = cur;
        std::vector<Row> nxt;
        std::vector<const Row*> lower, upper;
        for (const auto& r : cur) {
            if (r.a[j] > Integer(0)) lower.push_back(&r);
            else if (r.a[j] < Integer(0)) upper.push_back(&r);
            else nxt.push_back(r);
        }
        for (const Row* L : lower) {
            for (const Row* U : upper) {
                if (work == 0 || nxt.size() > row_cap) { out.exhausted = true; return out; }
                --work;
                const Integer m1 = -U->a[j]; // > 0
                const Integer m2 = L->a[j];  // > 0
                Row nr;
                nr.a.assign(n, Integer(0));
                nr.c_mult.assign(K, Integer(0));
                for (std::size_t k = 0; k < n; ++k) nr.a[k] = m1 * L->a[k] + m2 * U->a[k];
                nr.c = m1 * L->c + m2 * U->c;
                for (std::size_t k = 0; k < K; ++k) nr.c_mult[k] = m1 * L->c_mult[k] + m2 * U->c_mult[k];
                nxt.push_back(std::move(nr));
            }
        }
        cur = std::move(nxt);
    }
    // Ground rows: a == 0. Infeasible iff some c < 0.
    for (const auto& r : cur)
        if (r.c < Integer(0)) { out.feasible = false; out.farkas = r.c_mult; return out; }
    out.feasible = true;
    // Back-substitution (reverse elimination order), picking each lower bound.
    out.point.assign(n, Rational());
    for (std::size_t jj = n; jj-- > 0;) {
        bool haveL = false, haveU = false;
        Rational L, U;
        for (const auto& r : steps[jj]) {
            const Integer aj = r.a[jj];
            if (aj == Integer(0)) continue;
            Rational S = Rational(r.c);
            for (std::size_t k = jj + 1; k < n; ++k)
                if (r.a[k] != Integer(0)) S = S + Rational(r.a[k]) * out.point[k];
            Rational val = (-S) / Rational(aj);
            if (aj > Integer(0)) { if (!haveL || val > L) L = val; haveL = true; }
            else { if (!haveU || val < U) U = val; haveU = true; }
        }
        if (haveL) out.point[jj] = L;
        else if (haveU) out.point[jj] = U;
        else out.point[jj] = Rational();
    }
    return out;
}

struct Rec { Status st = Status::unknown; Model model; int idx = -1; };

// Build the node's rows = base ++ path (with unit Farkas multipliers) and run.
inline Rec solve_rec(const Problem& p, const std::vector<Shape>& base,
                     std::vector<BranchRow>& path, std::size_t& work,
                     std::size_t row_cap, std::size_t depth, std::size_t max_depth,
                     Certificate& cert) {
    Rec r;
    if (depth > max_depth) { return r; } // unknown (structural budget)
    std::vector<Shape> shapes = base;
    for (const auto& b : path) shapes.push_back(branch_shape(b, p.nvars));
    Fme f = fme(shapes, p.nvars, work, row_cap);
    if (f.exhausted) return r; // unknown
    if (!f.feasible) {
        CertNode leaf; leaf.leaf = true; leaf.farkas = std::move(f.farkas);
        r.idx = static_cast<int>(cert.nodes.size());
        cert.nodes.push_back(std::move(leaf));
        r.st = Status::unsat;
        return r;
    }
    // Feasible: is the constructed rational point integral?
    bool all_int = true;
    std::vector<Integer> model(p.nvars);
    for (std::size_t j = 0; j < p.nvars; ++j) {
        if (!f.point[j].is_integer()) { all_int = false; break; }
        model[j] = f.point[j].floor();
    }
    if (all_int) {
        Model m{std::move(model)};
        // Independent model validation before claiming sat.
        if (check_model(p, m)) { r.st = Status::sat; r.model = std::move(m); }
        return r; // if validation fails: unknown (never fabricate)
    }
    // Branch on the first fractional variable; split is exhaustive over Z.
    std::size_t bj = 0; Integer cut;
    for (std::size_t j = 0; j < p.nvars; ++j)
        if (!f.point[j].is_integer()) { bj = j; cut = f.point[j].floor(); break; }
    if (work == 0) return r;
    --work;
    path.push_back(BranchRow{bj, cut, false}); // left: x <= cut
    Rec L = solve_rec(p, base, path, work, row_cap, depth + 1, max_depth, cert);
    path.pop_back();
    if (L.st == Status::sat) return L;
    path.push_back(BranchRow{bj, cut, true}); // right: x >= cut+1
    Rec R = solve_rec(p, base, path, work, row_cap, depth + 1, max_depth, cert);
    path.pop_back();
    if (R.st == Status::sat) return R;
    if (L.st == Status::unsat && R.st == Status::unsat) {
        CertNode br; br.leaf = false; br.var = bj; br.cut = cut;
        br.left = L.idx; br.right = R.idx;
        r.idx = static_cast<int>(cert.nodes.size());
        cert.nodes.push_back(std::move(br));
        r.st = Status::unsat;
        return r;
    }
    return r; // unknown (budget/incompleteness)
}

// Independent walk of the refutation tree: rebuild rows = base ++ path, verify
// each leaf's Farkas combination cancels every variable and yields 0 >= d (d>0).
inline bool cert_walk(const Certificate& cert, const std::vector<Shape>& base,
                      std::size_t n, int node, std::vector<Shape>& path,
                      std::size_t depth) {
    if (node < 0 || static_cast<std::size_t>(node) >= cert.nodes.size()) return false;
    if (depth > cert.nodes.size()) return false; // cycle guard
    const CertNode& nd = cert.nodes[node];
    if (nd.leaf) {
        std::vector<Shape> rows = base;
        rows.insert(rows.end(), path.begin(), path.end());
        const std::size_t K = rows.size();
        if (nd.farkas.size() != K) return false;
        std::vector<Integer> sumA(n, Integer(0));
        Integer sumC(0);
        for (std::size_t i = 0; i < K; ++i) {
            if (nd.farkas[i] < Integer(0)) return false;
            for (std::size_t j = 0; j < n; ++j)
                if (rows[i].a[j] != Integer(0)) sumA[j] += nd.farkas[i] * rows[i].a[j];
            sumC += nd.farkas[i] * rows[i].c;
        }
        for (std::size_t j = 0; j < n; ++j) if (sumA[j] != Integer(0)) return false;
        if (sumC >= Integer(0)) return false; // want 0 >= -sumC > 0 (a contradiction)
        return true;
    }
    if (nd.var >= n || nd.left < 0 || nd.right < 0) return false;
    Shape up; up.a.assign(n, Integer(0)); up.a[nd.var] = Integer(-1); up.c = nd.cut;
    Shape lo; lo.a.assign(n, Integer(0)); lo.a[nd.var] = Integer(1);
    lo.c = -(nd.cut + Integer(1));
    path.push_back(up);
    const bool okL = cert_walk(cert, base, n, nd.left, path, depth + 1);
    path.pop_back();
    if (!okL) return false;
    path.push_back(lo);
    const bool okR = cert_walk(cert, base, n, nd.right, path, depth + 1);
    path.pop_back();
    return okR;
}

} // namespace detail

// Independent UNSAT certificate checker. Verifies B matches the documented
// sufficient bound, then checks every leaf of the exhaustive refutation tree.
inline bool check_certificate(const Problem& p, const Certificate& cert) {
    if (cert.root < 0 || static_cast<std::size_t>(cert.root) >= cert.nodes.size()) return false;
    if (!(cert.box == detail::box_bound(p))) return false; // reject a tampered / too-small box
    std::vector<detail::Shape> base = detail::base_shapes(p, cert.box);
    std::vector<detail::Shape> path;
    return detail::cert_walk(cert, base, p.nvars, cert.root, path, 0);
}

// Main entry point. Returns sat(+model), unsat(+certificate) or unknown.
inline Result solve(const Problem& p, std::size_t max_work = 2000000,
                    std::size_t row_cap = 20000, std::size_t max_depth = 4096) {
    Result res;
    for (const auto& c : p.constraints)
        if (c.coeff.size() > p.nvars) return res; // ill-formed -> unknown
    const Integer B = detail::box_bound(p);
    std::vector<detail::Shape> base = detail::base_shapes(p, B);
    Certificate cert; cert.box = B;
    std::vector<BranchRow> path;
    std::size_t work = max_work;
    detail::Rec rr = detail::solve_rec(p, base, path, work, row_cap, 0, max_depth, cert);
    if (rr.st == Status::sat) {
        res.status = Status::sat; res.model = std::move(rr.model); return res;
    }
    if (rr.st == Status::unsat) {
        cert.root = rr.idx;
        if (check_certificate(p, cert)) {
            res.status = Status::unsat; res.certificate = std::move(cert); return res;
        }
    }
    return res; // unknown: never fabricate unsat
}

} // namespace ulira
} // namespace smtlib2

