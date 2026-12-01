// Standalone tests for smtlib2/datatypes.hpp (datatype theory decision proc).
// Includes only datatypes.hpp (-> arithmetic.hpp) and the C++17 stdlib.
// No Session / smtlib2.hpp wiring.
#include "smtlib2/datatypes.hpp"
#include <cassert>
#include <cstdio>

using namespace smtlib2::datatypes;

static void expect_sat(DatatypesProblem& p, const char* what) {
    DatatypesResult r = solve_datatypes(p);
    if (r.status != DatatypesStatus::sat)
        std::printf("FAIL expect_sat (%s): status %d\n", what, (int)r.status);
    assert(r.status == DatatypesStatus::sat);
    assert(check_datatypes_model(p, r.model));
}
static DatatypesResult expect_unsat(DatatypesProblem& p, const char* what) {
    DatatypesResult r = solve_datatypes(p);
    if (r.status != DatatypesStatus::unsat)
        std::printf("FAIL expect_unsat (%s): status %d\n", what, (int)r.status);
    assert(r.status == DatatypesStatus::unsat);
    assert(check_datatypes_certificate(p, r.certificate));
    return r;
}
static void expect_unknown(DatatypesProblem& p, const char* what) {
    DatatypesResult r = solve_datatypes(p);
    if (r.status != DatatypesStatus::unknown)
        std::printf("FAIL expect_unknown (%s): status %d\n", what, (int)r.status);
    assert(r.status == DatatypesStatus::unknown);
    assert(r.model.node_values.empty());
    assert(r.certificate.core.empty());
}

// Color = red | green ; List = nil | cons(head:Color, tail:List) (recursive).
// Datatypes declared up front, so this fixture also demonstrates the
// declare-then-reference pattern that permits mutual recursion.
struct ListFixture {
    DatatypesProblem p;
    int col, lst, red, green, nil, cons, head, tail;
    ListFixture() {
        col = p.env.add_datatype("Color");
        lst = p.env.add_datatype("List");
        red = p.env.add_ctor("red", col, {});
        green = p.env.add_ctor("green", col, {});
        nil = p.env.add_ctor("nil", lst, {});
        cons = p.env.add_ctor("cons", lst, {{"head", col}, {"tail", lst}});
        head = p.env.ctors[cons].sel_ids[0];
        tail = p.env.ctors[cons].sel_ids[1];
    }
    int Red() { return p.ctor(red, {}); }
    int Green() { return p.ctor(green, {}); }
    int Nil() { return p.ctor(nil, {}); }
    int Cons(int h, int t) { return p.ctor(cons, {h, t}); }
    int Head(int x) { return p.sel(head, x); }
    int Tail(int x) { return p.sel(tail, x); }
    int CVar() { return p.var(col); }
    int LVar() { return p.var(lst); }
};

// Mutually recursive: A = nullA | mkA(b:B) ; B = nullB | mkB(a:A).
struct MutualFixture {
    DatatypesProblem p;
    int A, B, nullA, mkA, nullB, mkB, selB, selA;
    MutualFixture() {
        A = p.env.add_datatype("A");
        B = p.env.add_datatype("B");
        nullA = p.env.add_ctor("nullA", A, {});
        mkA = p.env.add_ctor("mkA", A, {{"sb", B}});
        nullB = p.env.add_ctor("nullB", B, {});
        mkB = p.env.add_ctor("mkB", B, {{"sa", A}});
        selB = p.env.ctors[mkA].sel_ids[0];
        selA = p.env.ctors[mkB].sel_ids[0];
    }
};

static void test_simple_sat_and_diseq() {
    ListFixture f;
    int x = f.CVar(), y = f.CVar();
    f.p.assert_eq(x, y);
    expect_sat(f.p, "eq of two Color vars");

    ListFixture g;
    int r = g.Red(), gr = g.Green();
    g.p.assert_neq(r, gr);                 // red != green, always true
    expect_sat(g.p, "distinct ctors disequal");

    ListFixture h;
    int a = h.CVar(), b = h.CVar();
    h.p.assert_neq(a, b);                  // two free vars can be different
    expect_sat(h.p, "two free Color vars disequal");
}

static void test_constructor_disjointness() {
    ListFixture f;
    int r = f.Red(), gr = f.Green();
    f.p.assert_eq(r, gr);                 // red = green is impossible
    expect_unsat(f.p, "red = green disjointness");

    ListFixture g;                        // disjointness via tester/structure
    int x = g.LVar(), nl = g.Nil();
    g.p.assert_eq(x, nl);
    g.p.assert_is_true(x, g.cons);        // x = nil but is-cons(x)
    expect_unsat(g.p, "x=nil and is-cons(x)");
}

static void test_injectivity() {
    // cons(a,b) = cons(c,d)  =>  a = c ; with a != c asserted -> unsat.
    ListFixture f;
    int a = f.CVar(), c = f.CVar(), b = f.LVar(), d = f.LVar();
    int c1 = f.Cons(a, b), c2 = f.Cons(c, d);
    f.p.assert_eq(c1, c2);
    f.p.assert_neq(a, c);
    expect_unsat(f.p, "injectivity + disequality");

    // Consistency (sat) when injectivity has no conflicting disequality.
    ListFixture g;
    int a2 = g.CVar(), c2v = g.CVar(), b2 = g.LVar(), d2 = g.LVar();
    int e1 = g.Cons(a2, b2), e2 = g.Cons(c2v, d2);
    g.p.assert_eq(e1, e2);
    expect_sat(g.p, "injectivity alone");
}

static void test_congruence() {
    // a = b  =>  cons(a,t) = cons(b,t); asserting them disequal is unsat.
    ListFixture f;
    int a = f.CVar(), b = f.CVar(), t = f.LVar();
    int c1 = f.Cons(a, t), c2 = f.Cons(b, t);
    f.p.assert_eq(a, b);
    f.p.assert_neq(c1, c2);
    expect_unsat(f.p, "congruence + disequality");
}

static void test_selector() {
    // x = cons(red, nil); head(x) = red  -> sat, selector reduces to red.
    ListFixture f;
    int x = f.LVar(), red = f.Red(), nl = f.Nil();
    int capp = f.Cons(red, nl);
    f.p.assert_eq(x, capp);
    int hx = f.Head(x);
    f.p.assert_eq(hx, red);
    expect_sat(f.p, "selector reduction sat");

    // Same but head(x) = green -> red = green -> disjointness -> unsat.
    ListFixture g;
    int x2 = g.LVar(), red2 = g.Red(), nl2 = g.Nil(), gr2 = g.Green();
    int capp2 = g.Cons(red2, nl2);
    g.p.assert_eq(x2, capp2);
    int hx2 = g.Head(x2);
    g.p.assert_eq(hx2, gr2);
    expect_unsat(g.p, "selector reduction unsat");

    // Nested selectors: head(x)=red, tail(x)=nil, x=cons(red,nil).
    ListFixture h;
    int x3 = h.LVar(), r3 = h.Red(), n3 = h.Nil();
    int capp3 = h.Cons(r3, n3);
    h.p.assert_eq(x3, capp3);
    h.p.assert_eq(h.Head(x3), r3);
    h.p.assert_eq(h.Tail(x3), n3);
    expect_sat(h.p, "head and tail selectors");
}

static void test_testers() {
    // is-cons(x) and is-nil(x) both true -> unsat (tester conflict).
    ListFixture f;
    int x = f.LVar();
    f.p.assert_is_true(x, f.cons);
    f.p.assert_is_true(x, f.nil);
    expect_unsat(f.p, "two positive testers conflict");

    // is-cons(x) alone -> sat.
    ListFixture g;
    int x2 = g.LVar();
    g.p.assert_is_true(x2, g.cons);
    expect_sat(g.p, "single positive tester");

    // !is-red(y) and !is-green(y) -> no constructor left -> unsat.
    ListFixture h;
    int y = h.CVar();
    h.p.assert_is_false(y, h.red);
    h.p.assert_is_false(y, h.green);
    expect_unsat(h.p, "all constructors forbidden");

    // !is-nil(x) and x = nil -> unsat (required ctor forbidden).
    ListFixture i;
    int x4 = i.LVar(), nl = i.Nil();
    i.p.assert_eq(x4, nl);
    i.p.assert_is_false(x4, i.nil);
    expect_unsat(i.p, "is-nil false but x=nil");

    // !is-nil(x) alone -> sat (x can be a cons).
    ListFixture j;
    int x5 = j.LVar();
    j.p.assert_is_false(x5, j.nil);
    expect_sat(j.p, "negative tester alone");
}

static void test_occurs_check_cycle() {
    // x = cons(red, x) forces an infinite term -> UNSAT (acyclicity).
    ListFixture f;
    int x = f.LVar(), red = f.Red();
    int capp = f.Cons(red, x);
    f.p.assert_eq(x, capp);
    DatatypesResult r = expect_unsat(f.p, "occurs-check self-loop cycle");
    assert(r.certificate.kind == DtConflictKind::cycle);
    assert(!r.certificate.cycle_edges.empty());

    // A two-step cycle: x = cons(red, y), y = cons(green, x) (both Lists).
    ListFixture g;
    int x2 = g.LVar(), y2 = g.LVar(), r2 = g.Red(), gr2 = g.Green();
    int cx = g.Cons(r2, y2);
    int cy = g.Cons(gr2, x2);
    g.p.assert_eq(x2, cx);
    g.p.assert_eq(y2, cy);
    DatatypesResult rg = expect_unsat(g.p, "occurs-check 2-cycle");
    assert(rg.certificate.kind == DtConflictKind::cycle);
    assert(rg.certificate.cycle_edges.size() >= 2);

    // Cycle exposed by an equality merge: x = cons(red, t), t = x.
    ListFixture h;
    int x3 = h.LVar(), t3 = h.LVar(), r3 = h.Red();
    int c3 = h.Cons(r3, t3);
    h.p.assert_eq(x3, c3);
    h.p.assert_eq(t3, x3);
    DatatypesResult rh = expect_unsat(h.p, "occurs-check cycle via eq merge");
    assert(rh.certificate.kind == DtConflictKind::cycle);

    // Mutually recursive sorts forming a cycle: a = mkA(b), b = mkB(a).
    MutualFixture m;
    int a = m.p.var(m.A), b = m.p.var(m.B);
    int mA = m.p.ctor(m.mkA, {b});
    int mB = m.p.ctor(m.mkB, {a});
    m.p.assert_eq(a, mA);
    m.p.assert_eq(b, mB);
    DatatypesResult rm = expect_unsat(m.p, "occurs-check mutual-recursion cycle");
    assert(rm.certificate.kind == DtConflictKind::cycle);

    // A recursive structure WITH a base case is satisfiable (no cycle):
    // x = cons(red, nil) must not be misreported as a cycle.
    ListFixture base;
    int bx = base.LVar(), br = base.Red(), bn = base.Nil();
    int bc = base.Cons(br, bn);
    base.p.assert_eq(bx, bc);
    expect_sat(base.p, "finite recursive term with base case is sat");
}

static void test_unsupported_unknown() {
    // Selector applied to the wrong constructor: head(nil).
    ListFixture f;
    int x = f.LVar(), nl = f.Nil(), red = f.Red();
    f.p.assert_eq(x, nl);
    int hx = f.Head(x);
    f.p.assert_eq(hx, red);
    expect_unknown(f.p, "selector on wrong constructor");

    // Unground selector: head(x) with x an unconstrained variable.
    ListFixture g;
    int x2 = g.LVar(), red2 = g.Red();
    int hx2 = g.Head(x2);
    g.p.assert_eq(hx2, red2);
    expect_unknown(g.p, "unground selector");

    // Pigeonhole over a finite sort: 3 pairwise-disequal Color vars but only
    // 2 finite Color values -> conservative unknown (never a fabricated sat).
    ListFixture h;
    int a = h.CVar(), b = h.CVar(), c = h.CVar();
    h.p.assert_neq(a, b);
    h.p.assert_neq(b, c);
    h.p.assert_neq(a, c);
    expect_unknown(h.p, "tight finite-domain cardinality");
}

static void test_mutual_recursion() {
    // x = mkA(mkB(nullA)), a finite term using mutually recursive sorts.
    MutualFixture f;
    int nullA = f.p.ctor(f.nullA, {});
    int mkB = f.p.ctor(f.mkB, {nullA});
    int mkA = f.p.ctor(f.mkA, {mkB});
    int x = f.p.var(f.A);
    f.p.assert_eq(x, mkA);
    // selector across the mutual recursion: sb(x) = mkB(nullA).
    int sb = f.p.sel(f.selB, x);
    f.p.assert_eq(sb, mkB);
    expect_sat(f.p, "mutual recursion sat + selector");

    // Disjointness in a mutually recursive sort: nullA = mkA(...) -> unsat.
    MutualFixture g;
    int nA = g.p.ctor(g.nullA, {});
    int mB = g.p.ctor(g.mkB, {nA});
    int mA = g.p.ctor(g.mkA, {mB});
    g.p.assert_eq(nA, mA);
    expect_unsat(g.p, "mutual recursion disjointness");

    // Injectivity across mutual recursion: mkA(b1)=mkA(b2), b1 != b2 -> unsat.
    MutualFixture h;
    int b1 = h.p.var(h.B), b2 = h.p.var(h.B);
    int k1 = h.p.ctor(h.mkA, {b1});
    int k2 = h.p.ctor(h.mkA, {b2});
    h.p.assert_eq(k1, k2);
    h.p.assert_neq(b1, b2);
    expect_unsat(h.p, "mutual recursion injectivity");
}

static void test_model_rejection() {
    ListFixture f;
    int x = f.CVar();
    f.p.assert_is_true(x, f.red);         // is-red(x)

    // A model with the wrong constructor for x must be rejected.
    DatatypesModel bad;
    bad.node_values.assign(f.p.terms.size(), DtValue{});
    DtValue green; green.ctor = f.green;
    bad.node_values[x] = green;
    assert(!check_datatypes_model(f.p, bad));

    // A model with an ill-formed value (wrong arity) must be rejected.
    DatatypesModel bad2;
    bad2.node_values.assign(f.p.terms.size(), DtValue{});
    DtValue malformed; malformed.ctor = f.red; malformed.args.push_back(DtValue{});
    bad2.node_values[x] = malformed;       // red is nullary
    assert(!check_datatypes_model(f.p, bad2));

    // A structurally inconsistent constructor node must be rejected.
    ListFixture g;
    int a = g.CVar(), t = g.LVar();
    int capp = g.Cons(a, t);
    DatatypesModel bad3;
    bad3.node_values.assign(g.p.terms.size(), DtValue{});
    DtValue rv; rv.ctor = g.red;
    DtValue nv; nv.ctor = g.nil;
    DtValue cv; cv.ctor = g.cons; cv.args.push_back(rv); cv.args.push_back(nv);
    bad3.node_values[a] = rv;
    bad3.node_values[t] = nv;
    bad3.node_values[capp] = rv;          // capp's value != cons(red,nil)
    assert(!check_datatypes_model(g.p, bad3));

    // Wrong-sized model must be rejected.
    DatatypesModel bad4;
    bad4.node_values.assign(f.p.terms.size() + 1, DtValue{});
    assert(!check_datatypes_model(f.p, bad4));
}

static void test_no_false_unsat() {
    // Two cons applications can be distinct -> sat (must not be called unsat).
    ListFixture f;
    int a = f.CVar(), c = f.CVar(), b = f.LVar(), d = f.LVar();
    int c1 = f.Cons(a, b), c2 = f.Cons(c, d);
    f.p.assert_neq(c1, c2);
    expect_sat(f.p, "disequal constructor applications are satisfiable");
}

static void test_certificate_rejection() {
    // Obtain a genuine unsat certificate then corrupt it in several ways.
    ListFixture f;
    int r = f.Red(), gr = f.Green();
    f.p.assert_eq(r, gr);
    DatatypesCertificate good = expect_unsat(f.p, "cert base").certificate;
    assert(check_datatypes_certificate(f.p, good));

    DatatypesCertificate c;
    // Empty core.
    c = good; c.core.clear();
    assert(!check_datatypes_certificate(f.p, c));
    // Out-of-range core index.
    c = good; c.core.push_back(f.p.assertions.size() + 5);
    assert(!check_datatypes_certificate(f.p, c));
    // Wrong kind.
    c = good; c.kind = DtConflictKind::diseq;
    assert(!check_datatypes_certificate(f.p, c));
    // Corrupt descriptor (disjoint expects two distinct ctor nodes).
    c = good; c.x = c.y;
    assert(!check_datatypes_certificate(f.p, c));
    // Descriptor names a non-ctor node.
    c = good; c.x = 0; c.y = 0;
    assert(!check_datatypes_certificate(f.p, c));

    // A "certificate" for a satisfiable problem must be rejected (no conflict).
    ListFixture s;
    int x = s.CVar(), y = s.CVar();
    s.p.assert_eq(x, y);
    DatatypesCertificate fake;
    fake.core.push_back(0);
    fake.kind = DtConflictKind::diseq;
    fake.x = 0;
    assert(!check_datatypes_certificate(s.p, fake));

    // A genuine tester UNSAT certificate, then corrupt its core so the tester
    // contradiction disappears -> must be rejected by the independent checker.
    ListFixture t;
    int tx = t.LVar();
    t.p.assert_is_true(tx, t.cons);
    t.p.assert_is_true(tx, t.nil);
    DatatypesCertificate tester = expect_unsat(t.p, "tester cert base").certificate;
    assert(tester.kind == DtConflictKind::tester);
    assert(check_datatypes_certificate(t.p, tester));
    DatatypesCertificate drop = tester;
    if (drop.core.size() >= 1) drop.core.pop_back(); // remove one tester literal
    assert(!check_datatypes_certificate(t.p, drop));
}

static void test_cycle_certificate_rejection() {
    // Obtain a genuine cycle certificate.
    ListFixture f;
    int x = f.LVar(), red = f.Red();
    int capp = f.Cons(red, x);
    f.p.assert_eq(x, capp);
    DatatypesCertificate good = expect_unsat(f.p, "cycle cert base").certificate;
    assert(good.kind == DtConflictKind::cycle);
    assert(!good.cycle_edges.empty());
    assert(check_datatypes_certificate(f.p, good));

    // Empty cycle edges must be rejected.
    DatatypesCertificate c = good;
    c.cycle_edges.clear();
    assert(!check_datatypes_certificate(f.p, c));

    // An edge naming a non-constructor node must be rejected.
    c = good;
    c.cycle_edges[0].ctor_node = x; // x is a variable, not a constructor
    assert(!check_datatypes_certificate(f.p, c));

    // An edge with an out-of-range argument index must be rejected.
    c = good;
    c.cycle_edges[0].arg_index = 99;
    assert(!check_datatypes_certificate(f.p, c));

    // A non-closing walk (head argument -> cls(red), not back to the class)
    // must be rejected by the independent checker.
    DatatypesCertificate broken;
    broken.core = good.core;
    broken.kind = DtConflictKind::cycle;
    DtCycleEdge e;
    e.ctor_node = capp;
    e.arg_index = 0; // head -> cls(red), which is NOT the class of capp
    broken.cycle_edges.push_back(e);
    assert(!check_datatypes_certificate(f.p, broken));

    // A cycle certificate for a satisfiable problem must be rejected.
    ListFixture s;
    int sx = s.LVar(), sr = s.Red();
    int sc = s.Cons(sr, s.Nil());
    s.p.assert_eq(sx, sc);
    DatatypesCertificate fake;
    fake.core.push_back(0);
    fake.kind = DtConflictKind::cycle;
    DtCycleEdge fe;
    fe.ctor_node = sc;
    fe.arg_index = 1; // tail -> cls(nil), not a self loop
    fake.cycle_edges.push_back(fe);
    assert(!check_datatypes_certificate(s.p, fake));

    // No finite constructor term can satisfy a cyclic assertion: any proposed
    // model is rejected by the independent model checker.
    ListFixture cyc;
    int y = cyc.LVar(), rr = cyc.Red();
    int cc = cyc.Cons(rr, y);
    cyc.p.assert_eq(y, cc);
    DatatypesModel bogus;
    bogus.node_values.assign(cyc.p.terms.size(), DtValue{});
    DtValue rv; rv.ctor = cyc.red;
    DtValue nv; nv.ctor = cyc.nil;
    DtValue cv; cv.ctor = cyc.cons; cv.args.push_back(rv); cv.args.push_back(nv);
    bogus.node_values[rr] = rv;
    bogus.node_values[cc] = cv; // cc = cons(red, nil) locally consistent
    bogus.node_values[y]  = cv; // y = cc value
    assert(!check_datatypes_model(cyc.p, bogus)); // y = cons(red, y) impossible
}

static void test_budget_and_isolation() {
    // Explicit tiny work budgets must yield unknown, never sat/unsat.
    ListFixture f;
    int x = f.CVar(), y = f.CVar();
    f.p.assert_eq(x, y);
    for (std::size_t budget = 1; budget <= 5; ++budget) {
        DatatypesResult r = solve_datatypes(f.p, budget);
        assert(r.status == DatatypesStatus::unknown);
    }

    // Per-instance state: solving one problem must not affect another.
    ListFixture a; int ax = a.CVar(), ay = a.CVar(); a.p.assert_eq(ax, ay);
    ListFixture b; int br = b.Red(), bg = b.Green(); b.p.assert_eq(br, bg);
    assert(solve_datatypes(a.p).status == DatatypesStatus::sat);
    assert(solve_datatypes(b.p).status == DatatypesStatus::unsat);
    assert(solve_datatypes(a.p).status == DatatypesStatus::sat);
}

int main() {
    test_simple_sat_and_diseq();
    test_constructor_disjointness();
    test_injectivity();
    test_congruence();
    test_selector();
    test_testers();
    test_occurs_check_cycle();
    test_unsupported_unknown();
    test_mutual_recursion();
    test_no_false_unsat();
    test_model_rejection();
    test_certificate_rejection();
    test_cycle_certificate_rejection();
    test_budget_and_isolation();
    std::printf("datatypes: ok\n");
    return 0;
}
