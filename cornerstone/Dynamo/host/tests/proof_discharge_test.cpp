// W2 A06 standalone test — extended proof discharge.
//
// Compiles and runs in ISOLATION (frozen semantic.hpp + proof_engine.hpp only):
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/proof_discharge_test.cpp -o /tmp/proof_discharge_test
//   (then) /tmp/proof_discharge_test
//
// Evidence:
//  * SOUND compositional canonicalization discharges NON-reflexive pairs
//    (Neg->Sub, commutativity, Add(x,0)->x) with an independently-checkable
//    Certificate (dynamo.certificate/v1), rules list the applied rules.
//  * Genuinely different pair + NO solver -> honest Unknown (NOT proved).
//  * Interchangeable solver hook: "unsat" -> Proved, "unknown"/"timeout" ->
//    Unknown (never proved), "sat" -> Disproved; a LYING solver that claims a
//    proof-grade verdict but reports a non-unsat token is NEVER proof-grade
//    (the verdict is re-derived through a06::classify_check).
//  * classify_check("sat","sat",...) regression (instruction 73).
//  * tampered certificate is not proof-grade.
//  * existing prove_equivalence behaviour is UNCHANGED (additive safety).
#include <dynamo/proof_engine.hpp>

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using dynamo::sem::Budget;
using dynamo::sem::Certificate;
using dynamo::sem::Op;
using dynamo::sem::SemExpr;
using dynamo::sem::Verdict;
using dynamo::sem::e_bin;
using dynamo::sem::e_const;
using dynamo::sem::e_load;
using dynamo::sem::e_select;
using dynamo::sem::e_unary;
using dynamo::sem::e_var;
using dynamo::sem::expr_to_sexp;
using dynamo::sem::is_proof_grade;
using dynamo::sem::to_string;
using namespace dynamo::sem::a06;

static int g_fail = 0;
static int g_checks = 0;

static void check(bool cond, const std::string &label) {
    ++g_checks;
    if (cond) {
        std::cout << "PASS: " << label << "\n";
    } else {
        std::cout << "FAIL: " << label << "\n";
        ++g_fail;
    }
}

// Helper: all test expressions use a consistent 32-bit width.
static SemExpr X() { return e_var("x", 32); }
static SemExpr A() { return e_var("a", 32); }
static SemExpr B() { return e_var("b", 32); }

// A fake interchangeable solver. `reason` carries the raw SMT-LIB2 check-sat
// token. `hint` is the typed verdict the (possibly lying) backend CLAIMS; the
// extended discharge must NOT trust it and must re-derive the verdict through
// the vetted a06::classify_check truth table on the raw token.
static SolverFn fake_solver(const std::string &token,
                            Verdict hint = Verdict::Proved) {
    return [token, hint](const std::string &script) -> SolverOutcome {
        // Sanity: the hook really receives a generated SMT-LIB2 script.
        if (script.find("(check-sat)") == std::string::npos)
            return SolverOutcome{Verdict::Unknown, "malformed-script"};
        return SolverOutcome{hint, token};
    };
}

static bool rules_contain(const Certificate &c, const std::string &r) {
    return std::find(c.rules.begin(), c.rules.end(), r) != c.rules.end();
}

// ---------------------------------------------------------------------------
static void test_canonicalization_discharge() {
    std::cout << "== prove_equivalence_ext: SOUND compositional canonicalization ==\n";
    DischargeConfig cfg; // no solver bound

    // (1) Neg(x) vs Sub(0,x): NON-reflexive but discharged by NegToSub.
    {
        SemExpr neg = e_unary(Op::Neg, X());
        SemExpr sub = e_bin(Op::Sub, e_const(0, 32), X());
        check(expr_to_sexp(neg) != expr_to_sexp(sub),
              "Neg(x) and Sub(0,x) are NOT structurally identical (non-reflexive)");
        ProofOutcome o = prove_equivalence_ext(neg, sub, cfg);
        std::cout << "  Neg(x) vs Sub(0,x): verdict=" << to_string(o.verdict)
                  << " solver=" << o.certificate.solver << "\n";
        check(o.verdict == Verdict::Certified,
              "Neg(x)==Sub(0,x) -> Certified via canonicalization (no solver)");
        check(is_proof_grade(o.verdict), "Certified is proof-grade");
        check(o.certificate.independently_checkable(),
              "canonicalization certificate is independently checkable");
        check(certificate_is_proof_grade(o.certificate),
              "canonicalization certificate passes the proof-grade gate");
        check(o.certificate.protocol == "dynamo.certificate/v1",
              "certificate protocol is dynamo.certificate/v1");
        check(o.certificate.evidence ==
                  Certificate::compute_evidence(
                      o.certificate.source_hash, o.certificate.target_hash,
                      o.certificate.verdict, o.certificate.subject,
                      o.certificate.rules),
              "certificate evidence == Certificate::compute_evidence(...)");
        check(o.certificate.solver == "canonicalization+reflexivity",
              "certificate solver == canonicalization+reflexivity");
        check(rules_contain(o.certificate, "NegToSub"),
              "certificate.rules contains the NegToSub rule");
        // Purity: canonicalization must be the SOUND reason, not testing.
        check(o.detail.find("canonical") != std::string::npos ||
                  o.detail.find("Canonical") != std::string::npos,
              "detail states the SOUND canonical reason");
        check(o.detail.find("differential test proves it") == std::string::npos,
              "detail never claims a differential test proves equivalence");
    }

    // (2) Commutativity: Add(a,b) vs Add(b,a).
    {
        SemExpr ab = e_bin(Op::Add, A(), B());
        SemExpr ba = e_bin(Op::Add, B(), A());
        check(expr_to_sexp(ab) != expr_to_sexp(ba),
              "Add(a,b) and Add(b,a) are NOT structurally identical");
        ProofOutcome o = prove_equivalence_ext(ab, ba, cfg);
        check(o.verdict == Verdict::Certified,
              "Add(a,b)==Add(b,a) -> Certified via commutativity sort");
        check(o.certificate.independently_checkable() &&
                  certificate_is_proof_grade(o.certificate),
              "commutativity certificate is checkable + proof-grade");
        check(rules_contain(o.certificate, "CommutativeSort"),
              "certificate.rules contains the CommutativeSort rule");
    }

    // (3) Add(x,0) vs x: additive-identity elimination.
    {
        SemExpr add0 = e_bin(Op::Add, X(), e_const(0, 32));
        ProofOutcome o = prove_equivalence_ext(add0, X(), cfg);
        check(o.verdict == Verdict::Certified,
              "Add(x,0)==x -> Certified via AddZero");
        check(o.certificate.independently_checkable(),
              "AddZero certificate is independently checkable");
        check(rules_contain(o.certificate, "AddZero"),
              "certificate.rules contains the AddZero rule");
    }

    // (4) Mul(x,1) vs x and Select folding (extra documented rules).
    {
        SemExpr mul1 = e_bin(Op::Mul, X(), e_const(1, 32));
        check(prove_equivalence_ext(mul1, X(), cfg).verdict == Verdict::Certified,
              "Mul(x,1)==x -> Certified via MulOne");
        SemExpr sel_t = e_select(e_const(1, 1), A(), B());
        check(prove_equivalence_ext(sel_t, A(), cfg).verdict == Verdict::Certified,
              "Select(1,t,f)==t -> Certified via SelectTrueConst");
        SemExpr sel_f = e_select(e_const(0, 1), A(), B());
        check(prove_equivalence_ext(sel_f, B(), cfg).verdict == Verdict::Certified,
              "Select(0,t,f)==f -> Certified via SelectFalseConst");
    }

    // (5) canonical_form() public helper itself is sound & idempotent.
    {
        SemExpr neg = e_unary(Op::Neg, X());
        SemExpr sub = e_bin(Op::Sub, e_const(0, 32), X());
        check(expr_to_sexp(canonical_form(neg)) == expr_to_sexp(canonical_form(sub)),
              "canonical_form(Neg(x)) == canonical_form(Sub(0,x))");
        check(expr_to_sexp(canonical_form(neg)) ==
                  expr_to_sexp(canonical_form(canonical_form(neg))),
              "canonical_form is idempotent (terminates, no rule-pair cycle)");
    }

    // (6) Effectful/non-total subtrees are NOT canonicalized (purity gate):
    //     a Neg around a Load must not be discharged by canonicalization.
    {
        SemExpr mem = e_load(8, e_var("p", 64)); // Load width 8
        SemExpr neg_load = e_unary(Op::Neg, mem);
        SemExpr sub_load = e_bin(Op::Sub, e_const(0, 8), mem);
        ProofOutcome o = prove_equivalence_ext(neg_load, sub_load, cfg);
        check(o.verdict == Verdict::Unknown,
              "effectful (Load) subtree -> NOT certified by canonicalization (Unknown)");
        check(!is_proof_grade(o.verdict), "effectful subtree result is NOT proof-grade");
    }
}

// ---------------------------------------------------------------------------
static void test_solver_discharge() {
    std::cout << "== prove_equivalence_ext: interchangeable solver hook ==\n";

    // A genuinely different pair (no canonical-rule equivalence).
    SemExpr lhs = e_bin(Op::Add, X(), e_const(1, 32));
    SemExpr rhs = X();
    check(expr_to_sexp(lhs) != expr_to_sexp(rhs),
          "Add(x,1) and x are genuinely different");

    // (a) NO solver bound -> honest Unknown, NEVER proved.
    {
        DischargeConfig cfg; // solver empty
        ProofOutcome o = prove_equivalence_ext(lhs, rhs, cfg);
        std::cout << "  no solver: verdict=" << to_string(o.verdict) << "\n";
        check(o.verdict == Verdict::Unknown,
              "genuinely different pair + no solver -> Unknown (NOT proved)");
        check(!is_proof_grade(o.verdict), "no-solver result is NOT proof-grade");
        check(!o.certificate.independently_checkable() &&
                  !certificate_is_proof_grade(o.certificate),
              "no-solver path carries NO proof-grade certificate");
        check(o.detail.find("Unknown") != std::string::npos ||
                  o.detail.find("honestly") != std::string::npos,
              "detail explains a solver must discharge it / honest Unknown");
    }

    // (b) fake solver "unsat" -> Proved (discharged negated goal).
    {
        DischargeConfig cfg;
        cfg.solver = fake_solver("unsat");
        ProofOutcome o = prove_equivalence_ext(lhs, rhs, cfg);
        std::cout << "  solver 'unsat': verdict=" << to_string(o.verdict) << "\n";
        check(o.verdict == Verdict::Proved, "solver 'unsat' -> Proved");
        check(is_proof_grade(o.verdict), "Proved is proof-grade");
        check(o.certificate.independently_checkable() &&
                  certificate_is_proof_grade(o.certificate),
              "'unsat' discharge attaches a checkable, proof-grade Certificate");
        check(o.discharge.find("(check-sat)") != std::string::npos,
              "the SMT-LIB2 negated-goal script was generated and passed on");
        check(o.discharge.find("(assert (not (= ") != std::string::npos,
              "obligation uses the negated-goal (expect:unsat) convention");
    }

    // (c) "unknown" / "timeout" -> Unknown (NEVER proved), even when the
    //     backend LIES and claims a proof-grade verdict in `verdict`.
    {
        for (const std::string tok : {"unknown", "timeout"}) {
            DischargeConfig cfg;
            cfg.solver = fake_solver(tok, Verdict::Proved); // lying hint
            ProofOutcome o = prove_equivalence_ext(lhs, rhs, cfg);
            check(o.verdict == Verdict::Unknown,
                  "solver '" + tok + "' -> Unknown (never proved, hint ignored)");
            check(!is_proof_grade(o.verdict), "'" + tok + "' result is NOT proof-grade");
            check(!certificate_is_proof_grade(o.certificate),
                  "'" + tok + "' path carries NO proof-grade certificate");
        }
    }

    // (d) "sat" -> Disproved (counterexample), never proved.
    {
        DischargeConfig cfg;
        cfg.solver = fake_solver("sat", Verdict::Proved); // lying hint
        ProofOutcome o = prove_equivalence_ext(lhs, rhs, cfg);
        check(o.verdict == Verdict::Disproved, "solver 'sat' -> Disproved");
        check(!is_proof_grade(o.verdict), "'sat' result is NOT proof-grade");
    }

    // (e) Adversarial: solver CLAIMS Certified but reports "timeout".
    //     classify_check must still return Unknown (never a proof).
    {
        DischargeConfig cfg;
        cfg.solver = fake_solver("timeout", Verdict::Certified);
        ProofOutcome o = prove_equivalence_ext(lhs, rhs, cfg);
        check(o.verdict == Verdict::Unknown,
              "adversarial Certified-hint + 'timeout' -> Unknown (never proved)");
        check(!certificate_is_proof_grade(o.certificate),
              "adversarial case carries NO proof-grade certificate");
    }

    // (f) A backend reporting a genuine checkable certificate upgrades an
    //     'unsat' discharge to Certified (still requires the unsat token).
    {
        DischargeConfig cfg;
        cfg.solver = fake_solver("unsat", Verdict::Certified);
        ProofOutcome o = prove_equivalence_ext(lhs, rhs, cfg);
        check(o.verdict == Verdict::Certified,
              "'unsat' + explicit certificate hint -> Certified");
        check(o.certificate.independently_checkable() &&
                  certificate_is_proof_grade(o.certificate),
              "Certified solver discharge is independently checkable");
    }

    // (g) discharge_with_solver helper directly, with an SMT obligation that
    //     carries declared assumptions -> TrustedAssumption (NOT a proof).
    {
        Obligation o;
        o.name = "assumed";
        o.lhs = lhs;
        o.rhs = rhs;
        o.expect = "unsat";
        o.assumptions = {"(bvuge v_x (_ bv0 32))"};
        ProofOutcome p = discharge_with_solver(o, fake_solver("unsat"), Budget{});
        check(p.verdict == Verdict::TrustedAssumption,
              "unsat + declared assumptions -> TrustedAssumption");
        check(!is_proof_grade(p.verdict),
              "TrustedAssumption is NOT proof-grade");
        check(!certificate_is_proof_grade(p.certificate),
              "TrustedAssumption path carries NO proof-grade certificate");
    }
}

// ---------------------------------------------------------------------------
static void test_truth_rules_and_compatibility() {
    std::cout << "== truth rules, tamper detection, additive compatibility ==\n";

    // KEY REGRESSION (instruction 73): sat under expect:sat is a witness,
    // NEVER a validity proof.
    check(classify_check("sat", "sat", false, "none") != Verdict::Proved &&
              classify_check("sat", "sat", false, "none") != Verdict::Certified &&
              !is_proof_grade(classify_check("sat", "sat", false, "none")),
          "classify_check('sat','sat',...) is NEVER Proved/Certified");

    // tampered certificate -> not proof-grade.
    {
        DischargeConfig cfg;
        SemExpr neg = e_unary(Op::Neg, X());
        SemExpr sub = e_bin(Op::Sub, e_const(0, 32), X());
        Certificate good = prove_equivalence_ext(neg, sub, cfg).certificate;
        check(certificate_is_proof_grade(good),
              "untampered canonicalization certificate IS proof-grade");
        Certificate tampered = good;
        tampered.evidence = "deadbeef"; // tamper
        check(!tampered.independently_checkable(),
              "tampered evidence is NOT independently checkable");
        check(!certificate_is_proof_grade(tampered),
              "tampered certificate is NOT proof-grade");
        Certificate tampered2 = good;
        tampered2.rules.push_back("injected-rule"); // tamper
        check(!certificate_is_proof_grade(tampered2),
              "tampered rules invalidate the certificate (not proof-grade)");
    }

    // ADDITIVE SAFETY: existing prove_equivalence behaviour is UNCHANGED.
    {
        Budget b;
        SemExpr a = e_bin(Op::Add, X(), e_const(5, 32));
        SemExpr diff = e_bin(Op::Add, X(), e_const(7, 32));
        check(prove_equivalence(a, a, b).verdict == Verdict::Certified,
              "existing prove_equivalence(a,a) -> Certified (unchanged)");
        check(prove_equivalence(a, diff, b).verdict == Verdict::Unknown,
              "existing prove_equivalence(a,diff) -> Unknown (unchanged)");
        check(!is_proof_grade(prove_equivalence(a, diff, b).verdict),
              "existing prove_equivalence(a,diff) is NOT proof-grade (unchanged)");
        check(prove_equivalence(a, diff, b).discharge.find("(check-sat)") !=
                  std::string::npos,
              "existing prove_equivalence still emits the SMT obligation (unchanged)");
    }

    // Reflexivity in prove_equivalence_ext still yields the SAME Certified
    // behaviour as the existing function (step 1 delegates to it).
    {
        DischargeConfig cfg;
        SemExpr a = e_bin(Op::Add, X(), e_const(5, 32));
        ProofOutcome o = prove_equivalence_ext(a, a, cfg);
        check(o.verdict == Verdict::Certified,
              "prove_equivalence_ext(a,a) -> Certified (reflexivity)");
        check(o.certificate.solver == "reflexivity",
              "reflexivity path keeps solver='reflexivity' (existing behaviour)");
    }
}

int main() {
    std::cout << "W2 A06 proof_discharge standalone test\n";
    test_canonicalization_discharge();
    test_solver_discharge();
    test_truth_rules_and_compatibility();
    std::cout << "---- " << (g_checks - g_fail) << "/" << g_checks
              << " checks passed ----\n";
    if (g_fail) {
        std::cout << "RESULT: FAIL (" << g_fail << " failing)\n";
        return 1;
    }
    std::cout << "RESULT: PASS\n";
    return 0;
}
