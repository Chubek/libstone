// Standalone validation for the additive TypeEnvironment features:
//   (a) overloaded / indexed Core operator resolution,
//   (b) hash-consing of typed application IDs,
//   (c) binder/quantifier-aware scoped handles with stale-handle rejection,
// plus a regression of the original TypeEnvironment behavior.
#include <smtlib2/types.hpp>

#include <cassert>
#include <iostream>

using smtlib2::TypeEnvironment;
using Sort = TypeEnvironment::Sort;
using Symbol = TypeEnvironment::Symbol;
using TermId = TypeEnvironment::TermId;

template <class F>
static bool raises(F f) {
    try { f(); } catch (...) { return true; }
    return false;
}

static void test_hash_consing() {
    TypeEnvironment env;
    env.declare_sort("Int", 0);
    Sort Int = env.sort("Int");

    Symbol f = env.declare_symbol("f", {Int, Int}, Int);
    Symbol a = env.declare_symbol("a", {}, Int);
    Symbol b = env.declare_symbol("b", {}, Int);

    TermId ta1 = env.apply(a);
    TermId ta2 = env.apply(a);
    assert(ta1 == ta2);            // nullary applications are interned
    TermId tb = env.apply(b);
    assert(ta1 != tb);             // different symbol -> different structure

    TermId p1 = env.apply(f, {ta1, ta2});
    TermId p2 = env.apply(f, {ta2, ta1});   // structurally identical to p1
    assert(p1 == p2);              // shared ID
    TermId p3 = env.apply(f, {ta1, tb});
    assert(p1 != p3);              // different structure

    TermId n1 = env.apply(f, {p1, p1});
    TermId n2 = env.apply(f, {p2, p2});
    assert(n1 == n2);              // nested structurally identical terms
    assert(env.type_of(n1) == Int);
    assert(env.valid(n1));
}

static void test_overload_resolution() {
    TypeEnvironment env;
    Sort Bool = env.sort("Bool");
    env.declare_sort("Int", 0);
    Sort Int = env.sort("Int");
    env.declare_sort("Real", 0);
    Sort Real = env.sort("Real");

    Symbol p = env.declare_symbol("p", {}, Bool);
    Symbol q = env.declare_symbol("q", {}, Bool);
    Symbol i = env.declare_symbol("i", {}, Int);
    Symbol j = env.declare_symbol("j", {}, Int);
    Symbol r = env.declare_symbol("r", {}, Real);
    TermId tp = env.apply(p), tq = env.apply(q);
    TermId ti = env.apply(i), tj = env.apply(j), tr = env.apply(r);

    // "=" is polymorphic: Bool and Int operands both yield Bool but are distinct
    // resolved overloads.
    TermId eqb = env.apply_core("=", {tp, tq});
    assert(env.type_of(eqb) == Bool);
    TermId eqi = env.apply_core("=", {ti, tj});
    assert(env.type_of(eqi) == Bool);
    Symbol eqb_sym = env.resolve("=", {Bool, Bool});
    Symbol eqi_sym = env.resolve("=", {Int, Int});
    assert(eqb_sym != eqi_sym);                       // overloads are distinct
    assert(env.resolve("=", {Bool, Bool}) == eqb_sym); // resolution is interned
    assert(env.valid(eqb_sym));

    assert(env.type_of(env.apply_core("distinct", {ti, tj, ti})) == Bool);

    // "+" / "*" / "-" / relational: numeric only, sort-dependent result.
    assert(env.type_of(env.apply_core("+", {ti, tj})) == Int);
    assert(env.type_of(env.apply_core("*", {ti, tj, ti})) == Int);
    assert(env.type_of(env.apply_core("-", {ti})) == Int);
    assert(env.type_of(env.apply_core("<", {ti, tj})) == Bool);
    assert(env.type_of(env.apply_core("<=", {ti, tj})) == Bool);
    assert(env.type_of(env.apply_core(">", {ti, tj})) == Bool);
    assert(env.type_of(env.apply_core(">=", {ti, tj})) == Bool);
    assert(env.type_of(env.apply_core("+", {tr, tr})) == Real);
    assert(raises([&] { env.apply_core("+", {tp, tq}); }));  // Bool is not numeric

    // Boolean connectives require Bool operands.
    assert(env.type_of(env.apply_core("and", {tp, tq})) == Bool);
    assert(env.type_of(env.apply_core("or", {tp, tq, tp})) == Bool);
    assert(env.type_of(env.apply_core("xor", {tp, tq})) == Bool);
    assert(env.type_of(env.apply_core("=>", {tp, tq})) == Bool);
    assert(env.type_of(env.apply_core("not", {tp})) == Bool);
    assert(raises([&] { env.apply_core("and", {ti, tj}); }));  // Int is not Bool

    // "ite": Bool condition plus equal-sort branches -> that branch sort.
    assert(env.type_of(env.apply_core("ite", {tp, ti, tj})) == Int);
    assert(env.type_of(env.apply_core("ite", {tp, tp, tq})) == Bool);
    assert(raises([&] { env.apply_core("ite", {ti, tp, tq}); }));  // bad condition
    assert(raises([&] { env.apply_core("ite", {tp, ti, tp}); }));  // mismatched branches

    // Arity, sort and index validation.
    assert(raises([&] { env.apply_core("=", {tp}); }));
    assert(raises([&] { env.apply_core("=", {tp, ti}); }));
    assert(raises([&] { env.apply_core("=", {tp, tq}, {0}); }));  // non-indexed op
    assert(raises([&] { env.apply_core("nope", {tp, tq}); }));    // unknown operator

    // Hash-consing holds across overload resolution.
    assert(env.apply_core("=", {ti, tj}) == env.apply_core("=", {ti, tj}));
}

static void test_indexed_operators() {
    TypeEnvironment env;
    Sort bv32 = env.indexed_sort("BitVec", {32});
    Sort bv8 = env.indexed_sort("BitVec", {8});
    assert(bv32 != bv8);
    assert(env.indexed_sort("BitVec", {32}) == bv32);   // interned per width
    assert(env.valid(bv32) && env.valid(bv8));
    assert(raises([&] { env.indexed_sort("BitVec", {0}); }));      // n >= 1
    assert(raises([&] { env.indexed_sort("BitVec", {4, 5}); }));   // exactly one index
    assert(raises([&] { env.indexed_sort("Foo", {4}); }));          // unsupported name

    Symbol v = env.declare_symbol("v", {}, bv32);
    TermId tv = env.apply(v);
    assert(env.type_of(env.apply_core("extract", {tv}, {7, 0})) == bv8);
    assert(env.type_of(env.apply_core("extract", {tv}, {15, 8})) == bv8);
    assert(env.type_of(env.apply_core("extract", {tv}, {31, 0})) == bv32);
    assert(env.type_of(env.apply_core("extract", {tv}, {2, 0}))
           == env.indexed_sort("BitVec", {3}));

    // Indexed resolution is interned -> hash-consed applications.
    assert(env.apply_core("extract", {tv}, {7, 0})
           == env.apply_core("extract", {tv}, {7, 0}));
    assert(env.resolve("extract", {bv32}, {7, 0})
           == env.resolve("extract", {bv32}, {7, 0}));

    // Bad indices / out-of-range / wrong operand sort.
    assert(raises([&] { env.apply_core("extract", {tv}, {32, 0}); }));  // i >= m
    assert(raises([&] { env.apply_core("extract", {tv}, {3, 7}); }));   // j > i
    assert(raises([&] { env.apply_core("extract", {tv}, {7}); }));      // one index
    assert(raises([&] { env.apply_core("extract", {tv}); }));           // no indices
    Sort Bool = env.sort("Bool");
    Symbol pb = env.declare_symbol("pb", {}, Bool);
    assert(raises([&] { env.apply_core("extract", {env.apply(pb)}, {1, 0}); }));

    // Indexed sorts work with polymorphic equality too.
    assert(env.type_of(env.apply_core("=", {tv, tv})) == Bool);
}

static void test_binder_scopes() {
    TypeEnvironment env;
    env.declare_sort("Int", 0);
    Sort Int = env.sort("Int");

    assert(!env.has_binder());
    assert(env.binder_depth() == 0);
    assert(raises([&] { env.bind("x", Int); }));   // no active binder

    Symbol global = env.declare_symbol("x", {}, Int);

    env.push_binder(TypeEnvironment::BinderKind::forall_);
    assert(env.has_binder());
    assert(env.binder_depth() == 1);
    assert(env.binder_kind() == TypeEnvironment::BinderKind::forall_);
    Symbol bound = env.bind("x", Int);
    assert(env.valid(bound));
    assert(bound != global);
    assert(env.lookup("x") == bound);              // binder shadows global
    TermId ref = env.apply(bound);
    assert(env.valid(ref));
    assert(env.type_of(ref) == Int);

    env.push_binder(TypeEnvironment::BinderKind::exists_);
    assert(env.binder_depth() == 2);
    assert(env.binder_kind() == TypeEnvironment::BinderKind::exists_);
    Symbol inner = env.bind("y", Int);
    TermId inner_ref = env.apply(inner);
    assert(env.valid(inner_ref));
    env.pop_binder();
    assert(!env.valid(inner));                    // stale after popping binder
    assert(!env.valid(inner_ref));                // dependent term is stale
    assert(env.valid(bound));                     // outer binder still active
    assert(env.binder_depth() == 1);

    env.pop_binder();                             // close the forall binder
    assert(!env.valid(bound));
    assert(!env.valid(ref));
    assert(env.binder_depth() == 0);

    env.push_binder(TypeEnvironment::BinderKind::let_);
    assert(env.binder_kind() == TypeEnvironment::BinderKind::let_);
    Symbol letv = env.bind("z", Int);
    assert(env.valid(letv));
    env.pop_binder();

    // Stale handles are not revived by same-name redeclaration.
    Symbol reused = env.declare_symbol("z", {}, Int);
    assert(!env.valid(letv));
    assert(reused != letv);
    assert(raises([&] { env.apply(letv); }));     // apply rejects stale symbol

    // reset invalidates all handles and clears binder frames.
    env.push_binder(TypeEnvironment::BinderKind::forall_);
    Symbol rb = env.bind("w", Int);
    TermId rbt = env.apply(rb);
    env.reset();
    assert(!env.valid(rb));
    assert(!env.valid(rbt));
    assert(!env.has_binder());
    assert(env.binder_depth() == 0);
    assert(raises([&] { env.pop_binder(); }));    // no binder to pop
}

// Hardening: overload/indexed resolution must reject stale sort handles and
// stale argument terms (requirement (a)'s stale-handle rejection), and resolved
// symbols must stay valid only within their own arena.
static void test_resolution_rejects_stale_handles() {
    TypeEnvironment env;
    Sort Bool = env.sort("Bool");

    // A numeric sort declared in a popped scope becomes a stale handle.
    env.push();
    env.declare_sort("Int", 0);
    Sort staleInt = env.sort("Int");
    env.pop();
    assert(!env.valid(staleInt));
    assert(raises([&] { env.resolve("=", {staleInt, staleInt}); }));
    assert(raises([&] { env.resolve("+", {staleInt, staleInt}); }));

    // A term whose symbol came from a popped scope is stale; apply_core must
    // reject it before it can reach hash-consing or interning.
    Symbol p = env.declare_symbol("p", {}, Bool);
    TermId tp = env.apply(p);
    env.push();
    Symbol q = env.declare_symbol("q", {}, Bool);
    TermId staleTerm = env.apply(q);
    env.pop();
    assert(!env.valid(staleTerm));
    assert(raises([&] { env.apply_core("=", {staleTerm, tp}); }));

    // Fresh handles with the same spellings are valid and do not revive the
    // stale ones.
    env.declare_sort("Int", 0);
    Sort freshInt = env.sort("Int");
    assert(env.valid(freshInt));
    assert(freshInt != staleInt);
    Symbol i = env.declare_symbol("i", {}, freshInt);
    Symbol j = env.declare_symbol("j", {}, freshInt);
    assert(env.type_of(env.apply_core("=", {env.apply(i), env.apply(j)})) == Bool);
    assert(!env.valid(staleInt));
}

// Hardening: hash-consing and operator resolution are strictly per-instance;
// structurally identical applications / resolutions in two arenas never share
// an ID and never validate in the other arena (no global mutable state).
static void test_per_instance_isolation() {
    TypeEnvironment a, b;
    Symbol pa = a.declare_symbol("p", {}, a.sort("Bool"));
    Symbol pb = b.declare_symbol("p", {}, b.sort("Bool"));
    TermId ta = a.apply(pa);
    TermId tb = b.apply(pb);
    assert(ta != tb);
    assert(a.valid(ta) && b.valid(tb));
    assert(!a.valid(tb) && !b.valid(ta));
    assert(!a.valid(pb) && !b.valid(pa));

    Symbol ea = a.resolve("=", {a.sort("Bool"), a.sort("Bool")});
    Symbol eb = b.resolve("=", {b.sort("Bool"), b.sort("Bool")});
    assert(ea != eb);
    assert(a.valid(ea) && b.valid(eb));
    assert(!a.valid(eb) && !b.valid(ea));
}

static void test_existing_behavior_regression() {
    TypeEnvironment env;
    Sort b = env.sort("Bool");
    assert(env.valid(b));

    // Sort arity.
    env.declare_sort("Pair", 2);
    Sort pair = env.sort("Pair", {b, b});
    assert(env.valid(pair));
    assert(raises([&] { env.sort("Pair", {b}); }));   // wrong arity

    // Exact signatures.
    Symbol f = env.declare_symbol("f", {b, b}, b);
    Symbol c = env.declare_symbol("c", {}, b);
    TermId tc = env.apply(c);
    TermId app = env.apply(f, {tc, tc});
    assert(env.type_of(app) == b);
    assert(raises([&] { env.apply(f, {tc}); }));       // wrong function arity
    assert(raises([&] { env.declare_symbol("c", {}, b); })); // duplicate in scope

    // Scoped shadowing.
    env.push();
    Symbol c2 = env.declare_symbol("c", {}, b);
    assert(c2 != c);
    assert(env.lookup("c") == c2);
    env.pop();
    assert(env.lookup("c") == c);
    assert(!env.valid(c2));                            // stale after pop

    // Stale handles after pop are rejected, even in apply.
    env.push();
    Symbol tmp = env.declare_symbol("tmp", {}, b);
    TermId tt = env.apply(tmp);
    assert(env.valid(tmp) && env.valid(tt));
    env.pop();
    assert(!env.valid(tmp));
    assert(!env.valid(tt));
    assert(raises([&] { env.apply(tmp); }));

    // Handles from a different arena never compare equal or validate.
    TypeEnvironment other;
    Sort ob = other.sort("Bool");
    assert(!(ob == b));
    assert(!env.valid(ob));

    // reset discards all handles; the root Bool sort remains available.
    env.push();
    Symbol pre = env.declare_symbol("pre", {}, b);
    TermId pt = env.apply(pre);
    env.reset();
    assert(!env.valid(pre));
    assert(!env.valid(pt));
    assert(env.valid(env.sort("Bool")));
}

int main() {
    test_hash_consing();
    test_overload_resolution();
    test_indexed_operators();
    test_binder_scopes();
    test_resolution_rejects_stale_handles();
    test_per_instance_isolation();
    test_existing_behavior_regression();
    std::cout << "types: all assertions passed\n";
    return 0;
}
