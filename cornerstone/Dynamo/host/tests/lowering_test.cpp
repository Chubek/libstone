// A09 standalone test — verified cross-IR lowering (wave -> threeaddr).
// Compiles & runs in ISOLATION with only <dynamo/semantic.hpp> + <dynamo/lowering.hpp>.
//
//   cd $DYN
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/lowering_test.cpp -o /tmp/a09_test
//   /tmp/a09_test
//
// Fully deterministic. Prints PASS lines; returns nonzero on any failed check.

#include <dynamo/semantic.hpp>
#include <dynamo/lowering.hpp>

#include <fstream>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <string>

using namespace dynamo::sem;

static std::string read_first(std::initializer_list<const char *> paths) {
    for (const char *p : paths) {
        std::ifstream f(p);
        if (f) {
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str();
        }
    }
    return {};
}

int main() {
    int failures = 0;
    auto check = [&](bool cond, const std::string &msg) {
        if (cond) {
            std::cout << "PASS: " << msg << "\n";
        } else {
            std::cout << "FAIL: " << msg << "\n";
            ++failures;
        }
    };

    const char *WAVE_REL = "examples/09-wave-dialect/dialect.sem.json";
    const char *WAVE_ABS = "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A09/"
                           "cornerstone/Dynamo/examples/09-wave-dialect/dialect.sem.json";
    const char *TA_REL = "examples/09-wave-dialect/threeaddr.sem.json";
    const char *TA_ABS = "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A09/"
                         "cornerstone/Dynamo/examples/09-wave-dialect/threeaddr.sem.json";
    const char *C_REL = "examples/09-wave-dialect/contracts/lowering.contract.json";
    const char *C_ABS = "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A09/"
                        "cornerstone/Dynamo/examples/09-wave-dialect/contracts/"
                        "lowering.contract.json";

    std::string wave_text = read_first({WAVE_REL, WAVE_ABS});
    std::string ta_text = read_first({TA_REL, TA_ABS});
    std::string c_text = read_first({C_REL, C_ABS});

    if (wave_text.empty() || ta_text.empty() || c_text.empty()) {
        std::cout << "FAIL: could not load examples/09-wave-dialect inputs "
                     "(run from $DYN)\n";
        return 1;
    }
    check(true, "loaded 3 example files from disk");

    // --- 1. Load the two DISTINCT IR profiles via SemanticModel::from_json ---
    SemanticModel src, dst;
    try {
        src = SemanticModel::from_json(wave_text);
        dst = SemanticModel::from_json(ta_text);
    } catch (const std::exception &e) {
        std::cout << "FAIL: from_json threw: " << e.what() << "\n";
        return 1;
    }
    check(src.size() == 11 && dst.size() == 11,
          "both models have 11 operations");
    check(src.name() == "wave" && dst.name() == "threeaddr",
          "models are 'wave' and 'threeaddr'");
    check(src.canonical_hash() != dst.canonical_hash(),
          "the two IR profiles are genuinely DISTINCT (canonical hashes differ)");

    // --- 2. Parse the typed lowering contract ---
    a09::LoweringContract contract = a09::parse_contract(c_text);
    check(contract.source == "wave" && contract.target == "threeaddr",
          "contract binds wave -> threeaddr");
    check(contract.mapping.size() == 11, "contract has 11 mapping pairs");
    check(a09::parse_contract("{\"protocol\":\"bogus\"}").mapping.empty(),
          "parse_contract conservatively rejects an unknown protocol");

    // --- 3. VERIFY the lowering (the key deliverable, instruction 83) ---
    Budget budget; // default budget
    a09::LoweringOutcome out = a09::verify_lowering(src, dst, contract, budget);

    check(out.ok == true, "verify_lowering -> ok=true");
    check(out.verdict == Verdict::Certified || out.verdict == Verdict::Proved,
          "overall verdict is proof-grade (Certified/Proved)");
    check(is_proof_grade(out.verdict),
          "is_proof_grade(verdict) == true");
    check(out.certificates.size() == 11, "produced 11 certificates");

    bool all_checkable = true;
    bool all_recheck = true;
    bool all_certified = true;
    for (const auto &c : out.certificates) {
        all_checkable &= c.independently_checkable();
        all_recheck &= a09::recheck_certificate(c);
        all_certified &= (c.verdict == Verdict::Certified);
        all_certified &= (c.kind == "lowering");
    }
    check(all_certified, "every certificate is kind=lowering, verdict=Certified");
    check(all_checkable, "all 11 certificates independently_checkable() == true");
    check(all_recheck, "all 11 certificates recheck_certificate() == true "
                       "(independent re-derivation)");

    // --- 4. detail: mentions SOUND CANONICALIZATION, NOT a differential proof --
    std::string &d = out.detail;
    check(d.find("SOUND CANONICALIZATION") != std::string::npos ||
              d.find("canonicalization") != std::string::npos,
          "detail mentions sound canonicalization");
    check(d.find("NOT THE PROOF") != std::string::npos,
          "detail states bounded evaluation is NOT the proof");
    check(d.find("do NOT claim universal equivalence") != std::string::npos,
          "detail explicitly denies universal-equivalence claim from testing");
    check(d.find("differential test proves universal equivalence") ==
              std::string::npos,
          "detail does NOT contain 'differential test proves universal equivalence'");

    // --- 5. wneg->neg equivalence pair discharged by Neg->Sub(0,x) ---
    const Certificate *neg = a09::find_certificate(out, "wneg->neg");
    check(neg != nullptr, "wneg->neg certificate present");
    if (neg) {
        check(neg->verdict == Verdict::Certified,
              "wneg->neg verdict=Certified");
        bool has_rule = false;
        for (const auto &r : neg->rules)
            if (r == a09::kRuleNegToSub) has_rule = true;
        check(has_rule, "wneg->neg certificate records the NegToSub rule");
        check(neg->source_hash == neg->target_hash,
              "wneg->neg canonical-form hashes are EQUAL (reflexivity proof)");
    }

    // Re-derive the canonical forms directly and show they are identical.
    std::set<Op> comm = a09::derive_commutative_ops(src, dst);
    a09::CanonicalizationResult cw =
        a09::canonicalize(src.find("wneg")->semantics, comm);
    a09::CanonicalizationResult ct =
        a09::canonicalize(dst.find("neg")->semantics, comm);
    bool wneg_fired = false;
    for (const auto &r : cw.rules_fired)
        if (r == a09::kRuleNegToSub) wneg_fired = true;
    check(wneg_fired, "canonicalizing wave.wneg fires NegToSub");
    check(cw.sexp == ct.sexp,
          "canonical forms of wneg and neg are IDENTICAL");
    std::cout << "      wave.wneg canonical : " << cw.sexp << "\n";
    std::cout << "      threeaddr.neg canonical: " << ct.sexp << "\n";

    // --- 6. BREAK a mapping (wadd -> sub is NOT equivalent) ---
    a09::LoweringContract broken = contract;
    bool edited = false;
    for (auto &[s, t, c] : broken.mapping) {
        (void)c;
        if (s == "wadd") { t = "sub"; edited = true; }
    }
    check(edited, "broke contract: remapped wadd -> sub");
    a09::LoweringOutcome bout = a09::verify_lowering(src, dst, broken, budget);
    check(bout.ok == false, "broken mapping -> ok=false");
    check(!is_proof_grade(bout.verdict),
          "broken mapping -> verdict NOT proof-grade");
    check(bout.verdict == Verdict::Unknown,
          "broken mapping -> verdict Unknown (never a false proof)");

    // --- 7. Tamper a certificate -> independently_checkable() false ---
    Certificate tampered = out.certificates[0];
    tampered.source_hash ^= 0x1ULL; // flip a verifiable field bound by evidence
    check(!tampered.independently_checkable(),
          "tampered (hash-flipped) certificate independently_checkable()==false");
    check(!a09::recheck_certificate(tampered),
          "recheck_certificate(tampered)==false");

    Certificate tampered_ev = out.certificates[0];
    tampered_ev.evidence = "0";
    check(!tampered_ev.independently_checkable(),
          "evidence-tampered certificate independently_checkable()==false");

    Certificate tampered_w = out.certificates[0];
    for (auto &r : tampered_w.rules)
        if (r.find("w.csrc=") == 0) r += "x"; // corrupt the witness
    check(!tampered_w.independently_checkable(),
          "witness-tampered certificate independently_checkable()==false");
    check(!a09::recheck_certificate(tampered_w),
          "recheck_certificate(witness-tampered)==false");

    // --- 8. Honour Budget ---
    Budget tiny;
    tiny.max_nodes = 1; // far too small for the two models
    a09::LoweringOutcome tout = a09::verify_lowering(src, dst, contract, tiny);
    check(tout.ok == false && !is_proof_grade(tout.verdict),
          "tiny budget (max_nodes=1) -> Unknown / ok=false (Budget honoured)");

    // --- 9. Determinism ---
    a09::LoweringOutcome out2 = a09::verify_lowering(src, dst, contract, budget);
    bool deterministic = (out2.detail == out.detail) &&
                         (out2.certificates.size() == out.certificates.size());
    for (std::size_t i = 0; deterministic && i < out.certificates.size(); ++i)
        deterministic = out2.certificates[i].to_json() ==
                        out.certificates[i].to_json();
    check(deterministic, "verify_lowering is deterministic across runs");

    // --- Evidence dump ---
    std::cout << "\n===== verify_lowering detail =====\n" << out.detail;
    std::cout << "===== wneg->neg certificate =====\n";
    if (neg) std::cout << neg->to_json() << "\n";

    std::cout << "\n==== SUMMARY: " << (failures == 0 ? "ALL PASS" : "FAILURES")
              << " (" << failures << " failed) ====\n";
    return failures == 0 ? 0 : 1;
}
