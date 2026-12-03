// W3 standalone test — A09 additive lowering/lifting scope extensions.
// Compiles & runs in ISOLATION with only <dynamo/semantic.hpp> + <dynamo/lowering.hpp>.
//
//   cd $DYN
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/lowering_ext_test.cpp -o /tmp/lowering_ext_test && /tmp/lowering_ext_test
//   (optional argv[1] = example dir, default examples/09-wave-dialect)
//
// Additive-only: confirms the EXISTING a09::verify_lowering still returns the
// SAME proof-grade result, then exercises the NEW lift() / verify_lowering_ext()
// / recheck_ext_certificate() APIs. Fully deterministic, prints PASS lines.

#include <dynamo/semantic.hpp>
#include <dynamo/lowering.hpp>

#include <fstream>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace dynamo::sem;

static int g_failures = 0;
static void check(bool cond, const std::string &msg) {
    if (cond) std::cout << "PASS: " << msg << "\n";
    else { std::cout << "FAIL: " << msg << "\n"; ++g_failures; }
}

// --------------------------------------------------------------------------
// Small custom models with memory / state / call correspondences, built
// programmatically from the frozen canonical model (no JSON parsing needed).
// --------------------------------------------------------------------------
static const char *kMixed =
    R"SEXP((Seq 32 (Store 0 (Var 32 "p") (Var 32 "v")) (StateWrite 0 "s" (Load 32 (Var 32 "p"))) (Call 32 "h" (StateRead 32 "s")) (StateRead 32 "s")))SEXP";
static const char *kSeq =
    R"SEXP((Seq 32 (Add 32 (Var 32 "a") (Var 32 "b")) (Mul 32 (Var 32 "a") (Var 32 "b"))))SEXP";
static const char *kPure = R"SEXP((Add 32 (Var 32 "a") (Var 32 "b")))SEXP";
static const char *kLoadA = R"SEXP((Load 32 (Var 32 "a")))SEXP";
static const char *kLoadB = R"SEXP((Load 32 (Var 32 "b")))SEXP";

static OperationDecl mk_op(const std::string &name, const char *semsexp,
                           std::initializer_list<Effect> fx) {
    OperationDecl o;
    o.name = name;
    o.representation = "custom";
    o.traits = {Trait::Terminating};
    for (auto e : fx) o.effects.add(e);
    o.results = {Operand{"r", t_int(32)}};
    o.semantics = sexp_to_expr(semsexp);
    return o;
}

static SemanticModel rich_model(const std::string &model_name) {
    SemanticModel m(model_name);
    m.add_operation(mk_op("mixed", kMixed, {Effect::ReadsMemory,
                    Effect::WritesMemory, Effect::StateRead,
                    Effect::StateWrite, Effect::External}));
    m.add_operation(mk_op("seqop", kSeq, {Effect::Pure}));
    m.add_operation(mk_op("pure", kPure, {Effect::Pure}));
    return m;
}

static std::string read_first(std::initializer_list<std::string> paths) {
    for (const auto &p : paths) {
        std::ifstream f(p);
        if (f) { std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
    }
    return {};
}

int main(int argc, char **argv) {
    const std::string base = argc > 1 ? argv[1] : "examples/09-wave-dialect";
    const std::string abs_w3 =
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/W3/cornerstone/Dynamo/examples/09-wave-dialect/";
    const std::string abs_a09 =
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A09/cornerstone/Dynamo/examples/09-wave-dialect/";
    auto read = [&](const char *f) {
        return read_first({base + "/" + f,
                           std::string("examples/09-wave-dialect/") + f,
                           abs_w3 + f, abs_a09 + f});
    };
    std::string wave_text = read("dialect.sem.json");
    std::string ta_text = read("threeaddr.sem.json");
    std::string c_text = read("contracts/lowering.contract.json");

    check(!wave_text.empty() && !ta_text.empty() && !c_text.empty(),
          "loaded wave/threeaddr/contract example files");

    SemanticModel wave, threeaddr;
    try {
        wave = SemanticModel::from_json(wave_text);
        threeaddr = SemanticModel::from_json(ta_text);
    } catch (const std::exception &e) {
        std::cout << "FAIL: from_json threw: " << e.what() << "\n";
        return 1;
    }
    a09::LoweringContract wave_contract = a09::parse_contract(c_text);
    check(wave_contract.mapping.size() == 11, "wave contract has 11 pairs");

    Budget budget;

    // =====================================================================
    // (0) ADDITIVE SAFETY: the EXISTING verify_lowering is unchanged.
    // =====================================================================
    a09::LoweringOutcome vlow = a09::verify_lowering(wave, threeaddr,
                                                     wave_contract, budget);
    check(vlow.ok && is_proof_grade(vlow.verdict),
          "EXISTING verify_lowering still returns proof-grade (additive safety)");
    check(vlow.certificates.size() == 11,
          "EXISTING verify_lowering still emits 11 certificates");
    bool vlow_ok = true;
    for (const auto &c : vlow.certificates)
        vlow_ok &= c.independently_checkable() && a09::recheck_certificate(c);
    check(vlow_ok, "EXISTING verify_lowering certificates still recheck");

    // Extended engine ALSO proves the standard wave->threeaddr contract.
    a09::LoweringOutcome vlow_ext = a09::verify_lowering_ext(wave, threeaddr,
                                                             wave_contract, budget);
    check(vlow_ext.ok && is_proof_grade(vlow_ext.verdict),
          "verify_lowering_ext ALSO proves the standard wave->threeaddr contract");
    bool ext_all = true;
    for (const auto &c : vlow_ext.certificates)
        ext_all &= c.independently_checkable() && a09::recheck_ext_certificate(c);
    check(ext_all, "all standard-contract ext certificates independently checkable + recheck");

    // =====================================================================
    // (1) lift(): BIDIRECTIONAL (round-trip) lowering + lifting.
    // =====================================================================
    a09::LiftOutcome lo = a09::lift(wave, threeaddr, wave_contract, budget);
    check(lo.ok == true, "lift() -> ok=true");
    check(is_proof_grade(lo.verdict),
          "lift() verdict is proof-grade (Certified/Proved)");
    check(lo.certificates.size() == 22,
          "lift() carries certificates from BOTH directions (11+11)");
    bool lo_checkable = true, lo_recheck = true;
    for (const auto &c : lo.certificates) {
        lo_checkable &= c.independently_checkable();
        lo_recheck &= a09::recheck_certificate(c); // retagged lowering certs
    }
    check(lo_checkable, "every lift certificate independently_checkable() == true");
    check(lo_recheck, "every lift certificate recheck_certificate() == true");
    check(lo.detail.find("NOT THE PROOF") != std::string::npos,
          "lift detail states bounded evaluation is NOT THE PROOF");
    check(lo.detail.find("Direction 1 lowering") != std::string::npos &&
          lo.detail.find("Direction 2 lifting") != std::string::npos,
          "lift detail names BOTH directions");

    // Broken forward mapping -> NOT proof-grade.
    a09::LoweringContract broken = wave_contract;
    for (auto &m : broken.mapping)
        if (std::get<0>(m) == "wadd") std::get<1>(m) = "sub";
    a09::LiftOutcome lb = a09::lift(wave, threeaddr, broken, budget);
    check(!lb.ok && !is_proof_grade(lb.verdict),
          "BROKEN forward mapping -> lift NOT proof-grade");

    // One-directional mapping (empty explicit inverse) -> NOT proof-grade.
    a09::LoweringContract empty_inverse;
    a09::LiftOutcome l1 = a09::lift(wave, threeaddr, wave_contract,
                                    empty_inverse, budget);
    check(!l1.ok && !is_proof_grade(l1.verdict),
          "ONE-DIRECTIONAL (no lifting inverse) -> lift NOT proof-grade");
    check(l1.detail.find("NOT proof-grade") != std::string::npos ||
          l1.detail.find("not proof-grade") != std::string::npos ||
          l1.detail.find("Overall verdict: unknown") != std::string::npos,
          "one-directional lift detail reflects refusal");

    // =====================================================================
    // (2) verify_lowering_ext(): RICHER memory/state/call + SEQUENCE pairs.
    // =====================================================================
    SemanticModel rich_src = rich_model("stateful");
    SemanticModel rich_dst = rich_model("lowered");
    a09::LoweringContract rc;
    rc.source = "stateful";
    rc.target = "lowered";
    rc.mapping = {
        {"mixed", "mixed", "effectful"},   // Load/Store/StateRead/StateWrite/Call
        {"seqop", "seqop", "sequence"},    // multi-instruction Seq
        {"pure",  "pure",  "identity"},    // pure single-certificate path
    };
    a09::LoweringOutcome rr = a09::verify_lowering_ext(rich_src, rich_dst,
                                                       rc, budget);
    check(rr.ok == true, "verify_lowering_ext SOUND richer case -> ok=true");
    check(is_proof_grade(rr.verdict),
          "verify_lowering_ext SOUND richer case -> proof-grade verdict");
    check(rr.certificates.size() == 7,
          "richer(3)+sequence(3)+pure(1) = 7 compositional obligation certificates");
    bool rr_ok = true;
    for (const auto &c : rr.certificates) {
        rr_ok &= (c.kind == "lowering_ext");
        rr_ok &= c.independently_checkable();
        rr_ok &= a09::recheck_ext_certificate(c);
        rr_ok &= (c.verdict == Verdict::Certified);
    }
    check(rr_ok, "all 7 SOUND certificates: kind=lowering_ext, checkable, recheck, Certified");
    check(rr.detail.find("effect") != std::string::npos &&
          rr.detail.find("definedness") != std::string::npos &&
          rr.detail.find("observable-state") != std::string::npos,
          "detail documents the three LOCAL obligations");
    check(rr.detail.find("NOT THE PROOF") != std::string::npos,
          "ext detail states bounded evaluation is NOT THE PROOF");

    // Tamper a certificate -> rejected (independent check).
    Certificate tampered = rr.certificates[0];
    tampered.source_hash ^= 0x1ULL;
    check(!tampered.independently_checkable(),
          "tampered (hash-flipped) ext cert independently_checkable()==false");
    check(!a09::recheck_ext_certificate(tampered),
          "recheck_ext_certificate(tampered)==false");
    Certificate tampered_ev = rr.certificates[0];
    tampered_ev.evidence = "0";
    check(!tampered_ev.independently_checkable(),
          "evidence-tampered ext cert independently_checkable()==false");

    // ---- UNSOUND case A: effect incompatibility (declared effects differ) ----
    {
        SemanticModel s("ua_src"), d("ua_dst");
        s.add_operation(mk_op("ld", kLoadA, {Effect::ReadsMemory}));
        d.add_operation(mk_op("ld", kLoadA, {Effect::WritesMemory}));
        a09::LoweringContract ca; ca.source = "ua_src"; ca.target = "ua_dst";
        ca.mapping = {{"ld", "ld", "effectful"}};
        a09::LoweringOutcome ra = a09::verify_lowering_ext(s, d, ca, budget);
        check(!ra.ok && !is_proof_grade(ra.verdict) &&
              ra.verdict == Verdict::Unknown,
              "UNSOUND effect incompatibility -> Unknown / ok=false (never proved)");
        bool found_unknown = false, found_certified_recheck = true;
        for (const auto &c : ra.certificates) {
            if (c.subject.find("#effect") != std::string::npos &&
                c.verdict == Verdict::Unknown) found_unknown = true;
            found_certified_recheck &= a09::recheck_ext_certificate(c);
        }
        check(found_unknown, "the #effect obligation specifically failed");
        check(found_certified_recheck,
              "unsound-case certificates still internally consistent under recheck");
    }

    // ---- UNSOUND case B: observable-state mismatch (canonical forms differ) ----
    {
        SemanticModel s("ub_src"), d("ub_dst");
        s.add_operation(mk_op("ld", kLoadA, {Effect::ReadsMemory}));
        d.add_operation(mk_op("ld", kLoadB, {Effect::ReadsMemory}));
        a09::LoweringContract cb; cb.source = "ub_src"; cb.target = "ub_dst";
        cb.mapping = {{"ld", "ld", "effectful"}};
        a09::LoweringOutcome rb = a09::verify_lowering_ext(s, d, cb, budget);
        check(!rb.ok && !is_proof_grade(rb.verdict) &&
              rb.verdict == Verdict::Unknown,
              "UNSOUND observable-state mismatch -> Unknown / ok=false (never proved)");
        bool found_unknown = false;
        for (const auto &c : rb.certificates)
            if (c.subject.find("#observable_state") != std::string::npos &&
                c.verdict == Verdict::Unknown) found_unknown = true;
        check(found_unknown, "the #observable_state obligation specifically failed");
    }

    // =====================================================================
    // Evidence dump
    // =====================================================================
    std::cout << "\n===== lift() detail =====\n" << lo.detail;
    std::cout << "===== verify_lowering_ext() SOUND detail =====\n" << rr.detail;
    std::cout << "\n==== SUMMARY: " << (g_failures == 0 ? "ALL PASS" : "FAILURES")
              << " (" << g_failures << " failed) ====\n";
    return g_failures == 0 ? 0 : 1;
}
