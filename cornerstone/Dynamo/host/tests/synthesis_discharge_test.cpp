// W2 A07 standalone test — extended, verifier-gated synthesis.
//
// Compiles and runs in ISOLATION (frozen semantic.hpp + BOTH edited headers):
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/synthesis_discharge_test.cpp -o /tmp/synthesis_discharge_test
//   (then) /tmp/synthesis_discharge_test
//
// NOTE: this single TU includes BOTH edited headers, confirming they still
// compile together (ODR-safe). It uses a06::canonical_form as a SOUND external
// proof authority for the interchangeable equivalence verifier.
//
// Evidence:
//  * synthesize_ext adopts a NON-reflexive-but-equivalent candidate when the
//    verifier returns a PROOF-GRADE verdict (Certified), with a versioned,
//    independently-checkable Certificate (kind 'synthesis', verdict Certified).
//  * verifier returning Unknown / Disproved -> NOTHING adopted (no false proof).
//  * bounded/tiny budget -> bounded, no adoption.
//  * canonical reflexivity is still a sound fast path (independent of verifier).
//  * existing a07::synthesize behaviour is UNCHANGED (additive safety).
//  * bounded/differential testing is NEVER claimed as a universal proof.
#include <dynamo/proof_engine.hpp>      // a06::canonical_form (sound authority)
#include <dynamo/synthesis_engine.hpp>  // a07::synthesize_ext

#include <iostream>
#include <string>

using dynamo::sem::Budget;
using dynamo::sem::Certificate;
using dynamo::sem::Op;
using dynamo::sem::SemExpr;
using dynamo::sem::SynthesisStatus;
using dynamo::sem::Verdict;
using dynamo::sem::e_bin;
using dynamo::sem::e_const;
using dynamo::sem::e_var;
using dynamo::sem::expr_to_sexp;
using dynamo::sem::is_proof_grade;
namespace a06 = dynamo::sem::a06;
namespace a07 = dynamo::sem::a07;

static int g_pass = 0;
static int g_fail = 0;

static void check(bool cond, const std::string &name) {
    if (cond) {
        std::cout << "PASS " << name << "\n";
        ++g_pass;
    } else {
        std::cout << "FAIL " << name << "\n";
        ++g_fail;
    }
}

// A target (Sub(0,x)) whose grammar {Neg, Const} canNOT reproduce reflexively:
// there is NO Sub op in the grammar, so no candidate is structurally identical
// to the target. The equivalent NON-reflexive candidate is Neg(x).
static a07::SynthRequest ext_req() {
    a07::SynthRequest r;
    r.target = e_bin(Op::Sub, e_const(0, 32), e_var("x", 32)); // Sub(0, x)
    r.grammar = {Op::Neg, Op::Const}; // Neg available; Sub intentionally absent
    r.immediates = {0};
    r.width = 32;
    r.budget = Budget{100000, 100000, 100000, 8};
    return r;
}

// A SOUND, externally-bound proof authority: A06 compositional canonicalization
// certifies equivalence (e.g. Neg(x) == Sub(0,x) via the NegToSub rule).
static Verdict canonical_verifier(const SemExpr &cand, const SemExpr &target) {
    if (expr_to_sexp(a06::canonical_form(cand)) ==
        expr_to_sexp(a06::canonical_form(target)))
        return Verdict::Certified; // PROOF-GRADE discharge
    return Verdict::Unknown;
}

int main() {
    std::cout << "W2 A07 synthesis_discharge standalone test\n";

    // ---- 1. NON-reflexive-but-equivalent candidate adopted on proof-grade ----
    {
        const auto req = ext_req();
        const auto out = a07::synthesize_ext(req, nullptr, canonical_verifier);
        std::cout << "  status=" << static_cast<int>(out.status)
                  << " explored=" << out.explored
                  << " candidate.op=" << static_cast<int>(out.candidate.op) << "\n";
        check(out.status == SynthesisStatus::Found,
              "proof-grade verifier -> NON-reflexive candidate adopted (Found)");
        check(!a07::is_null_candidate(out.candidate),
              "Found: a real candidate was adopted (not null)");
        check(out.candidate.op == Op::Neg,
              "Found: the adopted candidate is Neg(x) (the equivalent rewrite)");
        check(a07::canonical_sexp(out.candidate) != a07::canonical_sexp(req.target),
              "Found: candidate is NON-reflexive under a07 canonicalization");
        check(expr_to_sexp(a06::canonical_form(out.candidate)) ==
                  expr_to_sexp(a06::canonical_form(req.target)),
              "Found: candidate IS equivalent to target under A06 sound canonicalization");
        check(out.certificate.kind == "synthesis",
              "Found: certificate.kind == 'synthesis'");
        check(out.certificate.verdict == Verdict::Certified &&
                  is_proof_grade(out.certificate.verdict),
              "Found: certificate verdict is proof-grade (Certified)");
        check(out.certificate.protocol == "dynamo.certificate/v1",
              "Found: certificate protocol is dynamo.certificate/v1");
        check(out.certificate.independently_checkable(),
              "Found: certificate is independently checkable");
        check(out.certificate.evidence ==
                  Certificate::compute_evidence(
                      out.certificate.source_hash, out.certificate.target_hash,
                      out.certificate.verdict, out.certificate.subject,
                      out.certificate.rules),
              "Found: evidence == Certificate::compute_evidence(...)");
        check(a07::verify_synthesis_ext_certificate(out, req.target),
              "Found: independent extended-certificate re-check passes");
        check(!a07::verify_synthesis_certificate(out, req.target),
              "Found: the OLD reflexivity verifier correctly rejects a "
              "verifier-discharged (non-reflexive) certificate (distinct kinds)");
        check(out.detail.find("SOUND PROOF") != std::string::npos,
              "Found: detail states the SOUND reason");
        check(out.detail.find("differential test proves it") == std::string::npos,
              "Found: detail does NOT claim 'differential test proves it'");
        check(out.detail.find("PROOF-GRADE") != std::string::npos,
              "Found: detail names the proof-grade verifier discharge");
        check(out.explored > 0, "Found: explored counts verified candidates");

        // A tampered extended certificate is not proof-grade.
        Certificate tampered = out.certificate;
        tampered.evidence = "deadbeef";
        check(!tampered.independently_checkable(),
              "tampered extended certificate is NOT independently checkable");
        a07::SynthOutcome tampered_out = out;
        tampered_out.certificate = tampered;
        check(!a07::verify_synthesis_ext_certificate(tampered_out, req.target),
              "tampered extended certificate fails the independent re-check");
    }

    // ---- 2. verifier returning Unknown -> NOTHING adopted -------------------
    {
        const auto req = ext_req();
        auto unknown = [](const SemExpr &, const SemExpr &) -> Verdict {
            return Verdict::Unknown;
        };
        const auto out = a07::synthesize_ext(req, nullptr, unknown);
        check(out.status != SynthesisStatus::Found,
              "Unknown verifier: nothing adopted (NOT Found)");
        check(out.status == SynthesisStatus::Exhausted ||
                  out.status == SynthesisStatus::Unknown,
              "Unknown verifier: status is Exhausted/Unknown");
        check(a07::is_null_candidate(out.candidate),
              "Unknown verifier: candidate is the null sentinel");
        check(!is_proof_grade(out.certificate.verdict),
              "Unknown verifier: certificate is NOT proof-grade");
        check(!a07::verify_synthesis_ext_certificate(out, req.target),
              "Unknown verifier: independent re-check fails (no proof)");
    }

    // ---- 3. verifier returning Disproved -> NOTHING adopted -----------------
    {
        const auto req = ext_req();
        auto disproved = [](const SemExpr &, const SemExpr &) -> Verdict {
            return Verdict::Disproved;
        };
        const auto out = a07::synthesize_ext(req, nullptr, disproved);
        check(out.status != SynthesisStatus::Found,
              "Disproved verifier: nothing adopted (NOT Found)");
        check(a07::is_null_candidate(out.candidate),
              "Disproved verifier: candidate is the null sentinel");
        check(!is_proof_grade(out.certificate.verdict),
              "Disproved verifier: certificate is NOT proof-grade");
    }

    // ---- 4. bounded / tiny budget -> bounded, no adoption ------------------
    {
        auto req = ext_req();
        req.budget = Budget{100000, 1, 100000, 8}; // max_candidates = 1
        const auto out = a07::synthesize_ext(req, nullptr, canonical_verifier);
        check(out.status != SynthesisStatus::Found,
              "tiny budget: no adoption (NOT Found)");
        check(a07::is_null_candidate(out.candidate),
              "tiny budget: candidate is the null sentinel");
        check(out.explored <= 2,
              "tiny budget: search is demonstrably bounded (explored <= 2)");
        check(!is_proof_grade(out.certificate.verdict),
              "tiny budget: certificate is NOT proof-grade");
        check(!a07::verify_synthesis_ext_certificate(out, req.target),
              "tiny budget: independent re-check fails (no proof)");
    }

    // ---- 5. canonical reflexivity is STILL a sound fast path ---------------
    //    A reachable reflexive target is adopted even with an Unknown verifier:
    //    reflexivity is an independent SOUND discharge.
    {
        a07::SynthRequest r;
        r.target = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
        r.grammar = {Op::Add, Op::Const, Op::Sub};
        r.immediates = {2, 3};
        r.width = 32;
        r.budget = Budget{100000, 100000, 100000, 8};
        auto unknown = [](const SemExpr &, const SemExpr &) -> Verdict {
            return Verdict::Unknown;
        };
        const auto out = a07::synthesize_ext(r, nullptr, unknown);
        check(out.status == SynthesisStatus::Found,
              "reflexivity fast path still adopts a reachable target (Found)");
        check(out.certificate.solver == "reflexivity+canonicalization",
              "reflexivity adoption uses solver=reflexivity+canonicalization");
        check(a07::verify_synthesis_ext_certificate(out, r.target),
              "reflexivity adoption certificate is independently checkable");
        check(a07::canonical_sexp(out.candidate) == a07::canonical_sexp(r.target),
              "reflexivity adoption candidate is canonical-form identical");
    }

    // ---- 6. ADDITIVE SAFETY: existing a07::synthesize UNCHANGED -----------
    {
        a07::SynthRequest r;
        r.target = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
        r.grammar = {Op::Add, Op::Const, Op::Sub};
        r.immediates = {2, 3};
        r.width = 32;
        r.budget = Budget{100000, 100000, 100000, 8};
        const auto out = a07::synthesize(r, nullptr);
        check(out.status == SynthesisStatus::Found,
              "existing synthesize(reachable) -> Found (unchanged)");
        check(is_proof_grade(out.certificate.verdict) &&
                  out.certificate.independently_checkable(),
              "existing synthesize Found certificate is proof-grade (unchanged)");
        check(out.detail.find("reflexivity") != std::string::npos,
              "existing synthesize detail still states reflexivity (unchanged)");
    }

    std::cout << "==== " << g_pass << " passed, " << g_fail << " failed ====\n";
    return g_fail == 0 ? 0 : 1;
}
