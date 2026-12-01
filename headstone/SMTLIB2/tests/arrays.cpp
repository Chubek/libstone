// Standalone tests for include/smtlib2/arrays.hpp (QF_AX ground fragment).
// Build:
//   c++ -std=c++17 -O1 -I<.../include> tests/arrays.cpp -o arrays && ./arrays
#include "smtlib2/arrays.hpp"
#include <cassert>
#include <cstdio>
#include <string>

using namespace smtlib2;            // Integer (from arithmetic.hpp)
using namespace smtlib2::arrays;   // the QF_AX API

// A small deterministic builder that keeps the term DAG in topological order
// (children always have strictly smaller ids than their parent).
struct Builder {
    ArraysProblem p;
    int var(const std::string& n, ArraysSort s) {
        ArraysTerm t; t.kind = ArraysTermKind::variable; t.sort = s; t.name = n;
        p.terms.push_back(t);
        return static_cast<int>(p.terms.size()) - 1;
    }
    int store(int a, int i, int v) {
        ArraysTerm t; t.kind = ArraysTermKind::store; t.sort = ArraysSort::array;
        t.arg0 = a; t.arg1 = i; t.arg2 = v;
        p.terms.push_back(t);
        return static_cast<int>(p.terms.size()) - 1;
    }
    int select(int a, int i) {
        ArraysTerm t; t.kind = ArraysTermKind::select; t.sort = ArraysSort::element;
        t.arg0 = a; t.arg1 = i;
        p.terms.push_back(t);
        return static_cast<int>(p.terms.size()) - 1;
    }
    void eq(int x, int y) { p.assertions.push_back({x, y, true}); }
    void ne(int x, int y) { p.assertions.push_back({x, y, false}); }
};

static int passed = 0;
static void check(bool c, const char* what) {
    if (!c) { std::fprintf(stderr, "FAIL: %s\n", what); std::abort(); }
    ++passed;
}

// Verify a solver answer through the INDEPENDENT checkers as well.
static void verify(const ArraysProblem& p, const ArraysResult& r,
                   ArraysStatus expected, const char* what) {
    check(r.status == expected, what);
    if (r.status == ArraysStatus::sat) {
        check(check_arrays_model(p, r.model), "sat model accepted by checker");
    } else if (r.status == ArraysStatus::unsat) {
        check(check_arrays_certificate(p, r.certificate),
              "unsat certificate accepted by checker");
    }
}

// ---------------------------------------------------------------------------
// 1. McCarthy ROW1: select(store(a,i,v), i) == v
// ---------------------------------------------------------------------------
static void test_row1() {
    { // equality is a tautology -> sat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int s = b.store(A, i, v);
        int sel = b.select(s, i);
        b.eq(sel, v);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat, "ROW1 tautology sat");
    }
    { // diseq contradicts ROW1 -> unsat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int s = b.store(A, i, v);
        int sel = b.select(s, i);
        b.ne(sel, v);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "ROW1 contradiction unsat");
    }
}

// ---------------------------------------------------------------------------
// 2. McCarthy ROW2: i != j  =>  select(store(a,i,v),j) == select(a,j)
// ---------------------------------------------------------------------------
static void test_row2() {
    { // consistent consequence -> sat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int j = b.var("j", ArraysSort::element);
        int s = b.store(A, i, v);
        int ss = b.select(s, j);
        int sa = b.select(A, j);
        b.ne(i, j);
        b.eq(ss, sa);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat, "ROW2 consequence sat");
    }
    { // i!=j and select(store,j)!=select(a,j) -> unsat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int j = b.var("j", ArraysSort::element);
        int s = b.store(A, i, v);
        int ss = b.select(s, j);
        int sa = b.select(A, j);
        b.ne(i, j);
        b.ne(ss, sa);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "ROW2 contradiction unsat");
    }
}

// ---------------------------------------------------------------------------
// 3. Congruence of select / store
// ---------------------------------------------------------------------------
static void test_congruence() {
    { // A=B, i=j, but select(A,i)!=select(B,j) -> unsat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int B = b.var("B", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int j = b.var("j", ArraysSort::element);
        b.eq(A, B);
        b.eq(i, j);
        int sa = b.select(A, i);
        int sb = b.select(B, j);
        b.ne(sa, sb);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "select congruence unsat");
    }
    { // store congruence: A=B,i=j,v=w => store(...)=store(...) ; asserting ne -> unsat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int B = b.var("B", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int j = b.var("j", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int w = b.var("w", ArraysSort::element);
        b.eq(A, B); b.eq(i, j); b.eq(v, w);
        int s1 = b.store(A, i, v);
        int s2 = b.store(B, j, w);
        b.ne(s1, s2);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "store congruence unsat");
    }
    { // bitvector-like equality chain over elements: x=y, y=z, x!=z -> unsat
        Builder b;
        int x = b.var("x", ArraysSort::element);
        int y = b.var("y", ArraysSort::element);
        int z = b.var("z", ArraysSort::element);
        b.eq(x, y); b.eq(y, z); b.ne(x, z);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "element transitivity unsat");
    }
    { // x=y, x!=z -> sat (z free)
        Builder b;
        int x = b.var("x", ArraysSort::element);
        int y = b.var("y", ArraysSort::element);
        int z = b.var("z", ArraysSort::element);
        b.eq(x, y); b.ne(x, z);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat, "element diseq sat");
    }
}

// ---------------------------------------------------------------------------
// 4. Extensionality disequality
// ---------------------------------------------------------------------------
static void test_extensionality() {
    { // two distinct array variables may differ at a fresh witness -> sat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int B = b.var("B", ArraysSort::array);
        b.ne(A, B);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat, "A != B sat via witness");
    }
    { // A=B asserted but select(A,i)!=select(B,i) -> unsat (congruence)
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int B = b.var("B", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        b.eq(A, B);
        int sa = b.select(A, i);
        int sb = b.select(B, i);
        b.ne(sa, sb);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "A=B select diseq unsat");
    }
    { // A != B with select(A,k)=select(B,k): still sat (differ elsewhere)
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int B = b.var("B", ArraysSort::array);
        int k = b.var("k", ArraysSort::element);
        b.ne(A, B);
        int sa = b.select(A, k);
        int sb = b.select(B, k);
        b.eq(sa, sb);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat, "A!=B with equal select sat");
    }
    { // store(A,i,v)=store(B,i,v) AND A!=B: sat (difference only at i, erased)
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int B = b.var("B", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int sA = b.store(A, i, v);
        int sB = b.store(B, i, v);
        b.eq(sA, sB);
        b.ne(A, B);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat,
               "store equality + array diseq sat");
    }
}

// ---------------------------------------------------------------------------
// 5. Combined read-over-write chain (the "contradictory select/store chain")
// ---------------------------------------------------------------------------
static void test_chain() {
    // select(store(store(A,i,v), j, w), i) with i=j forces the value w,
    // but asserting it equals v (with v!=w) is unsat.
    Builder b;
    int A = b.var("A", ArraysSort::array);
    int i = b.var("i", ArraysSort::element);
    int j = b.var("j", ArraysSort::element);
    int v = b.var("v", ArraysSort::element);
    int w = b.var("w", ArraysSort::element);
    int s1 = b.store(A, i, v);
    int s2 = b.store(s1, j, w);
    int sel = b.select(s2, i);
    b.eq(i, j);
    b.ne(v, w);
    b.eq(sel, v); // but the outer store at j(=i) yields w -> contradiction
    verify(b.p, solve_arrays(b.p), ArraysStatus::unsat, "nested ROW chain unsat");
}

// ---------------------------------------------------------------------------
// 6. Independent model checker: reject tampered / empty models
// ---------------------------------------------------------------------------
static void test_model_rejection() {
    Builder b;
    int A = b.var("A", ArraysSort::array);
    int i = b.var("i", ArraysSort::element);
    int c = b.var("c", ArraysSort::element);
    int sa = b.select(A, i);
    b.eq(sa, c);
    ArraysResult r = solve_arrays(b.p);
    check(r.status == ArraysStatus::sat, "model base sat");
    check(check_arrays_model(b.p, r.model), "base model valid");

    // Empty model is rejected.
    ArraysModel empty;
    check(!check_arrays_model(b.p, empty), "empty model rejected");

    // Tamper an element value so select(A,i) != c.
    ArraysModel bad = r.model;
    for (auto& kv : bad.elements) kv.second = kv.second + Integer(1000);
    bad.default_value = bad.default_value + Integer(1000);
    check(!check_arrays_model(b.p, bad), "tampered element value rejected");

    // Tamper the array map at the index of i.
    ArraysModel bad2 = r.model;
    for (auto& kv : bad2.arrays) {
        Integer di = r.model.elements.at(i);
        kv.second.entries[di] = r.model.default_value + Integer(777);
    }
    check(!check_arrays_model(b.p, bad2), "tampered array map rejected");

    // A problem whose single assertion the borrowed model contradicts
    // (the model has select(A,i)==c, so asserting select!=c is unsatisfied).
    Builder other;
    int B = other.var("B", ArraysSort::array);
    int d = other.var("d", ArraysSort::element);
    int c2 = other.var("c2", ArraysSort::element);
    int sb = other.select(B, d);
    other.ne(sb, c2);
    check(!check_arrays_model(other.p, r.model),
          "model contradicted by a different problem's assertion is rejected");

    // A model missing an assignment for a referenced variable is rejected.
    Builder missing;
    int M = missing.var("M", ArraysSort::array);
    (void)M;
    int z1 = missing.var("z1", ArraysSort::element);
    int z2 = missing.var("z2", ArraysSort::element);
    int z3 = missing.var("z3", ArraysSort::element); // id 3, not in r.model
    (void)z1; (void)z2;
    missing.eq(z3, z3);
    check(!check_arrays_model(missing.p, r.model),
          "model missing a referenced variable is rejected");
}

// ---------------------------------------------------------------------------
// 7. Independent certificate checker: reject tampered / bogus certificates
// ---------------------------------------------------------------------------
static void test_certificate_rejection() {
    // This UNSAT refutation requires splitting on the ROW2 lemma, so its
    // certificate contains internal (lemma) nodes as well as leaves.
    Builder b;
    int A = b.var("A", ArraysSort::array);
    int i = b.var("i", ArraysSort::element);
    int v = b.var("v", ArraysSort::element);
    int j = b.var("j", ArraysSort::element);
    int s = b.store(A, i, v);
    int ss = b.select(s, j);
    int sa = b.select(A, j);
    b.ne(i, j);
    b.ne(ss, sa);
    ArraysResult r = solve_arrays(b.p);
    check(r.status == ArraysStatus::unsat, "certificate base unsat");
    check(check_arrays_certificate(b.p, r.certificate), "base certificate valid");
    check(!r.certificate.nodes.empty(), "certificate has nodes");
    bool has_internal = false, has_leaf = false;
    for (const auto& n : r.certificate.nodes) {
        if (n.leaf) has_leaf = true; else has_internal = true;
    }
    check(has_internal && has_leaf, "certificate has lemma and leaf nodes");

    // Empty certificate is rejected.
    ArraysCertificate empty;
    check(!check_arrays_certificate(b.p, empty), "empty certificate rejected");

    // Bad root.
    ArraysCertificate badroot = r.certificate;
    badroot.root = 999999;
    check(!check_arrays_certificate(b.p, badroot), "bad root rejected");

    // Forcibly turn every leaf into an invalid-violation leaf.
    ArraysCertificate badleaf = r.certificate;
    for (auto& n : badleaf.nodes)
        if (n.leaf) n.violated = -1;
    check(!check_arrays_certificate(b.p, badleaf), "invalid leaf violation rejected");

    // Corrupt an internal lemma index.
    ArraysCertificate badlemma = r.certificate;
    for (auto& n : badlemma.nodes)
        if (!n.leaf) n.lemma = 999999;
    check(!check_arrays_certificate(b.p, badlemma),
          "out-of-range lemma rejected");

    // Drop a child (mismatched child count).
    ArraysCertificate drop = r.certificate;
    for (auto& n : drop.nodes)
        if (!n.leaf && !n.children.empty()) n.children.pop_back();
    check(!check_arrays_certificate(b.p, drop),
          "missing child branch rejected");

    // A cycle (internal node as its own descendant) is rejected.
    ArraysCertificate cyc = r.certificate;
    for (auto& n : cyc.nodes)
        if (!n.leaf && !n.children.empty()) n.children[0] = cyc.root;
    check(!check_arrays_certificate(b.p, cyc), "cyclic certificate rejected");

    // A single-leaf refutation (pure ROW1 contradiction) is still valid.
    Builder b2;
    int B = b2.var("B", ArraysSort::array);
    int k = b2.var("k", ArraysSort::element);
    int w = b2.var("w", ArraysSort::element);
    int st = b2.store(B, k, w);
    int se = b2.select(st, k);
    b2.ne(se, w);
    ArraysResult r2 = solve_arrays(b2.p);
    check(r2.status == ArraysStatus::unsat, "single-leaf base unsat");
    check(check_arrays_certificate(b2.p, r2.certificate),
          "single-leaf certificate valid");

    // A valid-looking certificate for a problem that is actually SAT must be
    // rejected (the leaf cannot name a genuinely violated disequality).
    Builder sat;
    int X = sat.var("X", ArraysSort::array);
    int Y = sat.var("Y", ArraysSort::array);
    sat.ne(X, Y);
    ArraysResult sr = solve_arrays(sat.p);
    check(sr.status == ArraysStatus::sat, "sat problem for cert test");
    ArraysCertificate bogus;
    ArraysCertNode leaf; leaf.leaf = true; leaf.violated = 0;
    bogus.nodes.push_back(leaf); bogus.root = 0;
    check(!check_arrays_certificate(sat.p, bogus),
          "bogus certificate for sat problem rejected");
}

// ---------------------------------------------------------------------------
// 8. Unsupported / non-ground -> unknown (never sat/unsat)
// ---------------------------------------------------------------------------
static void test_unknown() {
    auto base = []() {
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int c = b.var("c", ArraysSort::element);
        int sa = b.select(A, i);
        b.eq(sa, c);
        return b.p;
    };
    { auto p = base(); p.has_quantifiers = true;
      check(solve_arrays(p).status == ArraysStatus::unknown, "quantifiers -> unknown"); }
    { auto p = base(); p.non_conjunctive = true;
      check(solve_arrays(p).status == ArraysStatus::unknown, "disjunction -> unknown"); }
    { auto p = base(); p.unsupported_combination = true;
      check(solve_arrays(p).status == ArraysStatus::unknown, "mixed theory -> unknown"); }
    { // a bound variable makes the property non-ground
        auto p = base();
        ArraysTerm bv; bv.kind = ArraysTermKind::bound_var;
        bv.sort = ArraysSort::element; bv.name = "x";
        p.terms.push_back(bv);
        check(solve_arrays(p).status == ArraysStatus::unknown, "bound var -> unknown"); }
    { // ill-sorted assertion (element term vs array term)
        auto p = base();
        p.assertions.push_back({0, 1, true}); // A(array) = i(element)
        check(solve_arrays(p).status == ArraysStatus::unknown, "ill-sorted merge -> unknown"); }
    { // assertion referencing a nonexistent term id
        auto p = base();
        p.assertions.push_back({999, 1, true});
        check(solve_arrays(p).status == ArraysStatus::unknown, "bad term id -> unknown"); }
    { // cyclic / forward reference (arg >= id)
        auto p = base();
        ArraysTerm t; t.kind = ArraysTermKind::select; t.sort = ArraysSort::element;
        t.arg0 = 0; t.arg1 = static_cast<int>(p.terms.size()) + 5; // future id
        p.terms.push_back(t);
        check(solve_arrays(p).status == ArraysStatus::unknown, "cyclic DAG -> unknown"); }
    { // checkers also refuse out-of-fragment problems
        auto p = base(); p.has_quantifiers = true;
        ArraysModel m; ArraysCertificate c;
        check(!check_arrays_model(p, m), "model checker refuses quantified");
        check(!check_arrays_certificate(p, c), "cert checker refuses quantified"); }
}

// ---------------------------------------------------------------------------
// 9. Budget exhaustion -> unknown, never unsat
// ---------------------------------------------------------------------------
static void test_budget() {
    Builder b;
    int A = b.var("A", ArraysSort::array);
    int i = b.var("i", ArraysSort::element);
    int v = b.var("v", ArraysSort::element);
    int s = b.store(A, i, v);
    int sel = b.select(s, i);
    b.ne(sel, v); // genuinely unsat, but a tiny budget must yield unknown
    ArraysResult r = solve_arrays(b.p, 1);
    check(r.status == ArraysStatus::unknown, "tiny budget -> unknown (not unsat)");
    check(r.certificate.nodes.empty(), "no certificate on unknown");
}

// ---------------------------------------------------------------------------
// 10. Determinism
// ---------------------------------------------------------------------------
static void test_determinism() {
    Builder b;
    int A = b.var("A", ArraysSort::array);
    int i = b.var("i", ArraysSort::element);
    int j = b.var("j", ArraysSort::element);
    int v = b.var("v", ArraysSort::element);
    int s = b.store(A, i, v);
    int ss = b.select(s, j);
    int sa = b.select(A, j);
    b.ne(i, j); b.ne(ss, sa);
    ArraysResult r1 = solve_arrays(b.p);
    ArraysResult r2 = solve_arrays(b.p);
    check(r1.status == r2.status, "deterministic status");
    if (r1.status == ArraysStatus::unsat)
        check(r1.certificate.nodes.size() == r2.certificate.nodes.size(),
              "deterministic certificate size");
}

// ---------------------------------------------------------------------------
// 11. Array equality of stores (functional equality via model)
// ---------------------------------------------------------------------------
static void test_store_equality() {
    { // store(A,i,v) == A asserted: consistent (A(i)==v), sat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int s = b.store(A, i, v);
        b.eq(s, A);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat, "store==A sat");
    }
    { // store(A,i,v) == A, plus select(A,i)!=v -> unsat
        Builder b;
        int A = b.var("A", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int s = b.store(A, i, v);
        int sa = b.select(A, i);
        b.eq(s, A);
        b.ne(sa, v);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat,
               "store==A with select(A,i)!=v unsat");
    }
}

// ---------------------------------------------------------------------------
// 12. Extensionality-witness completeness / soundness stress cases.
//     The extensionality witness is a FRESH index but may need to coincide with
//     an existing index (the classic `a != store(a,i,v)` trap), so the ROW2
//     lemma at the witness must be split to allow `i = witness`.
// ---------------------------------------------------------------------------
static void test_extensionality_witness_trap() {
    { // a != store(a,i,v) is SAT: they may differ at i.
        Builder b;
        int a = b.var("a", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int s = b.store(a, i, v);
        b.ne(a, s);
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat,
               "a != store(a,i,v) sat (witness may equal i)");
    }
    { // a != store(a,i,v) together with select(a,i)=v forces extensional
      // equality of a and store(a,i,v) -> UNSAT.
        Builder b;
        int a = b.var("a", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int s = b.store(a, i, v);
        int sa = b.select(a, i);
        b.ne(a, s);
        b.eq(sa, v);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat,
               "a != store(a,i,v) & select(a,i)=v unsat");
    }
    { // store(a,i,v)=store(b,i,w) with a=b and v!=w -> unsat (store congruence).
        Builder b;
        int a = b.var("a", ArraysSort::array);
        int bb = b.var("b", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int w = b.var("w", ArraysSort::element);
        int s1 = b.store(a, i, v);
        int s2 = b.store(bb, i, w);
        b.eq(a, bb); b.ne(v, w); b.eq(s1, s2);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat,
               "equal stores at equal index with unequal values unsat");
    }
    { // nested overwrite: select(store(store(a,i,v),i,w),i)=v with v!=w unsat.
        Builder b;
        int a = b.var("a", ArraysSort::array);
        int i = b.var("i", ArraysSort::element);
        int v = b.var("v", ArraysSort::element);
        int w = b.var("w", ArraysSort::element);
        int s1 = b.store(a, i, v);
        int s2 = b.store(s1, i, w);
        int sel = b.select(s2, i);
        b.ne(v, w); b.eq(sel, v);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat,
               "nested store overwrite unsat");
    }
    { // a!=b with several equal selects is still SAT (differ at a fresh witness).
        Builder b;
        int a = b.var("a", ArraysSort::array);
        int bb = b.var("b", ArraysSort::array);
        b.ne(a, bb);
        for (int k = 0; k < 4; ++k) {
            int idx = b.var("i" + std::to_string(k), ArraysSort::element);
            int sa = b.select(a, idx), sb = b.select(bb, idx);
            b.eq(sa, sb);
        }
        verify(b.p, solve_arrays(b.p), ArraysStatus::sat,
               "a!=b with several equal selects sat via fresh witness");
    }
    { // definite contradiction: a!=b and a=b -> unsat.
        Builder b;
        int a = b.var("a", ArraysSort::array);
        int bb = b.var("b", ArraysSort::array);
        b.ne(a, bb); b.eq(a, bb);
        verify(b.p, solve_arrays(b.p), ArraysStatus::unsat,
               "a!=b & a=b unsat");
    }
}

int main() {
    test_row1();
    test_row2();
    test_congruence();
    test_extensionality();
    test_chain();
    test_model_rejection();
    test_certificate_rejection();
    test_unknown();
    test_budget();
    test_determinism();
    test_store_equality();
    test_extensionality_witness_trap();
    std::printf("arrays: %d checks passed\n", passed);
    return 0;
}
