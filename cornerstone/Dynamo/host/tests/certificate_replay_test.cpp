// W05 standalone test — replayable certificate architecture.
//
// Compile + run (single line):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/certificate_replay_test.cpp
//       -o /tmp/w05_cert_test && /tmp/w05_cert_test
//
// What this test establishes:
//   * a sound canonicalization chain is re-derived by the engine and Proved;
//   * a complete finite-domain enumeration proof is Proved / refuted;
//   * every registry rule is re-verified by exhaustive enumeration and any
//     unsound rule is REPORTED (not silently trusted);
//   * all adversarial certificates FAIL replay: forged verdict, checksum-valid
//     but unreplayable, certificate bound to a different obligation, tampered
//     rule, tampered step, unsupported rule, malformed JSON, missing/violated
//     assumption, wrong model version, a v1 metadata hash, and a witness that
//     does not refute.
#include <dynamo/certificate.hpp>

#include <iostream>
#include <cstdlib>
#include <string>
#include <vector>
#include <unistd.h>

using namespace dynamo::sem;
using namespace dynamo::sem::cert;
using Cert = dynamo::sem::cert::Certificate;

static int g_checks = 0;
static int g_failures = 0;

static void check(bool cond, const std::string &label) {
    ++g_checks;
    if (cond) {
        std::cout << "PASS: " << label << "\n";
    } else {
        std::cout << "FAIL: " << label << "\n";
        ++g_failures;
    }
}

// A certificate is only acceptable if replay never proved it.
static void check_rejected(const ReplayResult &r, ReplayStatus want,
                           const std::string &code, const std::string &label) {
    check(!r.proof() && r.status == want && r.code == code,
          label + " [got " + std::string(replay_status_name(r.status)) + "/" +
              r.code + ": " + r.detail + "]");
}

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------
static SemExpr vx(unsigned w = 8) { return e_var("x", w); }
static SemExpr add0() { return e_bin(Op::Add, vx(), e_const(0, 8)); }
static SemExpr mul1() { return e_bin(Op::Mul, vx(), e_const(1, 8)); }

static Obligation chain_obligation() {
    // (add (mul x 1) 0)  ->  x      via MulOneR then AddZeroR
    SemExpr src = e_bin(Op::Add, mul1(), e_const(0, 8));
    return make_obligation(kKindRewrite, src, vx(), {}, {{"x", 8}}, "add-zero/mul-one");
}

static void test_positive_chain() {
    std::cout << "== positive: sound canonicalization replay ==\n";
    const Obligation ob = chain_obligation();
    Derivation d = derive(ob.source_sexp, {"MulOneR", "AddZeroR"});
    check(d.complete && d.steps.size() == 2 && d.form == ob.target_sexp,
          "producer derivation reaches the target in 2 steps");

    Cert c = issue_chain(ob, d.steps, "add-zero/mul-one", "unit-test");
    check(c.integrity_ok(), "issued certificate has a valid content hash");
    check(Cert::from_json(c.to_json()).to_json() == c.to_json(),
          "certificate JSON round-trips byte-identically");
    check(Cert::from_json(c.to_json()).integrity_ok(),
          "round-tripped certificate keeps a valid content hash");

    const ReplayResult r = replay_json(c.to_json(), ob);
    check(r.proof(), "sound chain replays as Proved [" + r.code + "]");
    check(r.structure.ok(), "structure is valid");
    check(r.machine_checked && r.soundness == "exhaustive",
          "rule soundness re-derived by exhaustive enumeration");
    check(r.declared_agrees, "replay agrees with the declared verdict (diagnostic)");
    check(r.trace.size() == 3, "replay traces both steps plus the final form");

    // The declared verdict is a claim: flipping it must not change the outcome.
    Cert flipped = c;
    flipped.declared.recorded = "disproved";
    flipped.seal();
    const ReplayResult r2 = replay(flipped, ob);
    check(r2.proof() && !r2.declared_agrees,
          "a declared 'disproved' cannot lower a re-derived proof (replay wins)");
}

static void test_positive_pure_total_and_enumeration() {
    std::cout << "== positive: pure-total rule + complete enumeration ==\n";

    // x ^ x == 0 drops one evaluation, so it needs the pure-total domain.
    SemExpr src = e_bin(Op::Xor, vx(), vx());
    Obligation ob = make_obligation(kKindRewrite, src, e_const(0, 8),
                                    {{"pure-total", "operands are total, pure"}},
                                    {{"x", 8}}, "xor-self");
    Derivation d = derive(ob.source_sexp, {"XorSelf"});
    Cert c = issue_chain(ob, d.steps, "xor-self", "unit-test");
    ReplayResult r = replay(c, ob);
    check(r.proof() && r.machine_checked, "XorSelf chain replays as Proved [" + r.code + "]");

    // Complete enumeration of the declared 8-bit domain.
    Obligation en = make_obligation(kKindEquivalence, src, e_const(0, 8), {}, {{"x", 8}},
                                    "xor-self/enum");
    Cert ce = issue_enumeration(en, "xor-self/enum", "unit-test");
    ReplayResult re = replay(ce, en);
    check(re.proof() && re.machine_checked && re.code == "ok",
          "complete enumeration Proves x^x == 0 over all 256 inputs");
    check(re.trace.size() == 1, "enumeration trace records the assignment count");

    // A genuine refutation (a counterexample, not a proof).
    Obligation bad = make_obligation(
        kKindEquivalence, e_bin(Op::Add, vx(), e_const(1, 8)),
        e_bin(Op::Add, vx(), e_const(2, 8)), {}, {{"x", 8}}, "false/add");
    Cert cb = issue_enumeration(bad, "false/add", "unit-test");
    ReplayResult rb = replay(cb, bad);
    check(rb.status == ReplayStatus::Disproved && rb.refutation(),
          "enumeration refutes a false equivalence with a witness [" + rb.detail + "]");
}

static void test_rule_table_soundness() {
    std::cout << "== rule table: exhaustive soundness re-derivation ==\n";
    const std::vector<unsigned> widths = {1, 2, 3, 4, 5, 6, 7, 8};
    const auto checks = verify_rule_table(widths);
    int checked_n = 0, unsound_n = 0, skipped_n = 0;
    for (const auto &rc : checks) {
        if (!rc.checked) {
            ++skipped_n;
            std::cout << "      (not enumerated) " << rc.rule << "@" << rc.width
                      << ": " << rc.detail << "\n";
        } else if (!rc.sound) {
            ++unsound_n;
            std::cout << "      UNSOUND " << rc.rule << "@" << rc.width << ": "
                      << rc.detail << "\n";
        } else {
            ++checked_n;
        }
    }
    check(unsound_n == 0, "every registry rule is sound at every enumerated width (" +
                              std::to_string(checked_n) + " rule/width points checked, " +
                              std::to_string(unsound_n) + " unsound, " +
                              std::to_string(skipped_n) + " not enumerable)");
    check(checked_n == static_cast<int>(checks.size()) && skipped_n == 0,
          "all " + std::to_string(checks.size()) +
              " rule/width/operator points were exhaustively checked");
    bool saw_all_commutative = true;
    for (const char *op : {"Add", "Mul", "And", "Or", "Xor"}) {
        bool found = false;
        for (const auto &rc : checks)
            if (rc.rule == std::string("CommutativeSort[") + op + "]" && rc.width == 8 &&
                rc.checked && rc.sound)
                found = true;
        saw_all_commutative = saw_all_commutative && found;
    }
    check(saw_all_commutative,
          "CommutativeSort is machine-checked sound for Add/Mul/And/Or/Xor at width 8");
}

// ---------------------------------------------------------------------------
// Adversarial cases — every one must FAIL replay
// ---------------------------------------------------------------------------
static void test_forged_verdict() {
    std::cout << "== adversarial: forged verdict ==\n";
    Obligation ob = chain_obligation();
    Cert c = issue_chain(ob, derive(ob.source_sexp, {"MulOneR", "AddZeroR"}).steps,
                                "forged", "attacker");
    // Keep the (valid) proof but claim a different target, then re-seal so the
    // content hash is self-consistent.
    Cert forged = c;
    forged.obligation.target_sexp = expr_to_sexp(e_bin(Op::Add, vx(), e_const(2, 8)));
    forged.seal();
    check(forged.integrity_ok(), "forged certificate has a recomputed, valid content hash");
    check(forged.declared.recorded == "proved" && forged.declared.trusted,
          "forged certificate self-reports proved + trusted");
    const ReplayResult r = replay(forged, forged.obligation);
    check_rejected(r, ReplayStatus::Unknown, "incomplete_chain",
                   "forged verdict fails: the derivation does not reach the claimed target");
    check(!authorize(forged, forged.obligation).authorized,
          "authorization gate refuses a forged verdict");
}

static void test_checksum_valid_but_unreplayable() {
    std::cout << "== adversarial: checksum-valid but unreplayable ==\n";
    Obligation ob = chain_obligation();
    Cert c = issue_chain(ob, derive(ob.source_sexp, {"MulOneR", "AddZeroR"}).steps,
                                "smt", "attacker");
    c.evidence.kind = EvidenceKind::SmtScript;
    c.evidence.steps.clear();
    c.evidence.smt_script = "(assert false) ; trust me";
    c.declared.backend = "z3";
    c.seal();
    const std::string text = c.to_json();
    // Round-trip through the parser: checksum-valid, structurally valid.
    const Cert parsed = Cert::from_json(text);
    check(parsed.integrity_ok() && check_structure(parsed).ok(),
          "the document is integrity- and structure-valid");
    const ReplayResult r = replay(parsed, ob);
    check_rejected(r, ReplayStatus::Unknown, "unchecked_smt_script",
                   "a producer-supplied SMT script (even 'unsat') is not a proof");
    check(!r.declared_agrees, "diagnostic records that the declared verdict disagrees");
}

static void test_different_obligation() {
    std::cout << "== adversarial: certificate for a different obligation ==\n";
    Obligation ob = chain_obligation();
    Cert c = issue_chain(ob, derive(ob.source_sexp, {"MulOneR", "AddZeroR"}).steps,
                                "bound", "unit-test");
    Obligation other = make_obligation(kKindRewrite, add0(), vx(), {}, {{"x", 8}},
                                       "a different subject");
    check(other.id() != ob.id(), "the two obligations have different ids");
    const ReplayResult r = replay(c, other);
    check_rejected(r, ReplayStatus::Error, "different_obligation",
                   "certificate bound to another obligation is refused");
    // Same forms, different declared assumptions => a different obligation id.
    Obligation re_assumed = ob;
    re_assumed.assumptions.push_back(Assumption{"pure-total", "added later"});
    check(re_assumed.id() != ob.id(), "assumptions are part of the identity");
    check_rejected(replay(c, re_assumed), ReplayStatus::Error, "different_obligation",
                   "a certificate cannot be re-used under different assumptions");
    // Sanity: the unmodified certificate still proves its own obligation.
    check(replay(c, ob).proof(), "the untampered certificate still proves its own obligation");
}

static void test_tampered_rule() {
    std::cout << "== adversarial: tampered rule / step ==\n";
    Obligation ob = chain_obligation();
    Cert base = issue_chain(
        ob, derive(ob.source_sexp, {"MulOneR", "AddZeroR"}).steps, "tamper", "unit-test");

    Cert swap = base;
    swap.evidence.steps[0].rule = "AddZeroL";
    swap.seal();
    check_rejected(replay(swap, ob), ReplayStatus::Error, "rule_application_mismatch",
                   "swapping in a different registry rule is detected");

    Cert rewrite_to = base;
    rewrite_to.evidence.steps[0].to_sexp = expr_to_sexp(e_bin(Op::Mul, vx(), e_const(2, 8)));
    rewrite_to.seal();
    check_rejected(replay(rewrite_to, ob), ReplayStatus::Error,
                   "rule_application_mismatch",
                   "a fabricated step result is detected (engine re-applies the rule)");

    Cert unknown_rule = base;
    unknown_rule.evidence.steps[0].rule = "MagicFusion";
    unknown_rule.seal();
    check_rejected(replay(unknown_rule, ob), ReplayStatus::Error, "unsupported_rule",
                   "an unsupported rule id is refused");

    Cert bad_version = base;
    bad_version.evidence.steps[0].rule_version = "9";
    bad_version.seal();
    check_rejected(replay(bad_version, ob), ReplayStatus::Error, "unsupported_rule",
                   "a rule version that is not in the registry is refused");

    Cert discontinuity = base;
    discontinuity.evidence.steps[1].from_sexp = expr_to_sexp(vx());
    discontinuity.seal();
    check_rejected(replay(discontinuity, ob), ReplayStatus::Unknown, "chain_discontinuity",
                   "a chain that does not continue from the current term is refused");
}

static void test_integrity_and_malformed() {
    std::cout << "== adversarial: integrity / malformed JSON ==\n";
    Obligation ob = chain_obligation();
    Cert c = issue_chain(
        ob, derive(ob.source_sexp, {"MulOneR", "AddZeroR"}).steps, "integrity", "unit-test");

    Cert tampered = c;
    tampered.subject = "something else"; // hashed field, hash NOT recomputed
    check(!tampered.integrity_ok(), "content hash detects the mutation");
    check_rejected(replay(tampered, ob), ReplayStatus::Error, "integrity_mismatch",
                   "an unrecomputed content hash is refused");

    const std::vector<std::string> malformed = {
        "",
        "{",
        "{\"schema\":\"dynamo.certificate/v2\"}",
        "[]",
        "{\"protocol\":\"dynamo.certificate/v2\",\"protocol\":\"x\"}",
        "{\"protocol\":\"dynamo.certificate/v2\",\"kind\":1}",
    };
    int refused = 0;
    for (const auto &text : malformed) {
        const ReplayResult r = replay_json(text, ob);
        if (!r.proof() && r.status == ReplayStatus::Error && r.code == "malformed_json")
            ++refused;
    }
    check(refused == static_cast<int>(malformed.size()),
          "all " + std::to_string(malformed.size()) +
              " malformed documents are refused as malformed_json");
}

static void test_assumptions_and_versions() {
    std::cout << "== adversarial: assumptions / model version ==\n";
    SemExpr src = e_bin(Op::Xor, vx(), vx());
    Obligation with = make_obligation(kKindRewrite, src, e_const(0, 8),
                                      {{"pure-total", "declared"}}, {{"x", 8}}, "xor");
    Obligation without = make_obligation(kKindRewrite, src, e_const(0, 8), {},
                                         {{"x", 8}}, "xor");
    Cert c = issue_chain(with, derive(with.source_sexp, {"XorSelf"}).steps, "xor",
                                "unit-test");
    check(replay(c, with).proof(), "the declared pure-total domain replays as Proved");

    Cert undeclared = issue_chain(
        without, derive(without.source_sexp, {"XorSelf"}).steps, "xor", "unit-test");
    check_rejected(replay(undeclared, without), ReplayStatus::Error, "assumption_missing",
                   "a record-dropping rule without the declared domain is refused");

    // AndSelf applied to a Load is not in the pure-total domain.
    SemExpr load = e_load(8, e_const(0, 8));
    Obligation effectful = make_obligation(kKindRewrite, e_bin(Op::And, load, load), load,
                                           {{"pure-total", "claimed"}}, {}, "and-self");
    Cert ce = issue_chain(effectful, {make_step("AndSelf", e_bin(Op::And, load, load),
                                                       load)},
                                 "and-self", "unit-test");
    check_rejected(replay(ce, effectful), ReplayStatus::Error, "assumption_violated",
                   "a pure-total claim over an effectful subtree is refused");

    Cert wrong_model = c;
    wrong_model.provenance.model_version = "2.0.0";
    wrong_model.seal();
    check_rejected(replay(wrong_model, with), ReplayStatus::Error, "model_version_mismatch",
                   "a certificate from another semantic-model line is refused");
}

struct Z3Checker : SmtChecker {
    std::string check(std::string_view script) const override {
        const char *tmp = std::getenv("TMPDIR");
        std::string pattern = std::string(tmp ? tmp : "/tmp") + "/dynamo-w13-smt-XXXXXX";
        std::vector<char> filename(pattern.begin(), pattern.end());
        filename.push_back('\0');
        char *path = filename.data();
        int fd = mkstemp(path);
        if (fd < 0) throw std::runtime_error("mkstemp failed");
        FILE *file = fdopen(fd, "w");
        if (!file) { close(fd); unlink(path); throw std::runtime_error("fdopen failed"); }
        bool ok = fwrite(script.data(), 1, script.size(), file) == script.size();
        ok = fclose(file) == 0 && ok;
        if (!ok) { unlink(path); throw std::runtime_error("query write failed"); }
        std::string quoted = "'";
        for (const char *p = path; *p; ++p)
            quoted += *p == '\'' ? "'\\''" : std::string(1, *p);
        std::string command = "z3 -smt2 " + quoted + "'";
        FILE *pipe = popen(command.c_str(), "r");
        if (!pipe) { unlink(path); throw std::runtime_error("z3 launch failed"); }
        char buf[128] = {};
        std::string reply;
        while (fgets(buf, sizeof(buf), pipe)) reply += buf;
        int status = pclose(pipe);
        unlink(path);
        if (status != 0) throw std::runtime_error("z3 failed");
        if (!reply.empty() && reply.back() == '\n') reply.pop_back();
        return reply;
    }
};

struct UnknownChecker : SmtChecker {
    std::string check(std::string_view) const override { return "unknown"; }
};

static void test_wide_rule_replay() {
    std::cout << "== checked quantified rules beyond the enumeration bound ==\n";
    SemExpr src = e_bin(Op::Add, e_var("x", 64), e_const(0, 64));
    Obligation ob = make_obligation(kKindRewrite, src, e_var("x", 64), {}, {{"x", 64}},
                                    "add-zero/64");
    Cert c = issue_chain(ob, derive(ob.source_sexp, {"AddZeroR"}).steps, "wide",
                                "unit-test");
    ReplayOptions strict;
    strict.require_machine_checked_rules = true;
    auto r = replay(c, ob, strict);
    check(r.proof() && r.machine_checked && r.soundness == "modular-polynomial-v1",
          "64-bit add-zero independently replays under strict policy");
    auto exhausted = strict;
    exhausted.max_polynomial_work = 1;
    check_rejected(replay(c, ob, exhausted), ReplayStatus::Unknown, "budget_exhausted",
                   "wide rule replay observes the polynomial work budget");

    const auto x = e_var("x", 64);
    const auto y = e_var("y", 64);
    const auto sum = e_bin(Op::Add, e_bin(Op::Mul, x, x), e_bin(Op::Mul, x, y));
    const auto factored = e_bin(Op::Mul, x, e_bin(Op::Add, x, y));
    const auto factor_ob = make_obligation(kKindRewrite, sum, factored,
        {{"pure-total", ""}}, {{"x", 64}, {"y", 64}}, "factor/64");
    const auto factor_chain = issue_chain(factor_ob,
        {make_step("FactorCommonLeft", sum, factored)}, "factor", "test");
    r = replay(factor_chain, factor_ob, strict);
    check(r.proof() && r.machine_checked && r.soundness == "modular-polynomial-v1",
          "factoring checks a nonlinear rule for both independent 64-bit metavariables");
    auto mismatch = factor_chain;
    mismatch.obligation.variables[0].width = 32;
    mismatch.seal();
    check_rejected(replay(mismatch, mismatch.obligation, strict), ReplayStatus::Error,
                   "structural_invalid", "the obligation cannot narrow a term variable");
    mismatch = factor_chain;
    mismatch.obligation.assumptions.clear();
    mismatch.seal();
    check_rejected(replay(mismatch, mismatch.obligation, strict), ReplayStatus::Error,
                   "assumption_missing", "a dropping rule requires its explicit premise");
    const auto narrow_y = e_var("y", 32);
    const auto mixed_sum = e_bin(Op::Add, e_bin(Op::Mul, x, x), e_bin(Op::Mul, x, narrow_y));
    const auto mixed_target = e_bin(Op::Mul, x, e_bin(Op::Add, x, narrow_y));
    const auto mixed = make_obligation(kKindRewrite, mixed_sum, mixed_target,
        {{"pure-total", ""}}, {{"x", 64}, {"y", 32}}, "factor/mixed");
    check_rejected(replay(issue_chain(mixed, {make_step("FactorCommonLeft", mixed_sum, mixed_target)},
                                      "mixed", "test"), mixed, strict), ReplayStatus::Error,
                   "premise_not_met", "declarations alone do not satisfy the rule width premise");
    mismatch = factor_chain;
    mismatch.evidence.steps[0].rule_version = "1-other";
    mismatch.seal();
    check_rejected(replay(mismatch, factor_ob, strict), ReplayStatus::Error,
                   "rule_version_mismatch", "rule version must match exactly");

    const auto div = e_bin(Op::UDiv, e_const(1, 8), e_const(256, 8));
    const auto sub = e_bin(Op::Sub, div, div);
    const auto zero = e_const(0, 8);
    const auto trapping = make_obligation(kKindRewrite, sub, zero, {{"pure-total", ""}}, {},
                                         "masked-divisor");
    check_rejected(replay(issue_chain(trapping, {make_step("SubSelfZero", sub, zero)}, "div", "test"),
                          trapping, strict), ReplayStatus::Error, "assumption_violated",
                   "a nonzero literal that masks to zero is a trapping substitution");
    const auto malformed = sexp_to_expr("(Not 64)");
    const auto malformed_src = e_bin(Op::Add, malformed, e_const(0, 64));
    const auto malformed_ob = make_obligation(kKindRewrite, malformed_src, malformed, {}, {},
                                              "malformed-substitution");
    check_rejected(replay(issue_chain(malformed_ob, {make_step("AddZeroR", malformed_src, malformed)},
                                      "malformed", "test"), malformed_ob, strict),
                   ReplayStatus::Unknown, "unsupported_rule_semantics",
                   "wide replay does not generalize a malformed substitution");

    const auto notnot = e_unary(Op::Not, e_unary(Op::Not, x));
    const auto bitwise = make_obligation(kKindRewrite, notnot, x, {}, {{"x", 64}}, "not-not/64");
    const auto bc = issue_chain(bitwise, {make_step("NotNotElim", notnot, x)}, "bitwise", "test");
    check_rejected(replay(bc, bitwise, strict), ReplayStatus::Unknown, "domain_too_large",
                   "unsupported bitwise rule fails closed under strict replay");
    Z3Checker z3;
    strict.smt_checker = &z3;
    strict.require_machine_checked_rules = false;
    check(!replay(bc, bitwise, strict).proof(), "binding a solver alone does not grant trust");
    strict.trust_smt_checker_for_rules = true;
    strict.require_machine_checked_rules = true;
    check(!replay(bc, bitwise, strict).proof(), "strict mode rejects trusted solver results");
    strict.require_machine_checked_rules = false;
    const bool have_z3 = std::system("command -v z3 >/dev/null 2>&1") == 0;
    if (have_z3) {
        r = replay(bc, bitwise, strict);
        check(r.proof() && !r.machine_checked && r.soundness == "trusted-smt",
              "64-bit bitwise identity checked by explicitly trusted Z3 [" + r.detail + "]");
    } else {
        std::cout << "SKIP: Z3 not found; wide solver integration checks\n";
    }
    SemExpr zz = e_var("z", 64), aa = e_var("a", 64);
    SemExpr ab = e_bin(Op::Add, zz, aa);
    SemExpr ba = e_bin(Op::Add, aa, zz);
    Obligation comm = make_obligation(kKindRewrite, ab, ba,
                                      {{"pure-total", ""}}, {{"z", 64}, {"a", 64}},
                                      "commute/64");
    Cert cc = issue_chain(comm, {make_step("CommutativeSort", ab, ba)}, "commute", "test");
    const auto cr = replay(cc, comm, strict);
    check(cr.proof() && cr.machine_checked && cr.soundness == "modular-polynomial-v1",
          "64-bit two-variable commutativity checks without consulting Z3");
    UnknownChecker unknown;
    strict.smt_checker = &unknown;
    check_rejected(replay(bc, bitwise, strict), ReplayStatus::Unknown, "solver_inconclusive",
                   "solver unknown never proves a wide identity");

    SemExpr wide = e_var("x", 64);
    SemExpr false_rhs = e_bin(Op::Add, wide, e_const(1, 64));
    Obligation bad = make_obligation(kKindRewrite, src, false_rhs, {}, {{"x", 64}}, "bad");
    Cert forged = issue_chain(bad, {make_step("AddZeroR", src, false_rhs)}, "bad", "test");
    strict.smt_checker = &z3;
    check(!replay(forged, bad, strict).proof(),
          "fabricated wide rule result rejected even with trusted Z3");
    forged.evidence.kind = EvidenceKind::Counterexample;
    forged.evidence.steps.clear();
    forged.evidence.counterexample = {{"x", 0}};
    forged.seal();
    check(replay(forged, bad, strict).refutation(), "64-bit false target refuted by x=0");

    Obligation eff = make_obligation(kKindEquivalence, e_load(8, e_const(0, 8)),
                                     e_const(0, 8), {}, {}, "effect");
    check_rejected(replay(issue_enumeration(eff, "effect", "test"), eff),
                   ReplayStatus::Unknown, "unsupported_semantics",
                   "enumeration cannot prove effectful terms by comparing values only");

    Rule closed;
    closed.lhs_pat = PatternParser("(Const 8 0)").parse();
    closed.rhs_pat = PatternParser("(Const 8 1)").parse();
    auto closed_check = dynamo::sem::cert::detail::check_rule_soundness(closed, {}, 1);
    check(closed_check.checked && !closed_check.sound,
          "closed false rule is evaluated rather than assumed sound");
}

static void test_counterexample_evidence() {
    std::cout << "== counterexample evidence ==\n";
    Obligation ob = make_obligation(kKindEquivalence, e_bin(Op::Add, vx(), e_const(1, 8)),
                                    e_bin(Op::Add, vx(), e_const(2, 8)), {}, {{"x", 8}},
                                    "false/add");
    Cert c = issue_chain(ob, {}, "cex", "unit-test");
    c.evidence.kind = EvidenceKind::Counterexample;
    c.evidence.counterexample = {{"x", 0}};
    c.seal();
    const ReplayResult r = replay(c, ob);
    check(r.status == ReplayStatus::Disproved && r.refutation(),
          "a re-executed witness refutes the false obligation [" + r.detail + "]");

    Cert weak = c;
    weak.obligation.target_sexp = weak.obligation.source_sexp;
    weak.seal();
    check_rejected(replay(weak, weak.obligation), ReplayStatus::Unknown,
                   "counterexample_not_refuting",
                   "a witness that does not refute is refused");

    Cert partial = c;
    partial.evidence.counterexample.clear();
    partial.evidence.counterexample = {{"y", 1}};
    partial.seal();
    check_rejected(replay(partial, ob), ReplayStatus::Unknown,
                   "counterexample_not_refuting",
                   "a witness missing a variable assignment is refused");
}

static void test_v1_metadata_is_not_a_certificate() {
    std::cout << "== v1 self-hash metadata is not accepted ==\n";
    // Exactly what the frozen sem::Certificate emits (a self-hash + verdict).
    dynamo::sem::Certificate v1;
    v1.kind = "rewrite";
    v1.subject = "add-zero";
    v1.source_hash = 11;
    v1.target_hash = 22;
    v1.verdict = Verdict::Proved;
    v1.evidence = dynamo::sem::Certificate::compute_evidence(11, 22, Verdict::Proved, "add-zero",
                                                     {"AddZeroR"});
    v1.solver = "canonicalization";
    v1.rules = {"AddZeroR"};
    check(v1.independently_checkable() && v1.is_proof(),
          "the frozen v1 record still self-reports as an independent proof");
    const ReplayResult r = replay_json(v1.to_json(), chain_obligation());
    check(!r.proof() && r.status == ReplayStatus::Error,
          "the v2 engine refuses the v1 self-hash document [" + r.code + "]");
}

// ---------------------------------------------------------------------------
// W06 adapter (dynamo.pipeline-replay/v1, scheme exhaustive-bitvector)
// ---------------------------------------------------------------------------
static std::string pipeline_doc(const std::string &obligation, const std::string &kind,
                                const std::string &verdict, unsigned width,
                                const std::string &lhs, const std::string &rhs,
                                const std::string &scheme = "exhaustive-bitvector",
                                EntityId source_hash = 111,
                                EntityId target_hash = 222) {
    json::J j = json::J::O();
    j.obj.emplace_back("protocol", json::J::S("dynamo.pipeline-replay/v1"));
    j.obj.emplace_back("version", json::J::S("1.0.0"));
    j.obj.emplace_back("obligation", json::J::S(obligation));
    j.obj.emplace_back("kind", json::J::S(kind));
    j.obj.emplace_back("source_hash", json::J::I((long long)source_hash));
    j.obj.emplace_back("target_hash", json::J::I((long long)target_hash));
    j.obj.emplace_back("verdict", json::J::S(verdict));
    j.obj.emplace_back("solver", json::J::S("exhaustive-bitvector"));
    json::J dom = json::J::O();
    dom.obj.emplace_back("width", json::J::I(static_cast<long long>(width)));
    json::J vars = json::J::A();
    vars.arr.push_back(json::J::S("a"));
    dom.obj.emplace_back("variables", std::move(vars));
    j.obj.emplace_back("domain", std::move(dom));
    json::J rep = json::J::O();
    rep.obj.emplace_back("scheme", json::J::S(scheme));
    rep.obj.emplace_back("lhs", json::J::S(lhs));
    rep.obj.emplace_back("rhs", json::J::S(rhs));
    j.obj.emplace_back("replay", std::move(rep));
    j.obj.emplace_back("evidence", json::J::S("1234567890"));
    return json::write(j);
}

static void test_pipeline_adapter() {
    std::cout << "== W06 adapter: dynamo::cert::replay ==\n";
    const std::string lhs = "(Add 8 (Var 8 \"a\") (Const 8 0))";
    const std::string rhs = "(Var 8 \"a\")";
    // The adapter binds a witness to the artifacts the caller names, so the
    // request hashes must be derived from the artifact terms (the strict
    // pipeline's convention), not arbitrary integers.
    auto semhash = [](const std::string &canonical) {
        return stable_id(std::string("dynamo.semantics/v1|") + canonical);
    };
    const EntityId lhs_h = semhash(lhs);
    const EntityId rhs_h = semhash(rhs);

    dynamo::cert::ReplayRequest req;
    req.obligation.id = "obligation:rewrite:model->program";
    req.obligation.kind = "rewrite";
    req.obligation.source_hash = lhs_h;
    req.obligation.target_hash = rhs_h;
    req.obligation.domain.width = 8;
    req.obligation.domain.variables = {"a"};

    req.certificate_json = pipeline_doc(req.obligation.id, "rewrite", "proved", 8, lhs, rhs,
                                        "exhaustive-bitvector", lhs_h, rhs_h);
    auto r = dynamo::cert::replay(req);
    check(r.status == dynamo::cert::ReplayResult::Status::Verified,
          "adapter verifies a witness replayed over the whole domain [" + r.reason + "]");
    check(r.replay_hash != 0, "adapter reports a deterministic replay hash");

    req.certificate_json = pipeline_doc(req.obligation.id, "rewrite", "proved", 8,
                                        "(Add 8 (Var 8 \"a\") (Const 8 1))",
                                        "(Add 8 (Var 8 \"a\") (Const 8 2))",
                                        "exhaustive-bitvector", lhs_h, rhs_h);
    check(dynamo::cert::replay(req).status == dynamo::cert::ReplayResult::Status::Rejected,
          "adapter rejects a false witness");

    // A tautological witness that claims the real artifacts' hashes must be
    // refused: the witness is not the transition the hashes name.
    req.certificate_json = pipeline_doc(req.obligation.id, "rewrite", "proved", 8,
                                        "(Var 8 \"a\")", "(Var 8 \"a\")",
                                        "exhaustive-bitvector", lhs_h, rhs_h);
    check(dynamo::cert::replay(req).status == dynamo::cert::ReplayResult::Status::Rejected,
          "adapter rejects a tautological witness bound to unrelated artifact hashes");

    req.certificate_json = pipeline_doc(req.obligation.id, "rewrite", "proved", 8, lhs, rhs,
                                        "trust-me", lhs_h, rhs_h);
    check(dynamo::cert::replay(req).status ==
              dynamo::cert::ReplayResult::Status::Unsupported,
          "adapter refuses an unknown replay scheme (never Verified)");

    req.certificate_json = pipeline_doc("obligation:other", "rewrite", "proved", 8, lhs, rhs,
                                        "exhaustive-bitvector", lhs_h, rhs_h);
    check(dynamo::cert::replay(req).status == dynamo::cert::ReplayResult::Status::Rejected,
          "adapter rejects a certificate for a different obligation");

    req.certificate_json = pipeline_doc(req.obligation.id, "rewrite", "unknown", 8, lhs, rhs,
                                        "exhaustive-bitvector", lhs_h, rhs_h);
    check(dynamo::cert::replay(req).status == dynamo::cert::ReplayResult::Status::Rejected,
          "adapter rejects a non-proof-grade declared verdict");
}

int main() {
    std::cout << "W05 certificate replay standalone test\n";
    test_positive_chain();
    test_positive_pure_total_and_enumeration();
    test_rule_table_soundness();
    test_forged_verdict();
    test_checksum_valid_but_unreplayable();
    test_different_obligation();
    test_tampered_rule();
    test_integrity_and_malformed();
    test_assumptions_and_versions();
    test_wide_rule_replay();
    test_counterexample_evidence();
    test_v1_metadata_is_not_a_certificate();
    test_pipeline_adapter();
    std::cout << "---- " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed ----\n";
    if (g_failures) {
        std::cout << "RESULT: FAIL (" << g_failures << " failing)\n";
        return 1;
    }
    std::cout << "RESULT: PASS\n";
    return 0;
}
