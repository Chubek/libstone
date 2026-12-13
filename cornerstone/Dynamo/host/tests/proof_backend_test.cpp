// W04 standalone test — faithful SMT encoding + real-backend proof discharge.
//
// Compiles and runs in ISOLATION (frozen semantic.hpp + proof_engine.hpp only):
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/proof_backend_test.cpp -o /tmp/proof_backend_test
//   /tmp/proof_backend_test
//
// What is asserted (normative source: docs/17-bitvector-semantics.md):
//   §3 comparisons compare at the OPERAND width, never at the 1-bit result;
//   §4 sext is a REAL sign extension from the source width;
//   §5 shift amounts SATURATE at the operation width, as an explicit `ite`
//      (shl/lshr -> 0, ashr -> sign fill), and Select is true iff NON-ZERO;
//   §6 udiv/urem/sdiv/srem TRAP on a zero divisor, so the encoder emits an
//      explicit definedness condition instead of a total (unsound) term;
//   §7 effectful/state/undefined constructs are REJECTED explicitly;
//   §10 `proved` requires a real discharge — a mock/unknown/timeout/sat never.
//
// If `z3` (or `cvc5`) is on PATH, one small pure obligation is discharged for
// REAL and the test says so; otherwise that section reports an honest skip
// (never a fake proof).
#include <dynamo/proof_engine.hpp>

#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <unistd.h> // getpid() for unique temporary scripts
#include <sys/wait.h>

using dynamo::sem::Budget;
using dynamo::sem::Certificate;
using dynamo::sem::Op;
using dynamo::sem::SemExpr;
using dynamo::sem::Verdict;
using dynamo::sem::e_bin;
using dynamo::sem::e_call;
using dynamo::sem::e_cmp;
using dynamo::sem::e_const;
using dynamo::sem::e_conv;
using dynamo::sem::e_freeze;
using dynamo::sem::e_load;
using dynamo::sem::e_parallel;
using dynamo::sem::e_poison;
using dynamo::sem::e_select;
using dynamo::sem::e_seq;
using dynamo::sem::e_state_read;
using dynamo::sem::e_state_write;
using dynamo::sem::e_store;
using dynamo::sem::e_trap;
using dynamo::sem::e_undef;
using dynamo::sem::e_unary;
using dynamo::sem::e_var;
using dynamo::sem::expr_to_sexp;
using dynamo::sem::is_proof_grade;
using dynamo::sem::to_string;
using namespace dynamo::sem::a06;

static int g_fail = 0;
static int g_checks = 0;
static int g_skips = 0;

static void check(bool cond, const std::string &label) {
    ++g_checks;
    if (cond) {
        std::cout << "PASS: " << label << "\n";
    } else {
        std::cout << "FAIL: " << label << "\n";
        ++g_fail;
    }
}

static void note(const std::string &text) { std::cout << "  . " << text << "\n"; }

static bool has(const std::string &s, const std::string &needle) {
    return s.find(needle) != std::string::npos;
}

// A hand-built comparison node with an explicit (non-1-bit) result width, to
// prove the predicate is returned at the node's declared width.
static SemExpr cmp_with_width(Op op, SemExpr a, SemExpr b, unsigned w) {
    SemExpr e;
    e.op = op;
    e.width = w;
    e.args = {std::move(a), std::move(b)};
    return e;
}

// ---------------------------------------------------------------------------
// §2/§3/§4/§5 — the term encoder follows the normative semantics
// ---------------------------------------------------------------------------
static void test_comparisons_operand_width() {
    std::cout << "== §3 comparisons at the OPERAND width ==\n";

    // Regression (historical defect): eq_i32(2,4) masked operands to the 1-bit
    // predicate width and reported EQUAL. The term must compare 32-bit values.
    const SemExpr eq = e_cmp(Op::Eq, e_var("x", 32), e_const(4, 32));
    const std::string t = to_smtlib2(eq);
    std::cout << "  eq(x:32, 4:32) = " << t << "\n";
    check(has(t, "(= v_x (_ bv4 32))"),
          "eq_i32 compares at 32 bits: contains (= v_x (_ bv4 32))");
    check(!has(t, "(_ bv4 1)"),
          "eq_i32 does NOT truncate the constant to the 1-bit result width");
    check(has(t, "(_ bv1 1)") && has(t, "(_ bv0 1)"),
          "eq_i32 predicate is encoded as 1/0 at the node width");

    // Signed comparison at 32 bits (no low-bit truncation).
    const SemExpr slt = e_cmp(Op::SLT, e_var("a", 32), e_var("b", 32));
    check(has(to_smtlib2(slt), "(bvslt v_a v_b)"),
          "slt_i32 encodes (bvslt v_a v_b) at 32 bits");

    // Mixed operand widths compare at max(8, 32) = 32.
    const SemExpr mixed = e_cmp(Op::ULT, e_var("x", 8), e_var("y", 32));
    const std::string mt = to_smtlib2(mixed);
    check(has(mt, "(bvult ((_ zero_extend 24) v_x) v_y)"),
          "mixed-width ult compares at the wider operand width (32)");

    // A comparison whose declared result width is 2 returns 1/0 at width 2.
    const std::string w2 =
        to_smtlib2(cmp_with_width(Op::Eq, e_var("x", 32), e_const(4, 32), 2));
    check(has(w2, "(_ bv1 2)") && has(w2, "(_ bv0 2)"),
          "comparison predicate honours the node's declared result width (2)");

    // ne uses distinct.
    check(has(to_smtlib2(e_cmp(Op::Ne, e_var("x", 32), e_var("y", 32))),
              "(distinct v_x v_y)"),
          "ne encodes as (distinct ...) at the operand width");
}

static void test_sign_extension() {
    std::cout << "== §4 real sign extension / zero extension ==\n";

    const SemExpr sext = e_conv(Op::Sext, 16, e_var("x", 8));
    const std::string st = to_smtlib2(sext);
    std::cout << "  sext8->16 = " << st << "\n";
    check(has(st, "((_ sign_extend 8) v_x)"),
          "sext8->16 is a REAL sign extension (sign_extend 8)");
    check(!has(st, "zero_extend"), "sext8->16 is not a reinterpretation");

    const SemExpr zext = e_conv(Op::Zext, 16, e_var("x", 8));
    const std::string zt = to_smtlib2(zext);
    check(has(zt, "((_ zero_extend 8) v_x)") && !has(zt, "sign_extend"),
          "zext8->16 is a zero extension, not a sign extension");

    // Narrowing sext keeps the low destination bits (= sign-extend then mask).
    const std::string narrow =
        to_smtlib2(e_conv(Op::Sext, 8, e_var("x", 16)));
    check(has(narrow, "((_ extract 7 0) v_x)"),
          "sext16->8 keeps the low 8 bits ((_ extract 7 0))");

    const std::string trunc =
        to_smtlib2(e_conv(Op::Trunc, 8, e_var("x", 16)));
    check(has(trunc, "((_ extract 7 0) v_x)"),
          "trunc16->8 keeps the low 8 bits");
}

static void test_saturating_shifts() {
    std::cout << "== §5 saturating shift amount via explicit ite ==\n";

    const std::string shl =
        to_smtlib2(e_bin(Op::Shl, e_var("x", 32), e_var("s", 32)));
    std::cout << "  shl32 = " << shl << "\n";
    check(has(shl, "(ite (bvuge v_s (_ bv32 32))"),
          "shl32 emits an explicit saturation test (bvuge s 32)");
    check(has(shl, "(_ bv0 32) (bvshl v_x v_s)"),
          "shl32 saturates to 0 and otherwise shifts (bvshl)");

    const std::string lshr =
        to_smtlib2(e_bin(Op::LShr, e_var("x", 32), e_var("s", 32)));
    check(has(lshr, "(ite (bvuge v_s (_ bv32 32))") &&
              has(lshr, "(_ bv0 32) (bvlshr v_x v_s)"),
          "lshr32 saturates to 0 via ite, else bvlshr");

    const std::string ashr =
        to_smtlib2(e_bin(Op::AShr, e_var("x", 32), e_var("s", 32)));
    std::cout << "  ashr32 = " << ashr << "\n";
    check(has(ashr, "(ite (bvuge v_s (_ bv32 32))"),
          "ashr32 emits an explicit saturation test");
    check(has(ashr, "((_ extract 31 31) v_x)"),
          "ashr32 saturation uses the SIGN BIT of the shifted value");
    check(has(ashr, "(_ bv4294967295 32)"),
          "ashr32 saturates a negative value to all ones");
    check(has(ashr, "(bvashr v_x v_s)"),
          "ashr32 otherwise performs bvashr");

    // The saturation threshold is the operation width, not a constant 32/64.
    const std::string shl8 =
        to_smtlib2(e_bin(Op::Shl, e_var("x", 8), e_var("s", 8)));
    check(has(shl8, "(ite (bvuge v_s (_ bv8 8))"),
          "shl8 saturates at its own width (bvuge s 8)");
    check(has(shl8, "(bvshl v_x v_s)"), "shl8 performs a real 8-bit shift");
}

static void test_select_nonzero() {
    std::cout << "== §7 Select condition is true iff NON-ZERO ==\n";

    const std::string sel =
        to_smtlib2(e_select(e_var("c", 32), e_var("t", 32), e_var("f", 32)));
    std::cout << "  select(c:32,t,f) = " << sel << "\n";
    check(has(sel, "(distinct v_c (_ bv0 32))"),
          "Select tests the condition against zero at ITS width (not = 1)");
    check(!has(sel, "(= v_c (_ bv1 32))"),
          "Select no longer (wrongly) requires the condition to equal 1");

    const std::string sel1 =
        to_smtlib2(e_select(e_var("c", 1), e_var("t", 32), e_var("f", 32)));
    check(has(sel1, "(distinct v_c (_ bv0 1))"),
          "1-bit Select tests non-zero at width 1");
}

static void test_modular_widths() {
    std::cout << "== §2 modular widths ==\n";

    // Operands are coerced to the node's result width (max of the two).
    const std::string t =
        to_smtlib2(e_bin(Op::Add, e_var("x", 8), e_var("y", 16)));
    std::cout << "  add(i8,i16) = " << t << "\n";
    check(has(t, "(bvadd ((_ zero_extend 8) v_x) v_y)"),
          "add(i8,i16) zero-extends the narrow operand to 16 bits");
    check(has(to_smtlib2(e_bin(Op::Add, e_var("x", 16), e_var("y", 8))),
              "(bvadd v_x ((_ zero_extend 8) v_y))"),
          "add(i16,i8) zero-extends the narrow operand to 16 bits");

    // Literals are masked to the node width (modular, no sign confusion).
    check(has(to_smtlib2(e_const(0x1FF, 8)), "(_ bv255 8)"),
          "const 0x1FF at width 8 is masked to (_ bv255 8)");
    check(has(to_smtlib2(e_const(-1, 4)), "(_ bv15 4)"),
          "const -1 at width 4 is the modular pattern (_ bv15 4)");

    // Widths outside the canonical model range are refused, never encoded.
    check(!supported_for_smt(e_bin(Op::Add, e_var("x", 8),
                                   e_conv(Op::Zext, 65, e_var("y", 8)))),
          "width 65 is rejected (docs/17 §1: 1..64), never encoded");
}

// ---------------------------------------------------------------------------
// §6 — division/remainder: explicit definedness (trap) condition
// ---------------------------------------------------------------------------
static void test_division_definedness() {
    std::cout << "== §6 division/remainder traps become definedness conditions ==\n";

    const SemExpr udiv = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
    // The legacy TOTAL-term contract is unchanged: a trap cannot be a term.
    check(!supported_for_smt(udiv),
          "supported_for_smt(udiv) is still false (total terms cannot trap)");
    {
        bool threw = false;
        std::string what;
        try {
            (void)to_smtlib2(udiv);
        } catch (const UnsupportedSemantics &ex) {
            threw = true;
            what = ex.what();
        }
        check(threw && has(what, "zero divisor"),
              "to_smtlib2(udiv) still refuses explicitly (zero divisor)");
    }

    // The faithful encoding emits BOTH halves.
    check(supported_for_smt_conditional(udiv),
          "supported_for_smt_conditional(udiv) is true");
    const EncodedTerm u = encode_term(udiv);
    std::cout << "  udiv value    = " << u.value << "\n";
    std::cout << "  udiv defined  = " << u.defined << "\n";
    check(has(u.value, "(bvudiv v_x v_y)"), "udiv value uses bvudiv");
    check(u.defined == "(distinct v_y (_ bv0 32))",
          "udiv defined == (distinct v_y (_ bv0 32)) (explicit trap condition)");
    check(u.conditional(), "udiv is conditional (not unconditionally total)");

    const EncodedTerm ur = encode_term(e_bin(Op::URem, e_var("x", 32),
                                             e_var("y", 32)));
    check(has(ur.value, "(bvurem v_x v_y)") &&
              ur.defined == "(distinct v_y (_ bv0 32))",
          "urem value bvurem + the same non-zero divisor condition");

    const EncodedTerm sd = encode_term(e_bin(Op::SDiv, e_var("x", 32),
                                             e_var("y", 32)));
    check(has(sd.value, "(bvsdiv v_x v_y)") &&
              sd.defined == "(distinct v_y (_ bv0 32))",
          "sdiv value bvsdiv + non-zero divisor condition");
    // docs/17 §6: sdiv(min,-1) == min and srem(min,-1) == 0 are DEFINED and are
    // exactly the SMT-LIB bvsdiv/bvsrem two's-complement results, so no extra
    // guard is added for the overflow case.
    const EncodedTerm sr = encode_term(e_bin(Op::SRem, e_var("x", 32),
                                             e_var("y", 32)));
    check(has(sr.value, "(bvsrem v_x v_y)") &&
              sr.defined == "(distinct v_y (_ bv0 32))",
          "srem value bvsrem + non-zero divisor condition");

    // The guard observes the divisor AT THE OPERATION WIDTH (the node width,
    // docs/17 §2: operands are masked/coerced to the operation width first).
    const EncodedTerm d8 = encode_term(e_bin(Op::UDiv, e_var("x", 8),
                                             e_var("y", 16)));
    std::cout << "  udiv(i8,i16) value   = " << d8.value << "\n";
    std::cout << "  udiv(i8,i16) defined = " << d8.defined << "\n";
    check(has(d8.value, "(bvudiv ((_ zero_extend 8) v_x) v_y)") &&
              d8.defined == "(distinct v_y (_ bv0 16))",
          "div value/guard use the operands coerced to the operation width");

    // Definedness is PATH-CONDITIONAL: a division in an untaken Select branch
    // does not constrain the other branch (no over-strong global guard).
    const EncodedTerm sel_div =
        encode_term(e_select(e_var("c", 1),
                             e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32)),
                             e_const(0, 32)));
    std::cout << "  select(c, x/y, 0) defined = " << sel_div.defined << "\n";
    check(has(sel_div.defined, "(ite (distinct v_c (_ bv0 1))") &&
              has(sel_div.defined, "(distinct v_y (_ bv0 32))") &&
              has(sel_div.defined, " true)"),
          "definedness of a division is guarded by its own Select path");

    // Nested division multiplies the conditions.
    const EncodedTerm nest =
        encode_term(e_bin(Op::UDiv,
                          e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32)),
                          e_var("z", 32)));
    check(has(nest.defined, "(distinct v_y (_ bv0 32))") &&
              has(nest.defined, "(distinct v_z (_ bv0 32))"),
          "nested divisions conjoin every non-zero divisor condition");
}

// ---------------------------------------------------------------------------
// §7 — unsupported constructs yield an explicit conservative outcome
// ---------------------------------------------------------------------------
static void test_unsupported_is_explicit() {
    std::cout << "== §7 effect/state/undefined constructs are rejected explicitly ==\n";

    struct Case {
        std::string name;
        SemExpr expr;
    };
    const std::vector<Case> cases = {
        {"Store", e_store(e_var("p", 64), e_const(1, 8))},
        {"StateRead", e_state_read("s", 32)},
        {"StateWrite", e_state_write("s", e_const(1, 32))},
        {"Seq", e_seq({e_bin(Op::Add, e_const(1, 32), e_const(2, 32)),
                       e_bin(Op::Add, e_const(3, 32), e_const(4, 32))})},
        {"Parallel", e_parallel({e_const(1, 32), e_const(2, 32)})},
        {"Trap", e_trap()},
        {"Undef", e_undef(32)},
        {"Poison", e_poison(32)},
        {"Freeze", e_freeze(e_undef(32))},
        {"Call", e_call("f", {e_const(1, 32)})},
        {"Load16", e_load(16, e_var("p", 64))},
    };
    for (const auto &c : cases) {
        bool threw = false;
        std::string what;
        try {
            (void)encode_term(c.expr);
        } catch (const UnsupportedSemantics &ex) {
            threw = true;
            what = ex.what();
        }
        check(threw && !what.empty(),
              c.name + " : encode_term throws UnsupportedSemantics with a reason");
        check(!supported_for_smt_conditional(c.expr),
              c.name + " : supported_for_smt_conditional == false");

        // ... and a discharge attempt is an explicit Inconclusive, never a proof.
        // The statement expression is used AS-IS (never substituted), so the
        // encoder must reject it and the discharge must be Inconclusive.
        Obligation o;
        o.name = "unsupported-" + c.name;
        o.lhs = c.expr;
        o.rhs = e_const(0, 32);
        o.expect = "unsat";
        SolverBackend real;
        real.name = "test-real";
        real.kind = BackendKind::Real;
        real.run = [](const std::string &) {
            // If this is ever called for a rejected obligation, that is a bug.
            return BackendReply{"unsat", "", ""};
        };
        const DischargeResult r = discharge_obligation(o, real, Budget{});
        check(r.outcome == OutcomeKind::Inconclusive &&
                  r.verdict == Verdict::Unknown && !is_proof_grade(r.verdict) &&
                  !r.unsupported_reason.empty() && !authorized_as_proof(r),
              c.name + " : discharge is Inconclusive/Unknown, never proved");
    }

    // Loads of exactly 8 bits ARE faithfully modellable, with memory declared.
    const SemExpr load8 = e_load(8, e_var("p", 64));
    check(supported_for_smt_conditional(load8),
          "8-bit Load is supported (zero-initialised arbitrary pre-state array)");
    Obligation lo;
    lo.name = "load8";
    lo.lhs = load8;
    lo.rhs = e_load(8, e_var("p", 64));
    lo.expect = "unsat";
    const ConditionalScript ls = obligation_to_smtlib2_conditional(lo);
    check(has(ls.script, "(set-logic QF_AUFBV)"),
          "a Load obligation selects the QF_AUFBV logic");
    check(has(ls.script, "(declare-const |dynamo_mem| (Array (_ BitVec 64) "
                         "(_ BitVec 8)))"),
          "the memory array is declared for a Load obligation");
}

// ---------------------------------------------------------------------------
// Obligation script structure: conditional vs legacy (byte-identical) form
// ---------------------------------------------------------------------------
static void test_script_structure() {
    std::cout << "== obligation script structure ==\n";

    // Unconditional: the conditional builder must reproduce the legacy script
    // byte for byte (no behaviour change for total expressions).
    Obligation pureo;
    pureo.name = "pure-parity";
    pureo.lhs = e_bin(Op::Add, e_var("x", 32), e_const(5, 32));
    pureo.rhs = e_bin(Op::Add, e_const(5, 32), e_var("x", 32));
    pureo.expect = "unsat";
    pureo.assumptions = {"(bvuge v_x (_ bv0 32))"};
    const ConditionalScript pure = obligation_to_smtlib2_conditional(pureo);
    check(!pure.conditional, "a total expression produces no definedness guard");
    check(pure.script == obligation_to_smtlib2(pureo),
          "unconditional script is byte-identical to obligation_to_smtlib2()");

    // Conditional: guards are conjoined into the asserted goal.
    Obligation divo;
    divo.name = "div-cond";
    divo.lhs = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
    divo.rhs = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
    divo.expect = "unsat";
    const ConditionalScript cs = obligation_to_smtlib2_conditional(divo);
    std::cout << "  ---- conditional script ----\n" << cs.script
              << "  ---------------------------\n";
    check(cs.conditional, "a division obligation is conditional");
    check(has(cs.script, "(assert (and (distinct v_y (_ bv0 32)) "
                         "(distinct v_y (_ bv0 32)) (not (= "),
          "conditional goal conjoins BOTH definedness conditions with the "
          "negated goal");    // SMT-LIB command order: set-logic before declare-const before assert.
    const auto ps = cs.script.find("(set-logic");
    const auto pd = cs.script.find("(declare-const");
    const auto pa = cs.script.find("(assert");
    const auto pc = cs.script.find("(check-sat)");
    check(ps < pd && pd < pa && pa < pc,
          "command order is set-logic, declare-const, assert, check-sat");

    // expect:sat keeps the witness-search shape (and never becomes validity).
    divo.expect = "sat";
    const ConditionalScript css = obligation_to_smtlib2_conditional(divo);
    check(!has(css.script, "(not (= "),
          "expect:sat asserts the goal itself, not its negation");

    // Definedness/trap agreement is a separate obligation.
    divo.expect = "unsat";
    const std::string agree = definedness_agreement_to_smtlib2(divo);
    std::cout << "  ---- agreement script ----\n" << agree
              << "  -------------------------\n";
    check(has(agree, "(assert (distinct (distinct v_y (_ bv0 32)) "
                     "(distinct v_y (_ bv0 32))))"),
          "agreement obligation asserts the two definedness predicates differ");
}

// ---------------------------------------------------------------------------
// Backend gating: only a real "unsat" for an expected-unsat obligation proves
// ---------------------------------------------------------------------------
static SolverBackend mock_backend(const std::string &token,
                                  const std::string &model = "") {
    SolverBackend b;
    b.name = "mock-solver";
    b.kind = BackendKind::Mock;
    b.run = [token, model](const std::string &script) {
        BackendReply r;
        r.token = token;
        r.model = model;
        r.note = "mock backend; the script must still be a real script";
        if (script.find("(check-sat)") == std::string::npos) r.token = "error";
        return r;
    };
    return b;
}

static SolverBackend real_backend(const std::string &token,
                                  const std::string &model = "") {
    SolverBackend b;
    b.name = "declared-real-solver";
    b.kind = BackendKind::Real;
    b.run = [token, model](const std::string &script) {
        BackendReply r;
        r.token = token;
        r.model = model;
        if (script.find("(check-sat)") == std::string::npos) r.token = "error";
        return r;
    };
    return b;
}

static Obligation pure_obligation() {
    Obligation o;
    o.name = "pure";
    o.lhs = e_bin(Op::Add, e_var("x", 32), e_const(0, 32));
    o.rhs = e_var("x", 32);
    o.expect = "unsat";
    return o;
}

static void test_backend_gating() {
    std::cout << "== backend gating: mock/unknown/timeout/sat never prove ==\n";

    // (a) A MOCK backend answering "unsat" can never authorize a proof.
    {
        const DischargeResult r =
            discharge_obligation(pure_obligation(), mock_backend("unsat"), Budget{});
        std::cout << "  mock 'unsat' -> " << outcome_name(r.outcome) << " / "
                  << to_string(r.verdict) << "\n";
        check(r.token == "unsat", "the mock's raw token is still recorded");
        check(r.outcome == OutcomeKind::Inconclusive,
              "mock 'unsat' -> Inconclusive (a mock is not a real solver)");
        check(r.verdict == Verdict::Unknown && !is_proof_grade(r.verdict),
              "mock 'unsat' -> Verdict Unknown (never proved)");
        check(!authorized_as_proof(r),
              "mock 'unsat' is NOT authorized as a proof");
        check(!certificate_is_proof_grade(r.certificate),
              "mock 'unsat' carries no proof-grade certificate");
    }

    // (b) No backend bound at all -> Inconclusive.
    {
        SolverBackend none;
        const DischargeResult r = discharge_obligation(pure_obligation(), none, Budget{});
        check(r.outcome == OutcomeKind::Inconclusive &&
                  !authorized_as_proof(r),
              "no backend -> Inconclusive, never proved");
    }

    // (c) Real backend, but the solver is inconclusive.
    for (const std::string tok : {"unknown", "timeout", "error", ""}) {
        const DischargeResult r =
            discharge_obligation(pure_obligation(), real_backend(tok), Budget{});
        check(r.outcome == OutcomeKind::Inconclusive &&
                  r.verdict == Verdict::Unknown && !authorized_as_proof(r),
              "real backend '" + tok + "' -> Inconclusive/Unknown, never proved");
    }

    // (d) Real backend, non-token "reason": not accepted as a solver answer.
    for (const std::string bogus : {"proved", "unsat (trust me)", "UNSAT", "1"}) {
        const DischargeResult r =
            discharge_obligation(pure_obligation(), real_backend(bogus), Budget{});
        check(r.outcome == OutcomeKind::Inconclusive &&
                  r.verdict == Verdict::Unknown && !authorized_as_proof(r),
              "non-token answer '" + bogus +
                  "' is NOT accepted as a check-sat result");
    }

    // (e) Real backend, sat for an expected-unsat obligation -> counterexample.
    {
        const DischargeResult r = discharge_obligation(
            pure_obligation(), real_backend("sat", "x = 1"), Budget{});
        std::cout << "  real 'sat' -> " << outcome_name(r.outcome) << "\n";
        check(r.outcome == OutcomeKind::Counterexample,
              "real 'sat' on expect:unsat -> Counterexample");
        check(r.verdict == Verdict::Disproved && !authorized_as_proof(r),
              "a counterexample is never a proof");
        check(r.model == "x = 1", "the counterexample model text is preserved");
    }

    // (f) Real backend, unsat, unconditional -> the ONLY proof category.
    {
        const DischargeResult r = discharge_obligation(
            pure_obligation(), real_backend("unsat"), Budget{});
        std::cout << "  real 'unsat' -> " << outcome_name(r.outcome) << " / "
                  << to_string(r.verdict) << "\n";
        check(r.outcome == OutcomeKind::ProvedValidity,
              "real 'unsat' on expect:unsat -> ProvedValidity");
        check(r.verdict == Verdict::Proved, "verdict is Proved (via classify_check)");
        check(authorized_as_proof(r), "authorized_as_proof() == true (the only case)");
        check(r.certificate.independently_checkable() &&
                  certificate_is_proof_grade(r.certificate),
              "the proof carries an independently checkable certificate");
        check(has(r.certificate.subject, "smt-discharge:"),
              "the certificate is bound to the discharged SMT script");
        check(has(r.detail, "real"), "the detail names the real-backend discharge");

        // Tampering with the certificate revokes authorization.
        DischargeResult tampered = r;
        tampered.certificate.evidence = "deadbeef";
        check(!authorized_as_proof(tampered),
              "a tampered certificate revokes authorization");
    }

    // (g) Declared assumptions -> conditional, never an unconditional proof.
    {
        Obligation o = pure_obligation();
        o.assumptions = {"(bvuge v_x (_ bv0 32))"};
        const DischargeResult r =
            discharge_obligation(o, real_backend("unsat"), Budget{});
        check(r.outcome == OutcomeKind::ConditionalValidity &&
                  r.verdict == Verdict::TrustedAssumption,
              "real 'unsat' under assumptions -> ConditionalValidity/"
              "TrustedAssumption");
        check(!authorized_as_proof(r),
              "a conditional discharge is NOT authorized as a proof");
    }

    // (h) Definedness conditions -> conditional (equivalence only where both
    //     sides are defined), never an unconditional proof.
    {
        Obligation o;
        o.name = "div";
        o.lhs = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
        o.rhs = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
        o.expect = "unsat";
        const DischargeResult r =
            discharge_obligation(o, real_backend("unsat"), Budget{});
        check(r.outcome == OutcomeKind::ConditionalValidity &&
                  r.verdict == Verdict::Conditional,
              "real 'unsat' with definedness guards -> ConditionalValidity/"
              "Conditional");
        check(r.used_definedness_conditions,
              "the result records that definedness conditions were used");
        check(!authorized_as_proof(r),
              "definedness-conditional equivalence is NOT a proof");
    }

    // (i) expect:sat is a witness search; never validity, never a proof.
    {
        Obligation o = pure_obligation();
        o.expect = "sat";
        const DischargeResult sat =
            discharge_obligation(o, real_backend("sat", "x = 0"), Budget{});
        check(sat.outcome == OutcomeKind::SatisfiabilityWitness,
              "expect:sat + real sat -> SatisfiabilityWitness");
        check(sat.verdict == Verdict::Disproved && !authorized_as_proof(sat),
              "a satisfiability witness is never a validity proof");
        const DischargeResult unsat =
            discharge_obligation(o, real_backend("unsat"), Budget{});
        check(unsat.outcome == OutcomeKind::NoWitness &&
                  !authorized_as_proof(unsat),
              "expect:sat + real unsat -> NoWitness, never a proof");
    }

    // (j) Malformed obligation / exhausted budget -> explicit refusal.
    {
        Obligation o = pure_obligation();
        o.expect = "maybe";
        const DischargeResult r =
            discharge_obligation(o, real_backend("unsat"), Budget{});
        check(r.outcome == OutcomeKind::Malformed &&
                  r.verdict == Verdict::Error && !authorized_as_proof(r),
              "expect:'maybe' -> Malformed/Error, never proved");

        Budget tiny;
        tiny.max_nodes = 2;
        const DischargeResult b =
            discharge_obligation(pure_obligation(), real_backend("unsat"), tiny);
        check(b.outcome == OutcomeKind::Inconclusive && !authorized_as_proof(b),
              "an expression over budget.max_nodes is refused (Inconclusive)");
    }

    // (k) A crashing backend proves nothing.
    {
        SolverBackend boom;
        boom.name = "crashy";
        boom.kind = BackendKind::Real;
        boom.run = [](const std::string &) -> BackendReply {
            throw std::runtime_error("solver crashed");
        };
        const DischargeResult r =
            discharge_obligation(pure_obligation(), boom, Budget{});
        check(r.outcome == OutcomeKind::Inconclusive &&
                  r.verdict == Verdict::Unknown && !authorized_as_proof(r),
              "a backend that throws -> Inconclusive, never proved");
    }
}

// ---------------------------------------------------------------------------
// REAL backend: discharge through an actual z3/cvc5 process, honestly
// ---------------------------------------------------------------------------
struct ProcessResult {
    std::string output;
    bool success = false;
};

static ProcessResult run_process(const std::string &cmd) {
    ProcessResult result;
    FILE *p = ::popen(cmd.c_str(), "r");
    if (!p) return result;
    char buf[512];
    while (std::fgets(buf, sizeof buf, p)) result.output += buf;
    const int status = ::pclose(p);
    result.success = status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    return result;
}

static bool is_solver_version(const ProcessResult &result) {
    return result.success && (has(result.output, "Z3") || has(result.output, "z3") ||
                              has(result.output, "cvc5") || has(result.output, "CVC5"));
}

// Extract the first line that is exactly a check-sat answer.
static std::string first_solver_token(const std::string &text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t j = text.find('\n', i);
        std::string line = text.substr(i, j == std::string::npos ? j : j - i);
        while (!line.empty() &&
               (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        if (line == "sat" || line == "unsat" || line == "unknown") return line;
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return "error";
}

static std::string process_solver_token(const ProcessResult &result) {
    return result.success ? first_solver_token(result.output) : "error";
}

static BackendFn make_process_backend(const std::string &exe,
                                      bool *last_ok = nullptr) {
    return [exe, last_ok](const std::string &script) -> BackendReply {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path(ec);
        static unsigned counter = 0;
        const fs::path file =
            dir / ("dynamo_w04_" + std::to_string(::getpid()) + "_" +
                   std::to_string(counter++) + ".smt2");
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << script;
        }
        const std::string cmd = exe + (exe == "cvc5" ? " --lang smt2 '" : " -smt2 '") +
                                file.string() + "' 2>&1";
        const ProcessResult process = run_process(cmd);
        fs::remove(file, ec);
        BackendReply r;
        r.token = process_solver_token(process);
        r.note = process.output;
        if (last_ok) *last_ok = (r.token != "error");
        // A real solver can also print a model; we only rely on the token.
        return r;
    };
}

static void test_real_backend() {
    std::cout << "== real backend (z3/cvc5 if installed) ==\n";

    const ProcessResult missing = run_process(
        "printf 'z3: command not found\\n'; exit 127");
    check(!is_solver_version(missing),
          "a failed version command mentioning z3 is not a solver");
    const ProcessResult failed_answer = run_process("printf 'unsat\\n'; exit 1");
    check(process_solver_token(failed_answer) == "error",
          "a failed solver process cannot supply an unsat discharge");

    std::string exe;
    std::string version;
    for (const std::string cand : {"z3", "cvc5"}) {
        const ProcessResult v = run_process(cand + " --version 2>&1");
        if (is_solver_version(v)) {
            exe = cand;
            version = v.output;
            break;
        }
    }
    if (exe.empty()) {
        ++g_skips;
        note("REAL BACKEND: no z3/cvc5 on PATH -- skipped. NO proof is claimed "
             "here; every proved verdict in this test came from the gated "
             "mock/declared-real hooks above and was NOT treated as proof "
             "unless the backend was declared Real.");
        return;
    }
    {
        std::string first = version;
        const auto nl = first.find('\n');
        if (nl != std::string::npos) first.resize(nl);
        note("REAL BACKEND: " + exe + " (" + first + ")");
    }

    bool ok = false;
    SolverBackend b;
    b.name = exe;
    b.kind = BackendKind::Real;
    b.run = make_process_backend(exe, &ok);

    // (1) A genuinely valid obligation: x + 0 == x. The negated goal is unsat,
    //     which is the only outcome that authorizes a proof.
    {
        const DischargeResult r = discharge_equivalence(
            e_bin(Op::Add, e_var("x", 32), e_const(0, 32)), e_var("x", 32), b,
            Budget{});
        std::cout << "  " << exe << " (x+0 == x): token='" << r.token
                  << "' outcome=" << outcome_name(r.outcome)
                  << " verdict=" << to_string(r.verdict) << "\n";
        check(r.token == "unsat",
              std::string("REAL ") + exe + " returned unsat for (x+0 != x)");
        check(r.outcome == OutcomeKind::ProvedValidity &&
                  authorized_as_proof(r),
              std::string("REAL ") + exe +
                  " discharge authorizes the proof of x+0 == x");
        check(has(r.script, "(set-logic QF_BV)"),
              "the discharged script really is the QF_BV encoding");
    }

    // (2) A genuinely invalid obligation: x + 1 == x. The negated goal is sat,
    //     so the solver must produce a counterexample, never a proof.
    {
        const DischargeResult r = discharge_equivalence(
            e_bin(Op::Add, e_var("x", 32), e_const(1, 32)), e_var("x", 32), b,
            Budget{});
        std::cout << "  " << exe << " (x+1 == x): token='" << r.token
                  << "' outcome=" << outcome_name(r.outcome) << "\n";
        check(r.token == "sat", std::string("REAL ") + exe +
                                    " returned sat for (x+1 != x)");
        check(r.outcome == OutcomeKind::Counterexample && !authorized_as_proof(r),
              std::string("REAL ") + exe +
                  " refutes x+1 == x (counterexample, never proved)");
    }

    // (3) The definedness-conditional script must also be accepted by the real
    //     solver, and must still be reported as Conditional, not proved.
    {        Obligation o;
        o.name = "real-div";
        o.lhs = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
        o.rhs = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
        o.expect = "unsat";
        const DischargeResult r = discharge_obligation(o, b, Budget{});
        std::cout << "  " << exe << " (x/y conditional): token='" << r.token
                  << "' outcome=" << outcome_name(r.outcome) << "\n";
        check(r.token == "unsat",
              std::string("REAL ") + exe +
                  " accepts and discharges the guarded division script");
        check(r.outcome == OutcomeKind::ConditionalValidity &&
                  !authorized_as_proof(r),
              std::string("REAL ") + exe +
                  " discharge of a guarded script stays Conditional (not a "
                  "proof)");

        // The separate trap-agreement obligation is unsat here (same guards).
        const std::string agree = definedness_agreement_to_smtlib2(o);
        check(has(agree, "(check-sat)") && has(agree, "(assert (distinct "),
              "trap-agreement obligation is a complete script");
    }

    // (4) DIFFERENTIAL CHECK against the frozen canonical evaluator. For a
    //     CLOSED expression the encoded SMT term must be provably equal to the
    //     value docs/17's evaluator produces; the solver deciding `unsat` for
    //     (= encoded canonical-value) is a real cross-check of the encoder (the
    //     encoder never calls eval to build the term; eval only supplies the
    //     expected constant here).
    auto differential = [&](const std::string &label, const SemExpr &expr) {
        dynamo::sem::MachineState st;
        const std::map<std::string, dynamo::sem::Value> env;
        const auto er = dynamo::sem::eval(expr, env, st);
        if (!er.defined || st.trapped) {
            ++g_skips;
            note(label + ": undefined/trapping under canonical eval; no value "
                        "to compare (the guard case covers it)");
            return;
        }
        const DischargeResult r = discharge_equivalence(
            expr, e_const(static_cast<long long>(er.value.bits), er.value.width),
            b, Budget{});
        const std::string expect =
            label + " == " + std::to_string(er.value.bits) + " (w=" +
            std::to_string(er.value.width) + ")";
        std::cout << "  " << exe << " " << expect << ": token='" << r.token
                  << "' outcome=" << outcome_name(r.outcome) << "\n";
        check(r.token == "unsat",
              std::string("REAL ") + exe +
                  " proves the encoded term equals canonical eval: " + expect);
    };

    const SemExpr c1 = e_const(1, 8), c8 = e_const(8, 8), c7 = e_const(7, 8),
                 c2 = e_const(2, 8), c0x80 = e_const(0x80, 8);
    differential("shl8(1,8) saturates", e_bin(Op::Shl, c1, c8));
    differential("lshr8(0x80,8) saturates", e_bin(Op::LShr, c0x80, c8));
    differential("ashr8(0x80,8) sign-fills", e_bin(Op::AShr, c0x80, c8));
    differential("ashr8(0x80,7)", e_bin(Op::AShr, c0x80, c7));
    differential("add8(0xFF,2) wraps", e_bin(Op::Add, e_const(0xFF, 8), c2));
    differential("udiv8(7,2)", e_bin(Op::UDiv, c7, c2));
    differential("sdiv32(min,-1) wraps",
                 e_bin(Op::SDiv, e_const(0x80000000LL, 32), e_const(-1, 32)));
    differential("srem32(min,-1) is 0",
                 e_bin(Op::SRem, e_const(0x80000000LL, 32), e_const(-1, 32)));
    differential("sext8->16(-1)",
                 e_conv(Op::Sext, 16, e_const(0xFF, 8)));
    differential("zext8->16(0xFF)",
                 e_conv(Op::Zext, 16, e_const(0xFF, 8)));
    differential("eq_i32(2,4) == 0",
                 e_cmp(Op::Eq, e_const(2, 32), e_const(4, 32)));
    differential("slt_i32(-1,1) == 1",
                 e_cmp(Op::SLT, e_const(-1, 32), e_const(1, 32)));
    differential("ult_i32(0xFFFFFFFF,1) == 0",
                 e_cmp(Op::ULT, e_const(0xFFFFFFFFLL, 32), e_const(1, 32)));
    differential("select(2,7,9) == 7",
                 e_select(e_const(2, 32), e_const(7, 32), e_const(9, 32)));
}

int main() {
    std::cout << "W04 proof_backend standalone test (faithful SMT + real backend)\n";
    test_comparisons_operand_width();
    test_sign_extension();
    test_saturating_shifts();
    test_select_nonzero();
    test_modular_widths();
    test_division_definedness();
    test_unsupported_is_explicit();
    test_script_structure();
    test_backend_gating();
    test_real_backend();
    std::cout << "---- " << (g_checks - g_fail) << "/" << g_checks
              << " checks passed";
    if (g_skips) std::cout << " (" << g_skips << " section(s) skipped)";
    std::cout << " ----\n";
    if (g_fail) {
        std::cout << "RESULT: FAIL (" << g_fail << " failing)\n";
        return 1;
    }
    std::cout << "RESULT: PASS\n";
    return 0;
}
