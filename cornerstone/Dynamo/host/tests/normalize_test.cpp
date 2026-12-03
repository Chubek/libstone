// W07 standalone test — the shared, effect-safe normalization library.
//
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/normalize_test.cpp -o /tmp/normalize_test && /tmp/normalize_test
//   (sanitizers: add -fsanitize=address,undefined -fno-omit-frame-pointer)
//
// Covers:
//   1. every sound rule normalizes, preserving value + declared width
//      (exhaustive small-width evaluation, not sampled), and the documented
//      domain/obligation exists for every rule;
//   2. effectful / trapping / undefined / stateful operands are never reordered
//      or eliminated (with a concrete observability witness for the mutant that
//      would reorder them);
//   3. width coercion is explicit: the old narrowing rewrite is NOT performed;
//   4. every rule's precondition is verified on a satisfying and a violating
//      instance;
//   5. NON-VACUITY: an unsound MUTANT rule (the pre-W07 behavior) is shown to
//      "prove" a false equivalence, its falsehood is demonstrated by evaluation,
//      and the real library rejects it (and rejects a forged certificate);
//   6. the replayable normalization certificate replays and detects tampering;
//   7. the synthesis budget is GENUINELY GLOBAL (evaluation is charged to the
//      one shared ledger), and consumer headers delegate here without changing
//      their public behaviour — except the knowingly conservative regression.
#include <dynamo/lowering.hpp>
#include <dynamo/normalize.hpp>
#include <dynamo/rewrite_engine.hpp>
#include <dynamo/semantic.hpp>
#include <dynamo/synthesis_engine.hpp>

#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace dynamo::sem;
namespace nz = dynamo::sem::normalize;

static int g_pass = 0;
static int g_fail = 0;
static void check(bool cond, const std::string &msg) {
    if (cond) { ++g_pass; std::cout << "PASS: " << msg << "\n"; }
    else { ++g_fail; std::cout << "FAIL: " << msg << "\n"; }
}

// ---------------------------------------------------------------------------
// Evaluation helper (frozen normative evaluator).
// ---------------------------------------------------------------------------
struct Ev {
    bool defined = false;
    bool trapped = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
};
static Ev ev(const SemExpr &e, const std::map<std::string, Value> &env) {
    MachineState st;
    EvalResult r = eval(e, env, st);
    return Ev{r.defined, st.trapped, r.value.bits, r.value.width};
}
static bool same_value(const Ev &a, const Ev &b) {
    if (a.defined != b.defined || a.trapped != b.trapped) return false;
    if (!a.defined) return true;
    const unsigned w = std::max(a.width, b.width);
    return (a.bits & mask_of(w)) == (b.bits & mask_of(w));
}

// Exhaustively compare original vs canonically normalized over a variable's
// full range (width `bits`), for every combination of up to two variables.
static bool exhaustive_equal_1(const SemExpr &orig, const SemExpr &norm, unsigned bits,
                               const std::string &var, const char *other = nullptr,
                               std::uint64_t other_val = 0) {
    const std::uint64_t n = std::uint64_t{1} << bits;
    for (std::uint64_t v = 0; v < n; ++v) {
        std::map<std::string, Value> env{{var, {v, bits}}};
        if (other) env[other] = Value{other_val, bits};
        if (!same_value(ev(orig, env), ev(norm, env))) return false;
    }
    return true;
}
static bool exhaustive_equal_2(const SemExpr &orig, const SemExpr &norm, unsigned bits,
                               const std::string &v0, const std::string &v1) {
    const std::uint64_t n = std::uint64_t{1} << bits;
    for (std::uint64_t a = 0; a < n; ++a)
        for (std::uint64_t b = 0; b < n; ++b) {
            std::map<std::string, Value> env{{v0, {a, bits}}, {v1, {b, bits}}};
            if (!same_value(ev(orig, env), ev(norm, env))) return false;
        }
    return true;
}

// Apply exactly one rule and return the result (asserts it fired).
static SemExpr fire(nz::Rule r, const SemExpr &e, bool *fired = nullptr) {
    auto out = nz::apply_rule(r, e);
    if (fired) *fired = out.has_value();
    return out ? *out : e;
}

int main() {
    std::cout << "=== W07 normalize standalone test ===\n";

    // ======================================================================
    // 1. Documented rule catalogue: name/domain/obligation for every rule.
    // ======================================================================
    {
        std::set<std::string> names;
        bool documented = true;
        for (nz::Rule r : nz::all_rules()) {
            documented &= !nz::rule_name(r).empty();
            documented &= !nz::rule_domain(r).empty();
            documented &= !nz::rule_obligation(r).empty();
            names.insert(std::string(nz::rule_name(r)));
        }
        check(nz::all_rules().size() == 11, "catalogue has 11 rules");
        check(documented, "every rule documents its name, domain and obligation");
        check(names.size() == nz::all_rules().size(), "rule names are unique");
        std::cout << "      e.g. NegToSub domain: " << nz::rule_domain(nz::Rule::NegToSub)
                  << "\n";
    }

    // ======================================================================
    // 2. Sound rules normalize — exhaustive value preservation + width kept.
    // ======================================================================
    {
        // Neg_8(x) -> Sub_8(0,x)
        SemExpr neg = e_unary(Op::Neg, e_var("x", 8));
        bool fired = false;
        SemExpr neg_n = fire(nz::Rule::NegToSub, neg, &fired);
        check(fired && expr_to_sexp(neg_n) == expr_to_sexp(e_bin(Op::Sub, e_const(0, 8), e_var("x", 8))),
              "NegToSub: Neg_8(x) -> (Sub 8 (Const 8 0) (Var 8 \"x\"))");
        check(exhaustive_equal_1(neg, neg_n, 8, "x"),
              "NegToSub: value preserved for ALL 256 inputs (w=8)");
        check(neg_n.width == neg.width, "NegToSub: declared width preserved (8)");

        // Add_8(x,0) -> x ; Add_32(x_8,0) -> Zext_32(x_8)
        SemExpr add8 = e_bin(Op::Add, e_var("x", 8), e_const(0, 8));
        SemExpr add8_n = fire(nz::Rule::AddZero, add8, &fired);
        check(fired && expr_to_sexp(add8_n) == expr_to_sexp(e_var("x", 8)),
              "AddZero: Add_8(x,0) -> x (widths already equal)");
        check(exhaustive_equal_1(add8, add8_n, 8, "x"),
              "AddZero: value preserved for ALL 256 inputs");

        // Sub_8(x,0), Mul_8(x,1), Or_8(x,0), Xor_8(x,0) -> x
        struct Case { nz::Rule rule; Op op; long long c; const char *name; };
        const Case identity_cases[] = {
            {nz::Rule::SubZero, Op::Sub, 0, "SubZero"},
            {nz::Rule::MulOne, Op::Mul, 1, "MulOne"},
            {nz::Rule::OrZero, Op::Or, 0, "OrZero"},
            {nz::Rule::XorZero, Op::Xor, 0, "XorZero"},
        };
        for (const auto &c : identity_cases) {
            SemExpr e = e_bin(c.op, e_var("x", 8), e_const(c.c, 8));
            SemExpr n = fire(c.rule, e);
            check(expr_to_sexp(n) == expr_to_sexp(e_var("x", 8)),
                  std::string(c.name) + ": identity rewrite yields x");
            check(exhaustive_equal_1(e, n, 8, "x"),
                  std::string(c.name) + ": value preserved for ALL 256 inputs");
        }
        // reversed operand position must work for commutative identities.
        SemExpr add_rev = e_bin(Op::Add, e_const(0, 8), e_var("x", 8));
        check(expr_to_sexp(fire(nz::Rule::AddZero, add_rev)) == expr_to_sexp(e_var("x", 8)),
              "AddZero: Add_8(0,x) -> x (either operand position)");

        // Mul_8(x,0) with an ALWAYS-DEFINED operand -> Const 0.
        SemExpr mulz = e_bin(Op::Mul, e_const(5, 8), e_const(0, 8));
        SemExpr mulz_n = fire(nz::Rule::MulZero, mulz, &fired);
        check(fired && mulz_n.op == Op::Const && mulz_n.imm == 0 && mulz_n.width == 8,
              "MulZero: Mul_8(Const 5, 0) -> Const 8 0");
        check(exhaustive_equal_1(mulz, mulz_n, 8, "x"),
              "MulZero: value preserved (no input dependence)");
        SemExpr andz = e_bin(Op::And, e_const(7, 8), e_const(0, 8));
        check(fire(nz::Rule::AndZero, andz).op == Op::Const,
              "AndZero: And_8(Const 7, 0) -> Const 8 0");

        // Select with a constant condition.
        SemExpr sel_t = e_select(e_const(1, 1), e_var("t", 8), e_var("f", 8));
        bool sel_fired = false;
        SemExpr sel_t_n = fire(nz::Rule::SelectConst, sel_t, &sel_fired);
        check(sel_fired && expr_to_sexp(sel_t_n) == expr_to_sexp(e_var("t", 8)),
              "SelectConst: Select(1,t,f) -> t");
        check(exhaustive_equal_2(sel_t, sel_t_n, 8, "t", "f"),
              "SelectConst: value preserved for ALL 65536 (t,f) inputs");
        SemExpr sel_f = e_select(e_const(0, 1), e_var("t", 8), e_var("f", 8));
        check(expr_to_sexp(fire(nz::Rule::SelectConst, sel_f)) == expr_to_sexp(e_var("f", 8)),
              "SelectConst: Select(0,t,f) -> f");

        // Mul by a power of two -> shift (exactly the relation used by A05 rules).
        SemExpr mul4 = e_bin(Op::Mul, e_var("x", 8), e_const(4, 8));
        SemExpr mul4_n = fire(nz::Rule::MulPow2ToShl, mul4, &fired);
        check(fired && expr_to_sexp(mul4_n) ==
                          expr_to_sexp(e_bin(Op::Shl, e_var("x", 8), e_const(2, 8))),
              "MulPow2ToShl: Mul_8(x,4) -> Shl_8(x,2)");
        check(exhaustive_equal_1(mul4, mul4_n, 8, "x"),
              "MulPow2ToShl: value preserved for ALL 256 inputs");

        // Commutative sort reaches a deterministic normal form.
        SemExpr add_ab = e_bin(Op::Add, e_var("a", 8), e_var("b", 8));
        SemExpr add_ba = e_bin(Op::Add, e_var("b", 8), e_var("a", 8));
        check(nz::canonical_sexp(add_ab) == nz::canonical_sexp(add_ba),
              "CommutativeSort: Add(a,b) and Add(b,a) share one canonical form");
        check(nz::canonical_sexp(e_bin(Op::Sub, e_var("a", 8), e_var("b", 8))) !=
                  nz::canonical_sexp(e_bin(Op::Sub, e_var("b", 8), e_var("a", 8))),
              "CommutativeSort: Sub is NOT reordered");

        // Normalization reaches a fixpoint (idempotent) and keeps the root width.
        SemExpr deep = e_bin(Op::Mul, e_unary(Op::Neg, e_var("x", 32)), e_const(1, 32));
        nz::Result d1 = nz::canonical(deep);
        nz::Result d2 = nz::canonical(d1.expr);
        check(d1.sexp() == d2.sexp() && d2.steps.empty(),
              "canonical() is idempotent (normal form is a fixpoint)");
        check(d1.expr.width == deep.width, "canonical() preserves the root width");
    }

    // ======================================================================
    // 3. Effect safety: no reordering / elimination of impure subtrees.
    // ======================================================================
    {
        SemExpr load_z = e_load(32, e_var("z", 32));
        SemExpr load_a = e_load(32, e_var("a", 32));
        SemExpr add_loads = e_bin(Op::Add, load_z, load_a);
        nz::Result r = nz::canonical(add_loads);
        check(r.sexp() == expr_to_sexp(add_loads),
              "effect-safety: commutative args containing memory reads are NOT sorted");
        check(!nz::precondition_holds(nz::Rule::CommutativeSort, add_loads),
              "effect-safety: CommutativeSort precondition REJECTS effectful operands");

        SemExpr add_load_zero = e_bin(Op::Add, e_load(32, e_var("p", 32)), e_const(0, 32));
        check(nz::canonical_sexp(add_load_zero) == expr_to_sexp(add_load_zero),
              "effect-safety: Add(Load(p),0) is NOT eliminated");

        SemExpr mul_load_zero = e_bin(Op::Mul, e_load(32, e_var("p", 32)), e_const(0, 32));
        check(nz::canonical_sexp(mul_load_zero) == expr_to_sexp(mul_load_zero),
              "effect-safety: Mul(Load(p),0) is NOT folded to 0 (effect would be lost)");

        SemExpr sel_effect = e_select(e_const(1, 1), e_load(32, e_var("p", 32)),
                                      e_var("f", 32));
        check(nz::canonical_sexp(sel_effect) == expr_to_sexp(sel_effect),
              "effect-safety: SelectConst declines a node containing an effect");

        // Sequences/parallel are never reordered; their pure children still are.
        SemExpr seq = e_seq({e_store(e_var("p", 32), e_const(1, 32)),
                             e_store(e_var("p", 32), e_const(2, 32))});
        check(nz::canonical_sexp(seq) == expr_to_sexp(seq),
              "effect-safety: Seq step order is preserved");
        SemExpr store_pure = e_store(e_var("p", 32),
                                     e_bin(Op::Add, e_var("x", 32), e_const(0, 32)));
        check(nz::canonical_sexp(store_pure) ==
                  expr_to_sexp(e_store(e_var("p", 32), e_var("x", 32))),
              "effect-safety: a PURE operand inside an effectful node IS normalized");

        // Concrete observability witness: reordering effectful operands is
        // genuinely unsound (the mutant below does exactly that).
        SemExpr trap_div = e_bin(Op::SDiv, e_const(1, 32), e_const(0, 32)); // traps
        SemExpr store5 = e_store(e_var("p", 32), e_const(5, 32));
        SemExpr ordered = e_bin(Op::Add, trap_div, store5);
        SemExpr swapped = e_bin(Op::Add, store5, trap_div);
        MachineState s1, s2;
        std::map<std::string, Value> env{{"p", {0, 32}}};
        (void)eval(ordered, env, s1);
        (void)eval(swapped, env, s2);
        check(s1.trapped && !s1.memory.count(0) && s2.memory.count(0) == 1,
              "effect-order witness: swapping a trapping op past a store changes "
              "the observed machine state (so reordering is NOT semantics-preserving)");
        check(!nz::precondition_holds(nz::Rule::CommutativeSort, ordered) &&
                  !nz::precondition_holds(nz::Rule::CommutativeSort, swapped),
              "effect-safety: neither effectful ordering is admitted by the rule");
    }

    // ======================================================================
    // 4. Width coercion is explicit (the old narrowing defect is gone).
    // ======================================================================
    {
        SemExpr add_narrow = e_bin(Op::Add, e_var("x", 8), e_const(0, 32));
        nz::Result r = nz::canonical(add_narrow);
        check(r.sexp() == "(Zext 32 (Var 8 \"x\"))",
              "width: Add_32(x_8,0) -> explicit (Zext 32 (Var 8 \"x\"))");
        check(r.sexp() != "(Var 8 \"x\")",
              "width: the node is NOT narrowed to (Var 8 \"x\")");
        check(r.expr.width == 32, "width: declared width 32 is preserved by coercion");
        check(exhaustive_equal_1(add_narrow, r.expr, 8, "x"),
              "width: value preserved for ALL 256 inputs after coercion");

        // Signed-comparison context is exactly where narrowing used to diverge.
        SemExpr e1 = e_cmp(Op::SLT, e_bin(Op::Add, e_var("x", 8), e_const(0, 32)),
                           e_var("y", 8));
        SemExpr e2 = e_cmp(Op::SLT, e_var("x", 8), e_var("y", 8));
        std::map<std::string, Value> env{{"x", {0x80, 8}}, {"y", {1, 8}}};
        check(!same_value(ev(e1, env), ev(e2, env)),
              "width: slt(add32(x_8,0),y_8) != slt(x_8,y_8) at x=0x80 (witness)");
        check(nz::canonical_sexp(e1) != nz::canonical_sexp(e2),
              "width: the shared normalizer keeps them distinct (sound)");
        check(nz::canonical_sexp(e1) ==
                  "(SLT 1 (Zext 32 (Var 8 \"x\")) (Var 8 \"y\"))",
              "width: normalization emits the explicit coercion in context");

        // Conservative mode declines instead of coercing.
        nz::Options no_coerce;
        no_coerce.width_coercion = false;
        nz::Result no_coerce_r = nz::canonical(add_narrow, no_coerce);
        check(no_coerce_r.sexp().find("Zext") == std::string::npos &&
                  no_coerce_r.expr.op == Op::Add &&
                  no_coerce_r.sexp().find("Var 8") != std::string::npos,
              "width: width_coercion=false declines the rewrite and never narrows "
              "(" + no_coerce_r.sexp() + ")");

        // MulOne / SelectConst with a narrower kept operand are also coerced.
        check(nz::canonical_sexp(e_bin(Op::Mul, e_var("x", 8), e_const(1, 32))) ==
                  "(Zext 32 (Var 8 \"x\"))",
              "width: Mul_32(x_8,1) -> (Zext 32 (Var 8 \"x\"))");
        SemExpr sel_narrow = e_select(e_const(1, 1), e_var("t", 8), e_var("f", 32));
        check(nz::canonical_sexp(sel_narrow) == "(Zext 32 (Var 8 \"t\"))",
              "width: Select_32(1,t_8,f_32) -> (Zext 32 (Var 8 \"t\"))");
    }

    // ======================================================================
    // 5. Preconditions: every rule has a satisfying and a violating instance.
    // ======================================================================
    {
        struct PC { nz::Rule rule; SemExpr good; SemExpr bad; const char *name; };
        const std::vector<PC> cases = {
            {nz::Rule::NegToSub, e_unary(Op::Neg, e_var("x", 32)),
             e_bin(Op::Add, e_var("x", 32), e_var("y", 32)), "NegToSub"},
            {nz::Rule::AddZero, e_bin(Op::Add, e_var("x", 32), e_const(0, 32)),
             e_bin(Op::Add, e_var("x", 32), e_const(1, 32)), "AddZero"},
            {nz::Rule::SubZero, e_bin(Op::Sub, e_var("x", 32), e_const(0, 32)),
             e_bin(Op::Sub, e_const(0, 32), e_var("x", 32)), "SubZero"},
            {nz::Rule::MulOne, e_bin(Op::Mul, e_var("x", 32), e_const(1, 32)),
             e_bin(Op::Mul, e_var("x", 32), e_const(2, 32)), "MulOne"},
            {nz::Rule::OrZero, e_bin(Op::Or, e_var("x", 32), e_const(0, 32)),
             e_bin(Op::Or, e_var("x", 32), e_const(3, 32)), "OrZero"},
            {nz::Rule::XorZero, e_bin(Op::Xor, e_var("x", 32), e_const(0, 32)),
             e_bin(Op::Xor, e_var("x", 32), e_const(3, 32)), "XorZero"},
            {nz::Rule::MulZero, e_bin(Op::Mul, e_const(9, 32), e_const(0, 32)),
             e_bin(Op::Mul, e_var("x", 32), e_const(0, 32)), "MulZero"},
            {nz::Rule::AndZero, e_bin(Op::And, e_const(9, 32), e_const(0, 32)),
             e_bin(Op::And, e_var("x", 32), e_const(0, 32)), "AndZero"},
            {nz::Rule::SelectConst, e_select(e_const(1, 1), e_var("t", 32), e_var("f", 32)),
             e_select(e_var("c", 1), e_var("t", 32), e_var("f", 32)), "SelectConst"},
            {nz::Rule::MulPow2ToShl, e_bin(Op::Mul, e_var("x", 32), e_const(8, 32)),
             e_bin(Op::Mul, e_var("x", 32), e_const(3, 32)), "MulPow2ToShl"},
            {nz::Rule::CommutativeSort, e_bin(Op::Add, e_var("z", 32), e_var("a", 32)),
             e_bin(Op::Sub, e_var("z", 32), e_var("a", 32)), "CommutativeSort"},
        };
        bool all_ok = true;
        for (const auto &c : cases) {
            auto good = nz::check(c.rule, c.good);
            auto bad = nz::check(c.rule, c.bad);
            const bool ok = good.holds && !bad.holds && !bad.why.empty();
            all_ok &= ok;
            if (!ok)
                std::cout << "      precondition case failed: " << c.name
                          << " good=" << good.holds << " bad=" << bad.holds
                          << " why='" << bad.why << "'\n";
        }
        check(all_ok, "preconditions: all 11 rules accept a legal instance and "
                      "reject an illegal one with a diagnostic");

        // Named failures carry the reason (width/domain/effect/definedness).
        SemExpr wider; // hand-built: node width 32 but a 64-bit operand
        wider.op = Op::Add;
        wider.width = 32;
        wider.args = {e_var("x", 64), e_const(0, 32)};
        auto pc_wide = nz::check(nz::Rule::AddZero, wider);
        check(!pc_wide.holds && pc_wide.why.find("wider") != std::string::npos,
              "preconditions: a kept operand wider than the node is rejected "
              "('" + pc_wide.why + "')");
        auto pc_undef = nz::check(nz::Rule::MulZero,
                                  e_bin(Op::Mul, e_var("x", 32), e_const(0, 32)));
        check(!pc_undef.holds && pc_undef.why.find("always defined") != std::string::npos,
              "preconditions: MulZero on a possibly-unbound Var is rejected "
              "('" + pc_undef.why + "')");
        auto pc_eff = nz::check(nz::Rule::AddZero,
                                e_bin(Op::Add, e_load(32, e_var("p", 32)), e_const(0, 32)));
        check(!pc_eff.holds && pc_eff.why.find("effect") != std::string::npos,
              "preconditions: AddZero on an effectful node is rejected "
              "('" + pc_eff.why + "')");
        auto pc_w0 = nz::check(nz::Rule::NegToSub, e_unary(Op::Neg, e_var("x", 0)));
        check(!pc_w0.holds && pc_w0.why.find("1..64") != std::string::npos,
              "preconditions: width 0 is outside every rule's domain");

        // Undefinedness witness for the MulZero precondition: an unbound Var
        // makes Mul(x,0) undefined, so folding to 0 would be unsound.
        MachineState st0;
        EvalResult u = eval(e_bin(Op::Mul, e_var("x", 32), e_const(0, 32)), {}, st0);
        check(!u.defined,
              "preconditions: Mul(x_32,0) with unbound x is UNDEFINED, so the "
              "always-defined gate is not vacuous");
    }

    // ======================================================================
    // 6. NON-VACUITY: an unsound mutant rule is rejected.
    // ======================================================================
    {
        // The MUTANT reproduces the pre-W07 canonicalizer: Add(x,0) -> x with NO
        // width check (silently narrowing the node) and NO effect gate.
        auto mutant_add_zero = [](const SemExpr &e) -> SemExpr {
            if (e.op != Op::Add || e.args.size() != 2) return e;
            auto zero = [](const SemExpr &c) {
                return c.op == Op::Const && (static_cast<std::uint64_t>(c.imm) &
                                             mask_of(c.width)) == 0;
            };
            if (zero(e.args[1])) return e.args[0];
            if (zero(e.args[0])) return e.args[1];
            return e;
        };
        auto mutant_canon = [&](const SemExpr &e) -> std::string {
            SemExpr c = e;
            for (auto &a : c.args) a = mutant_add_zero(a);
            return expr_to_sexp(mutant_add_zero(c));
        };

        SemExpr e1 = e_cmp(Op::SLT, e_bin(Op::Add, e_var("x", 8), e_const(0, 32)),
                           e_var("y", 8));
        SemExpr e2 = e_cmp(Op::SLT, e_var("x", 8), e_var("y", 8));
        check(mutant_canon(e1) == mutant_canon(e2),
              "mutant: the unsound rule 'proves' slt(add32(x_8,0),y) == slt(x,y)");
        std::map<std::string, Value> env{{"x", {0x80, 8}}, {"y", {1, 8}}};
        const Ev a = ev(e1, env), b = ev(e2, env);
        check(!same_value(a, b),
              "mutant: the claimed equivalence is FALSE (eval gives " +
                  std::to_string(a.bits) + " vs " + std::to_string(b.bits) + ")");
        check(nz::canonical_sexp(e1) != nz::canonical_sexp(e2),
              "mutant: the real library does NOT derive the false equivalence");
        check(nz::canonical(e1).sexp().find("Zext") != std::string::npos,
              "mutant: the real library restores the width instead of narrowing");

        // A FORGED certificate carrying the mutant's claim must fail replay.
        nz::Certificate forged = nz::normalization_certificate(e1);
        auto mutant_steps = [&]() {
            nz::Certificate c = forged;
            nz::Step st{nz::Rule::AddZero,
                        expr_to_sexp(e_bin(Op::Add, e_var("x", 8), e_const(0, 32))),
                        expr_to_sexp(e_var("x", 8))};
            c.steps = {st};
            c.output = mutant_canon(e1);
            c.output_hash = stable_id(c.output);
            return c;
        }();
        std::string mutant_why;
        const bool mutant_replays = nz::replay(mutant_steps, &mutant_why);
        check(!mutant_replays,
              "mutant: the forged normalization certificate fails replay ('" +
                  mutant_why + "')");

        // Also mutate the commutative rule: ignore the purity gate.
        std::function<SemExpr(const SemExpr &)> mutant_sort =
            [&](const SemExpr &e) -> SemExpr {
            SemExpr c = e;
            for (auto &a : c.args) a = mutant_sort(a);
            if (nz::is_commutative_op(c.op) && c.args.size() == 2 &&
                expr_to_sexp(c.args[1]) < expr_to_sexp(c.args[0]))
                std::swap(c.args[0], c.args[1]);
            return c;
        };
        SemExpr trap_div = e_bin(Op::SDiv, e_const(1, 32), e_const(0, 32));
        SemExpr store5 = e_store(e_var("p", 32), e_const(5, 32));
        SemExpr store_then_trap = e_bin(Op::Add, store5, trap_div);
        SemExpr mutant_sorted = mutant_sort(store_then_trap);
        check(mutant_sorted.args[0].op == Op::SDiv &&
                  mutant_sorted.args[1].op == Op::Store,
              "mutant: the unpurity-gated sort DOES swap a store past a trap");
        MachineState m1, m2;
        std::map<std::string, Value> menv{{"p", {0, 32}}};
        (void)eval(store_then_trap, menv, m1);
        (void)eval(mutant_sorted, menv, m2);
        check(m1.memory.count(0) == 1 && m2.memory.count(0) == 0,
              "mutant: that reordering really changes the observed store "
              "(so the purity gate is not vacuous)");
        check(nz::canonical_sexp(store_then_trap) == expr_to_sexp(store_then_trap),
              "mutant: the real library leaves the effectful order untouched");
    }

    // ======================================================================
    // 7. Replayable normalization certificate.
    // ======================================================================
    {
        SemExpr input = e_bin(Op::Mul, e_unary(Op::Neg, e_var("x", 32)), e_const(1, 32));
        nz::Certificate c = nz::normalization_certificate(input);
        std::string why;
        check(c.steps.size() == 2, "certificate: records 2 rule applications");
        check(nz::replay(c, &why), "certificate: replays successfully ('" + why + "')");
        check(c.output == expr_to_sexp(e_bin(Op::Sub, e_const(0, 32), e_var("x", 32))),
              "certificate: recorded output is the normal form");

        nz::Certificate tampered_out = c;
        tampered_out.output = expr_to_sexp(e_var("x", 32));
        tampered_out.output_hash = stable_id(tampered_out.output);
        std::string why_out;
        const bool out_ok = nz::replay(tampered_out, &why_out);
        check(!out_ok, "certificate: a forged output is rejected ('" + why_out + "')");

        nz::Certificate tampered_step = c;
        tampered_step.steps[0].to = expr_to_sexp(e_var("x", 32));
        std::string why_step;
        const bool step_ok = nz::replay(tampered_step, &why_step);
        check(!step_ok, "certificate: a forged step is rejected ('" + why_step + "')");

        nz::Certificate tampered_hash = c;
        tampered_hash.input_hash ^= 1;
        std::string why_hash;
        const bool hash_ok = nz::replay(tampered_hash, &why_hash);
        check(!hash_ok,
              "certificate: an unbound input hash is rejected ('" + why_hash + "')");

        nz::Certificate tampered_policy = c;
        tampered_policy.policy = "normalize/v2;alg=1";
        std::string why_policy;
        const bool policy_ok = nz::replay(tampered_policy, &why_policy);
        check(!policy_ok,
              "certificate: an unknown policy is rejected ('" + why_policy + "')");

        // A policy round-trips exactly (it is what makes replay unambiguous).
        nz::Options o;
        o.width_coercion = false;
        o.commutative_ops = std::set<Op>{Op::Add, Op::Mul};
        auto back = nz::Options::parse_policy(o.policy());
        check(back.has_value() && back->policy() == o.policy(),
              "certificate: policy string round-trips (coerce/comm preserved)");
    }

    // ======================================================================
    // 8. The synthesis budget is genuinely GLOBAL.
    // ======================================================================
    {
        a07::SynthRequest req;
        // No reflexive candidate exists: Mul is absent from the grammar and 7 is
        // absent from the immediates, so the search can only exhaust.
        req.target = e_bin(Op::Mul, e_var("x", 32), e_const(7, 32));
        req.grammar = {Op::Add, Op::Sub, Op::Const};
        req.immediates = {2, 3, 5};
        req.width = 32;
        req.budget = Budget{2000, 500, 5000, 4};
        const auto ex = a07::synthesize_ex(req, nullptr);
        check(ex.stats.work_units <= req.budget.max_steps,
              "global budget: total work (" + std::to_string(ex.stats.work_units) +
                  ") never exceeds max_steps (2000)");
        check(ex.stats.eval_work > 0,
              "global budget: concrete evaluation is CHARGED to the one ledger "
              "(eval_work=" + std::to_string(ex.stats.eval_work) + ")");
        check(ex.stats.work_units >= ex.stats.eval_work,
              "global budget: eval_work is part of the single work counter");
        check(ex.outcome.status == SynthesisStatus::Exhausted ||
                  ex.outcome.status == SynthesisStatus::Unknown,
              "global budget: the search terminates bounded (no adoption)");

        // A tiny global budget bounds the WHOLE search, generation included.
        a07::SynthRequest tiny = req;
        tiny.budget = Budget{5, 500, 5000, 4};
        const auto tex = a07::synthesize_ex(tiny, nullptr);
        check(tex.stats.work_units <= 5,
              "global budget: tiny max_steps=5 bounds all phases (work=" +
                  std::to_string(tex.stats.work_units) + ")");
        check(tex.outcome.status != SynthesisStatus::Found,
              "global budget: a tiny budget cannot claim a result");

        // Reflexive synthesis still works under a normal budget (no regression).
        a07::SynthRequest ok;
        ok.target = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
        ok.grammar = {Op::Add, Op::Const, Op::Sub};
        ok.immediates = {2, 3};
        ok.width = 32;
        ok.budget = Budget{100000, 100000, 100000, 8};
        const auto oex = a07::synthesize_ex(ok, nullptr);
        check(oex.outcome.status == SynthesisStatus::Found &&
                  a07::verify_synthesis_certificate(oex.outcome, ok.target),
              "global budget: reflexive synthesis still Found + cert verifies");
    }

    // ======================================================================
    // 9. Consumer delegation: same public API, sound rules, one regression.
    // ======================================================================
    {
        Budget budget;
        // A05 canonicalization is delegated (sound rewrites unchanged).
        SemExpr add_zero = e_bin(Op::Add, e_var("x", 32), e_const(0, 32));
        check(expr_to_sexp(a05::canonicalize(add_zero, budget)) == "(Var 32 \"x\")",
              "delegation: a05::canonicalize still normalizes Add_32(x,0) -> x");
        check(expr_to_sexp(a05::canonicalize(e_bin(Op::Mul, e_var("x", 32), e_const(4, 32)),
                                             budget)) ==
                  "(Shl 32 (Var 32 \"x\") (Const 32 2))",
              "delegation: a05 canonicalization still reaches mul-pow2 -> shl");

        // REGRESSION (reported, deliberate): the previously ADOPTED rewrite
        // based on width narrowing is now correctly REJECTED.
        SemExpr e1 = e_cmp(Op::SLT, e_bin(Op::Add, e_var("x", 8), e_const(0, 32)),
                           e_var("y", 8));
        a05::RewriteRule peel;
        peel.name = "slt_add_zero_peel";
        peel.pattern = e_cmp(Op::SLT,
                             e_bin(Op::Add, e_var("$x", 0), e_const(0, 32)),
                             e_var("$y", 0));
        peel.replacement = e_cmp(Op::SLT, e_var("$x", 0), e_var("$y", 0));
        peel.guard = "true";
        a05::RewriteOutcome out = a05::apply(SemanticModel("m", kModelVersion), e1, peel, budget);
        check(out.status == RewriteStatus::Rejected,
              "regression: the narrowing-dependent rewrite is now REJECTED "
              "(honestly conservative, previously wrongly adopted)");
        check(!is_proof_grade(out.certificate.verdict),
              "regression: no proof-grade certificate for the false rewrite");

        // A09 lowering: Neg -> Sub(0,x) still discharged, via the shared rules.
        std::set<Op> comm{Op::Add, Op::Mul, Op::And};
        a09::CanonicalizationResult cw =
            a09::canonicalize(e_unary(Op::Neg, e_var("x", 32)), comm);
        a09::CanonicalizationResult ct =
            a09::canonicalize(e_bin(Op::Sub, e_const(0, 32), e_var("x", 32)), comm);
        bool neg_rule = false;
        for (const auto &r : cw.rules_fired)
            if (r == a09::kRuleNegToSub) neg_rule = true;
        check(cw.sexp == ct.sexp && neg_rule,
              "delegation: a09::canonicalize still fires NegToSub and proves "
              "wneg == neg");
        check(!cw.budget_exceeded, "delegation: a09 normalization is not truncated");

        // A07 hash policy stays hash-compatible (existing certificates bind it).
        check(a07::semantic_hash(e_bin(Op::Add, e_const(2, 32), e_const(3, 32))) ==
                  a07::semantic_hash(e_bin(Op::Add, e_const(3, 32), e_const(2, 32))),
              "delegation: a07 semantic_hash still commutation-invariant");
        check(a07::semantic_hash(e_bin(Op::Add, e_const(2, 32), e_const(3, 32))) !=
                  a07::semantic_hash(e_bin(Op::Sub, e_const(2, 32), e_const(3, 32))),
              "delegation: a07 semantic_hash still distinguishes operators");

        // a07's structural policy does not eliminate (kept for hash stability).
        check(a07::canonical_sexp(e_bin(Op::Add, e_var("x", 32), e_const(0, 32))) ==
                  "(Add 32 (Const 32 0) (Var 32 \"x\"))",
              "delegation: the structural (hash) policy sorts but preserves both "
              "operands (no elimination -> hash stays A07-compatible)");
    }

    std::cout << "=== " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail == 0 ? 0 : 1;
}
