// A06 standalone test — proof facet / translation-validation.
// Compiles and runs in ISOLATION, depending only on the frozen semantic.hpp
// and its own proof_engine.hpp. Compile command (single line):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/proof_engine_test.cpp -o /tmp/a06_test
#include <dynamo/proof_engine.hpp>

#include <iostream>
#include <string>

using dynamo::sem::Budget;
using dynamo::sem::Certificate;
using dynamo::sem::Op;
using dynamo::sem::SemExpr;
using dynamo::sem::Verdict;
using dynamo::sem::e_bin;
using dynamo::sem::e_const;
using dynamo::sem::e_select;
using dynamo::sem::e_var;
using dynamo::sem::expr_to_sexp;
using dynamo::sem::is_proof_grade;
using dynamo::sem::to_string;
using namespace dynamo::sem::a06;

static int g_failures = 0;
static int g_checks = 0;

static void check(bool cond, const std::string &label) {
    ++g_checks;
    if (cond) {
        std::cout << "PASS: " << label << "\n";
    } else {
        std::cout << "FAIL: " << label << "\n";
        ++g_failures;
    }
}

static void test_classify_truth_table() {
    std::cout << "== classify_check corrected truth table ==\n";

    // KEY REGRESSION (instruction 73): a sat under expect:sat is a witness,
    // NEVER a validity proof -> must not be Proved or Certified.
    {
        Verdict v = classify_check("sat", "sat", false, "none");
        check(v != Verdict::Proved && v != Verdict::Certified &&
                  !is_proof_grade(v),
              "sat + expect:sat is NOT Proved/Certified (key regression) got=" +
                  std::string(to_string(v)));
    }

    check(classify_check("unsat", "unsat", false, "none") == Verdict::Proved,
          "unsat + expect:unsat -> Proved");
    check(classify_check("unknown", "unsat", false, "none") == Verdict::Unknown,
          "unknown -> Unknown");
    check(classify_check("sat", "unsat", false, "none") == Verdict::Disproved,
          "sat + expect:unsat -> Disproved (counterexample)");
    check(classify_check("timeout", "unsat", false, "none") == Verdict::Unknown,
          "timeout -> Unknown (never proved)");
    check(classify_check("error", "unsat", false, "none") == Verdict::Unknown,
          "error -> Unknown");
    check(classify_check("", "unsat", false, "none") == Verdict::Unknown,
          "empty solver result -> Unknown");
    check(classify_check("unsat", "unsat", true, "none") ==
              Verdict::TrustedAssumption,
          "unsat + assumptions -> TrustedAssumption (distinct from Proved)");
    check(classify_check("unsat", "sat", false, "none") == Verdict::Disproved,
          "unsat + expect:sat -> Disproved (no witness)");

    // A valid certificate + genuine unsat discharge (expect:unsat) -> Certified.
    check(classify_check("unsat", "unsat", false, "certified") ==
              Verdict::Certified,
          "certified + expect:unsat/unsat -> Certified");
    check(classify_check("unsat", "unsat", false, "valid") ==
              Verdict::Certified,
          "valid certificate + expect:unsat/unsat -> Certified");

    // A certificate can NEVER turn a satisfiability witness into a proof.
    {
        Verdict v = classify_check("sat", "sat", false, "certified");
        check(v != Verdict::Certified && v != Verdict::Proved &&
                  !is_proof_grade(v),
              "certified + expect:sat/sat is NOT Proved/Certified got=" +
                  std::string(to_string(v)));
    }

    // Malformed / tampered / missing certificates are never proof-grade.
    check(!is_proof_grade(classify_check("unsat", "unsat", false, "malformed")),
          "malformed certificate -> never proof-grade");
    check(!is_proof_grade(classify_check("unsat", "unsat", false, "tampered")),
          "tampered certificate -> never proof-grade");
    check(!is_proof_grade(classify_check("unsat", "unsat", false, "missing")),
          "missing certificate -> never proof-grade");
    check(!is_proof_grade(classify_check("unknown", "unsat", false, "none")),
          "solver unknown -> never proof-grade");
    check(!is_proof_grade(classify_check("timeout", "unsat", false, "none")),
          "timeout -> never proof-grade");

    // Unrecognised expect is conservative.
    check(classify_check("unsat", "bogus", false, "none") == Verdict::Unknown,
          "unknown expect -> Unknown");

    // Structured SolverResult ingest agrees with the raw classify_check.
    {
        Obligation o;
        o.expect = "sat";
        SolverResult r;
        r.solver_result = "sat";
        check(classify(o, r) == classify_check("sat", "sat", false, "none"),
              "classify(Obligation,SolverResult) agrees with classify_check");
    }
}

static void test_smtlib2() {
    std::cout << "== to_smtlib2 / obligation_to_smtlib2 ==\n";

    SemExpr a = e_bin(Op::Add, e_var("x", 32), e_const(5, 32));
    std::string term = to_smtlib2(a);
    std::cout << "  to_smtlib2(add(x,5)) = " << term << "\n";
    check(term.find("(bvadd ") != std::string::npos,
          "to_smtlib2 produces a valid-looking (bvadd ...) term");
    check(term.find("v_x") != std::string::npos,
          "to_smtlib2 references the declared variable symbol");
    check(supported_for_smt(a), "supported_for_smt(add) == true");

    // Control flow via ite (Select).
    SemExpr sel = e_select(e_var("c", 1), e_var("t", 32), e_var("f", 32));
    std::string selt = to_smtlib2(sel);
    std::cout << "  to_smtlib2(select(c,t,f)) = " << selt << "\n";
    check(selt.find("(ite ") != std::string::npos,
          "to_smtlib2 models control flow via ite");

    // Unsupported semantics (division-by-zero trap) is rejected, not approximated.
    SemExpr div = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
    check(!supported_for_smt(div),
          "division (trapping) is rejected as unsupported, not approximated");
    {
        bool threw = false;
        try {
            (void)to_smtlib2(div);
        } catch (const UnsupportedSemantics &) {
            threw = true;
        }
        check(threw, "to_smtlib2 throws UnsupportedSemantics for division");
    }

    // Full obligation script contains (check-sat) and declare-const / set-logic.
    Obligation o;
    o.name = "add-zero";
    o.lhs = a;
    o.rhs = e_var("x", 32); // claim: x + 5 == x  (false; counterexample exists)
    o.expect = "unsat";
    o.assumptions = {"(bvuge v_x (_ bv0 32))"};
    std::string script = obligation_to_smtlib2(o);
    std::cout << "  ---- obligation script ----\n" << script;
    std::cout << "  ---------------------------\n";
    check(script.find("(check-sat)") != std::string::npos,
          "obligation_to_smtlib2 contains (check-sat)");
    check(script.find("(declare-const ") != std::string::npos,
          "obligation_to_smtlib2 declares free variables");
    check(script.find("(set-logic QF_BV)") != std::string::npos,
          "obligation_to_smtlib2 sets QF_BV logic for pure terms");
    check(script.find("(assert (not (= ") != std::string::npos,
          "expect:unsat asserts the negated goal");
    check(script.find("(assert (bvuge v_x") != std::string::npos,
          "obligation_to_smtlib2 asserts declared assumptions");

    // expect:sat asserts the goal directly (witness search), not its negation.
    Obligation os = o;
    os.expect = "sat";
    std::string ss = obligation_to_smtlib2(os);
    check(ss.find("(assert (= ") != std::string::npos &&
              ss.find("(assert (not (= ") == std::string::npos,
          "expect:sat asserts goal directly for witness search");

    // Escaped punctuation must not alias a literal escape-looking name.
    Obligation collision;
    collision.name = "distinct-names";
    collision.lhs = e_var("x-", 8);
    collision.rhs = e_var("x_2D", 8);
    const auto distinct = obligation_to_smtlib2(collision);
    check(distinct.find("(declare-const v_x_2D (_ BitVec 8))") != std::string::npos &&
              distinct.find("(declare-const v_x_5F2D (_ BitVec 8))") != std::string::npos &&
              distinct.find("(not (= v_x_2D v_x_5F2D))") != std::string::npos,
          "punctuation and literal escape names remain distinct in SMT");
    collision.lhs = e_bin(Op::UDiv, collision.lhs, e_const(1, 8));
    const auto conditional = obligation_to_smtlib2_conditional(collision).script;
    check(conditional.find("(declare-const v_x_2D (_ BitVec 8))") != std::string::npos &&
              conditional.find("(declare-const v_x_5F2D (_ BitVec 8))") != std::string::npos,
          "conditional obligations preserve distinct escaped variable names");
    check(detail::smt_symbol(std::string(1, '\xFF')) == "v__FF" &&
              detail::smt_symbol("_FF") == "v__5FFF",
          "non-ASCII bytes are escaped without colliding with ASCII names");
    collision.name = "name\n(assert false)\r(check-sat)";
    const auto normal_named = obligation_to_smtlib2(
        Obligation{collision.name, e_var("x", 8), e_var("y", 8), {}, "unsat"});
    const auto conditional_named = obligation_to_smtlib2_conditional(collision).script;
    const auto agreement_named = definedness_agreement_to_smtlib2(collision);
    for (const auto &named : {normal_named, conditional_named, agreement_named})
        check(named.find("\n(assert false)") == std::string::npos &&
                  named.find('\r') == std::string::npos,
              "obligation name cannot inject SMT commands through a comment");
}

static void test_prove_equivalence() {
    std::cout << "== prove_equivalence ==\n";
    Budget b;
    SemExpr a = e_bin(Op::Add, e_var("x", 32), e_const(5, 32));
    SemExpr different = e_bin(Op::Add, e_var("x", 32), e_const(7, 32));

    // Reflexivity fast path: Certified + independently checkable certificate.
    ProofOutcome ok = prove_equivalence(a, a, b);
    std::cout << "  prove_equivalence(a,a) verdict=" << to_string(ok.verdict)
              << " detail=" << ok.detail << "\n";
    check(ok.verdict == Verdict::Certified,
          "prove_equivalence(a,a) -> Certified (sound reflexivity fast path)");
    check(is_proof_grade(ok.verdict), "Certified is proof-grade");
    check(ok.certificate.independently_checkable(),
          "reflexivity certificate is independently checkable");
    check(ok.certificate.is_proof(),
          "reflexivity certificate is_proof()");
    check(ok.certificate.evidence ==
              Certificate::compute_evidence(
                  ok.certificate.source_hash, ok.certificate.target_hash,
                  ok.certificate.verdict, ok.certificate.subject,
                  ok.certificate.rules),
          "reflexivity certificate evidence == compute_evidence(...)");

    // Round-trip: a valid certificate survives to_json/from_json checkability.
    Certificate round = Certificate::from_json(ok.certificate.to_json());
    check(round.independently_checkable(),
          "reflexivity certificate remains checkable after JSON round-trip");

    // Non-reflexive: honest Unknown, never proved, obligation text present.
    ProofOutcome unk = prove_equivalence(a, different, b);
    std::cout << "  prove_equivalence(a,different) verdict="
              << to_string(unk.verdict) << "\n";
    check(unk.verdict == Verdict::Unknown,
          "prove_equivalence(a,different) -> Unknown (no solver discharge)");
    check(!is_proof_grade(unk.verdict),
          "prove_equivalence(a,different) is NOT proof-grade");
    check(unk.verdict != Verdict::Proved && unk.verdict != Verdict::Certified,
          "prove_equivalence(a,different) is NEVER Proved/Certified");
    check(unk.discharge.find("(check-sat)") != std::string::npos,
          "non-reflexive path emits SMT-LIB2 obligation text");
    check(!unk.certificate.independently_checkable() &&
              !unk.certificate.is_proof(),
          "non-reflexive path carries NO proof-grade certificate");

    // Unsupported semantics in prove_equivalence still yields Unknown, never
    // a proof, and never silently approximates.
    SemExpr trapdiv = e_bin(Op::UDiv, e_var("x", 32), e_var("y", 32));
    ProofOutcome uns = prove_equivalence(a, trapdiv, b);
    check(uns.verdict == Verdict::Unknown &&
              !is_proof_grade(uns.verdict),
          "unsupported semantics -> Unknown, never proved");
    check(uns.detail.find("rejected") != std::string::npos,
          "unsupported semantics explains the conservative rejection");

    // Reflexivity is genuinely structural: different equal-looking expressions
    // with different widths are NOT certified.
    SemExpr w32 = e_const(1, 32);
    SemExpr w64 = e_const(1, 64);
    check(expr_to_sexp(w32) != expr_to_sexp(w64) &&
              prove_equivalence(w32, w64, b).verdict == Verdict::Unknown,
          "width is part of structural identity (no false reflexivity)");
}

static void test_certificate_tamper() {
    std::cout << "== certificate tamper detection ==\n";

    // A certificate that CLAIMS Certified but whose evidence is wrong must NOT
    // be independently checkable nor proof-grade.
    Certificate bad;
    bad.kind = "equivalence";
    bad.subject = "tampered";
    bad.source_hash = 111;
    bad.target_hash = 222;
    bad.verdict = Verdict::Certified;
    bad.solver = "reflexivity";
    bad.rules = {"structural-reflexivity"};
    bad.evidence = "deadbeef"; // wrong / tampered
    check(!bad.independently_checkable(),
          "tampered evidence is NOT independently checkable");
    // NOTE: the frozen Certificate::is_proof() only inspects the verdict, so a
    // tampered certificate carrying verdict=Certified would naively report
    // is_proof()==true. A06 gates on the combined predicate instead.
    check(!certificate_is_proof_grade(bad),
          "tampered certificate is NOT proof-grade (combined gate)");
    check(!is_proof_grade(
              classify_check("unsat", "unsat", false, "tampered")),
          "tampered cert_status is NEVER proof-grade in classify_check");

    // A correctly computed certificate IS checkable and genuinely proof-grade.
    Certificate good = bad;
    good.evidence = Certificate::compute_evidence(
        good.source_hash, good.target_hash, good.verdict, good.subject,
        good.rules);
    check(good.independently_checkable(), "correctly evidenced certificate IS checkable");
    check(certificate_is_proof_grade(good),
          "correctly evidenced Certified certificate IS proof-grade");

    // prove_equivalence's reflexivity certificate passes the combined gate.
    SemExpr e = e_bin(Op::Add, e_var("x", 32), e_const(1, 32));
    check(certificate_is_proof_grade(prove_equivalence(e, e, Budget{}).certificate),
          "reflexivity certificate passes the proof-grade gate");
    check(!certificate_is_proof_grade(
              prove_equivalence(e, e_bin(Op::Add, e_var("x", 32), e_const(2, 32)),
                                Budget{}).certificate),
          "non-reflexive certificate does NOT pass the proof-grade gate");
}

int main() {
    std::cout << "A06 proof_engine standalone test\n";
    test_classify_truth_table();
    test_smtlib2();
    test_prove_equivalence();
    test_certificate_tamper();
    std::cout << "---- " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed ----\n";
    if (g_failures) {
        std::cout << "RESULT: FAIL (" << g_failures << " failing)\n";
        return 1;
    }
    std::cout << "RESULT: PASS\n";
    return 0;
}
