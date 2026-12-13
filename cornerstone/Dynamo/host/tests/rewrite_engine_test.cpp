// A05 standalone test — generic rewriting / optimization over the canonical
// SemanticModel. Compiles & runs in ISOLATION with only <dynamo/semantic.hpp>
// + <dynamo/rewrite_engine.hpp>:
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//        host/tests/rewrite_engine_test.cpp -o /tmp/a05_test && /tmp/a05_test

#include <dynamo/semantic.hpp>
#include <dynamo/rewrite_engine.hpp>

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace dynamo::sem;
using namespace dynamo::sem::a05;

static int g_pass = 0, g_fail = 0;
static void check(bool cond, const std::string &msg) {
    if (cond) { ++g_pass; std::cout << "PASS: " << msg << "\n"; }
    else      { ++g_fail; std::cout << "FAIL: " << msg << "\n"; }
}

// Load the A00-owned wave dialect demonstration model (read-only). Fall back to
// an equivalent programmatically-built model if the file is unavailable, so the
// test is self-contained and deterministic.
static SemanticModel load_wave_model() {
    const char *paths[] = {
        "examples/09-wave-dialect/dialect.sem.json",
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A05/cornerstone/Dynamo/"
        "examples/09-wave-dialect/dialect.sem.json",
    };
    for (auto p : paths) {
        std::ifstream f(p);
        if (f) {
            std::stringstream ss; ss << f.rdbuf();
            try { return SemanticModel::from_json(ss.str()); } catch (...) {}
        }
    }
    // Fallback: wave-like model with wadd/wmul/wand marked Commutative.
    SemanticModel m("wave", kModelVersion);
    auto mk = [&](const char *name, SemExpr s, std::vector<Trait> tr) {
        OperationDecl o; o.name = name; o.representation = "wave"; o.semantics = std::move(s);
        o.traits = std::move(tr);
        o.effects.add(Effect::Pure);
        o.operands.push_back(Operand{"a", t_int(32)});
        o.operands.push_back(Operand{"b", t_int(32)});
        o.results.push_back(Operand{"r", t_int(32)});
        m.add_operation(o);
    };
    mk("wadd", e_bin(Op::Add, e_var("a", 32), e_var("b", 32)),
       {Trait::Commutative, Trait::Associative, Trait::Pure});
    mk("wmul", e_bin(Op::Mul, e_var("a", 32), e_var("b", 32)),
       {Trait::Commutative, Trait::Associative, Trait::Pure});
    mk("wand", e_bin(Op::And, e_var("a", 32), e_var("b", 32)),
       {Trait::Commutative, Trait::Idempotent, Trait::Pure});
    mk("wsub", e_bin(Op::Sub, e_var("a", 32), e_var("b", 32)), {Trait::Pure});
    return m;
}

static bool has_rule(const std::vector<RewriteRule> &rs, const std::string &name) {
    for (const auto &r : rs) if (r.name == name) return true;
    return false;
}
static const RewriteRule *find_rule(const std::vector<RewriteRule> &rs, const std::string &name) {
    for (const auto &r : rs) if (r.name == name) return &r;
    return nullptr;
}

int main() {
    std::cout << "=== A05 rewrite_engine standalone test ===\n";
    Budget budget{};                       // generous default budget
    SemanticModel model = load_wave_model();
    check(model.size() >= 4, "wave model loaded (ops=" + std::to_string(model.size()) + ")");

    // ---- 1. derive_rules from TRAITS + algebraic identities ----------------
    std::vector<RewriteRule> rules = derive_rules(model);
    check(!rules.empty(), "derive_rules returns non-empty rule set (n=" +
                          std::to_string(rules.size()) + ")");
    check(has_rule(rules, "wadd_commute"), "derive_rules: commutativity for wadd");
    check(has_rule(rules, "wmul_commute"), "derive_rules: commutativity for wmul");
    check(has_rule(rules, "wand_commute"), "derive_rules: commutativity for wand");
    check(!has_rule(rules, "wsub_commute"),
          "derive_rules: NO (unsound) commutativity rule for non-commutative wsub");
    check(has_rule(rules, "add_zero_32"), "derive_rules: algebraic identity add_zero_32");
    check(has_rule(rules, "mul_pow2_to_shl_32"),
          "derive_rules: algebraic identity mul_pow2_to_shl_32");

    // ---- 2. SOUND add-zero rewrite is APPLIED with a proof-grade cert ------
    // program: (Add 32 (Var 32 "x") (Const 32 0))
    SemExpr add_zero_prog = e_bin(Op::Add, e_var("x", 32), e_const(0, 32));
    RewriteRule add_zero_rule;
    add_zero_rule.name = "add_zero_test";
    add_zero_rule.pattern = e_bin(Op::Add, e_var("$x", 32), e_const(0, 32));
    add_zero_rule.replacement = e_var("$x", 32);
    add_zero_rule.guard = "true";

    RewriteOutcome sound = apply(model, add_zero_prog, add_zero_rule, budget);
    check(sound.status == RewriteStatus::Applied, "sound add-zero rewrite -> status Applied");
    check(sound.certificate.is_proof(), "sound rewrite: certificate.is_proof() == true");
    check(sound.certificate.independently_checkable(),
          "sound rewrite: certificate.independently_checkable() == true");
    check(sound.certificate.verdict == Verdict::Certified ||
          sound.certificate.verdict == Verdict::Proved,
          "sound rewrite: verdict is proof-grade (Certified/Proved), verdict=" +
              std::string(to_string(sound.certificate.verdict)));
    // "after == canonical original": the rewritten expr equals the sound
    // canonical normal form of the original program.
    std::string canon_orig = expr_to_sexp(canonicalize(add_zero_prog, budget));
    check(expr_to_sexp(sound.after) == canon_orig,
          "sound rewrite: after == canonicalize(original) == " + canon_orig);
    check(check_certificate(sound.certificate, sound.before, sound.after, budget),
          "sound rewrite: certificate passes independent re-check");

    // ---- 3. UNSOUND rewrite is REJECTED (verdict NOT proof-grade) ----------
    // add x 0 -> add x 1 (changes semantics; canonical forms differ).
    RewriteRule unsound_rule;
    unsound_rule.name = "add_one_cheat";
    unsound_rule.pattern = e_bin(Op::Add, e_var("$x", 32), e_const(0, 32));
    unsound_rule.replacement = e_bin(Op::Add, e_var("$x", 32), e_const(1, 32));
    unsound_rule.guard = "true";
    RewriteOutcome bad = apply(model, add_zero_prog, unsound_rule, budget);
    check(bad.status == RewriteStatus::Rejected, "unsound rewrite -> status Rejected");
    check(!bad.certificate.is_proof(), "unsound rewrite: certificate verdict NOT proof-grade");
    check(bad.certificate.verdict == Verdict::Unknown,
          "unsound rewrite: verdict is Unknown");
    check(expr_to_sexp(bad.after) == expr_to_sexp(bad.before),
          "unsound rewrite: program left unchanged (not adopted)");
    check(bad.reason.find("equivalence not established") != std::string::npos,
          "unsound rewrite: reason records unestablished equivalence");

    // ---- 4. TAMPERED certificate -> not adopted ---------------------------
    Certificate tampered = sound.certificate;
    tampered.evidence += "X";              // corrupt evidence
    check(!tampered.independently_checkable(),
          "tampered certificate: independently_checkable() == false");
    check(!check_certificate(tampered, add_zero_prog, sound.after, budget),
          "tampered certificate: independent check rejects it");
    // Feed the tampered certificate back through the external-discharge path:
    // an authoritative, tampered proof must NOT be adopted (no fallback).
    RewriteRule ext_tampered = add_zero_rule;
    ext_tampered.proof = tampered;
    RewriteOutcome t_out = apply(model, add_zero_prog, ext_tampered, budget);
    check(t_out.status == RewriteStatus::Rejected,
          "tampered external certificate -> status Rejected (not adopted)");
    check(!t_out.certificate.is_proof(),
          "tampered external certificate: verdict NOT proof-grade");

    // A VALID external certificate (stands in for A06/blackstone/libeqsat
    // discharge) IS adopted when independently re-checked.
    RewriteRule ext_valid = add_zero_rule;
    ext_valid.proof = sound.certificate;
    RewriteOutcome v_out = apply(model, add_zero_prog, ext_valid, budget);
    check(v_out.status == RewriteStatus::Applied,
          "valid external certificate -> status Applied (A06/libeqsat binding)");

    // ---- 5. Guard + computed wildcard (mul by power of two -> shl) --------
    const RewriteRule *mp = find_rule(rules, "mul_pow2_to_shl_32");
    if (mp) {
        SemExpr mul4 = e_bin(Op::Mul, e_var("x", 32), e_const(4, 32));
        RewriteOutcome r = apply(model, mul4, *mp, budget);
        check(r.status == RewriteStatus::Applied,
              "mul-by-4 (power of two) -> shl: Applied via proved canonicalization");
        std::string want = expr_to_sexp(e_bin(Op::Shl, e_var("x", 32), e_const(2, 32)));
        check(expr_to_sexp(r.after) == want,
              "mul-by-4 rewritten to " + want);
        // Guard failure: 3 is NOT a power of two -> rejected.
        SemExpr mul3 = e_bin(Op::Mul, e_var("x", 32), e_const(3, 32));
        RewriteOutcome g = apply(model, mul3, *mp, budget);
        check(g.status == RewriteStatus::Rejected,
              "is_power_of_two guard rejects a non-power-of-two constant");
        check(g.reason.find("guard") != std::string::npos,
              "guard rejection reason recorded");
    } else {
        check(false, "mul_pow2_to_shl_32 rule present");
    }

    // Parameterized predicates keep their internal comma and reject malformed
    // numbers/arity rather than interpreting them as zero.
    RewriteRule guarded = add_zero_rule;
    guarded.pattern = e_bin(Op::Add, e_var("$x", 32), e_var("$k", 32));
    guarded.guard = "is_const($k) & eq($k, 0) & fits_signed($k, 8)";
    check(apply(model, add_zero_prog, guarded, budget).status == RewriteStatus::Applied,
          "parameterized guards accept valid arguments");
    for (const char *guard : {"eq($k)", "eq($k,nope)", "eq($k,0junk)",
                              "eq($k,0)junk", "is_const($k,0)",
                              "fits_signed($k,)", "eq($k,0,1)"}) {
        guarded.guard = guard;
        check(apply(model, add_zero_prog, guarded, budget).status == RewriteStatus::Rejected,
              std::string("malformed guard rejected: ") + guard);
    }

    // ---- 6. A TRAIT-derived commutativity rule is adoptable ---------------
    const RewriteRule *comm = find_rule(rules, "wadd_commute");
    if (comm) {
        SemExpr ab = e_bin(Op::Add, e_var("a", 32), e_var("b", 32));
        RewriteOutcome c = apply(model, ab, *comm, budget);
        check(c.status == RewriteStatus::Applied,
              "wadd_commute (derived from Commutative trait) -> Applied");
        check(c.certificate.is_proof() && c.certificate.independently_checkable(),
              "commutativity rewrite carries proof-grade, independently checkable cert");
    } else {
        check(false, "wadd_commute rule present");
    }

    // ---- 7. Budget bounds unbounded rule application ----------------------
    Budget tiny; tiny.max_steps = 1; tiny.max_nodes = 100000; tiny.max_depth = 32;
    RewriteOutcome b_out = apply(model, add_zero_prog, add_zero_rule, tiny);
    check(b_out.status == RewriteStatus::Rejected,
          "tiny max_steps budget -> Rejected (no unbounded application)");
    check(b_out.reason.find("budget") != std::string::npos,
          "budget rejection reason recorded");
    FixpointResult fp = rewrite_fixpoint(model, add_zero_prog, {add_zero_rule}, tiny);
    check(fp.rewrites <= tiny.max_steps,
          "rewrite_fixpoint respects max_steps cap");
    RewriteRule identity{"identity", e_var("$x", 32), e_var("$x", 32), "true"};
    FixpointResult stable = rewrite_fixpoint(model, e_var("x", 32), {identity}, budget);
    check(stable.rewrites == 0, "identity rule does not count as a fixpoint rewrite");
    FixpointResult with_identity = rewrite_fixpoint(model, add_zero_prog,
                                                     {identity, add_zero_rule}, budget);
    check(with_identity.rewrites == 1 &&
          expr_to_sexp(with_identity.expr) == expr_to_sexp(e_var("x", 32)),
          "identity rule does not consume the fixpoint rewrite budget");

    // ---- 8. Strongly typed verdicts (no stringly truth) -------------------
    check(to_string(Verdict::Certified) == std::string_view("certified") &&
          to_string(Verdict::Proved) == std::string_view("proved") &&
          is_proof_grade(Verdict::Proved) && is_proof_grade(Verdict::Certified) &&
          !is_proof_grade(Verdict::Unknown) &&
          !is_proof_grade(Verdict::Conditional) &&
          !is_proof_grade(Verdict::TrustedAssumption),
          "strongly typed Verdict / is_proof_grade semantics");

    std::cout << "=== " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail ? 1 : 0;
}
