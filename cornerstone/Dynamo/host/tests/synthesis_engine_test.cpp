// A07 standalone test - synthesis_engine.hpp ONLY (plus frozen semantic.hpp).
// Evidence: sound reflexivity adoption (no false proof from concrete eval),
// budget exhaustion, commutative semantic hashing + memoization, and
// counterexample caching/reuse with inconclusive matches NOT adopted.
#include <dynamo/synthesis_engine.hpp>

#include <iostream>
#include <string>

using dynamo::sem::Op;
using dynamo::sem::e_bin;
using dynamo::sem::e_const;
using dynamo::sem::e_var;
using dynamo::sem::Budget;
using dynamo::sem::Certificate;
using dynamo::sem::SynthesisStatus;
using dynamo::sem::is_proof_grade;
using dynamo::sem::to_string;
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

int main() {
    // ---- 1. semantic_hash: commutation-sorted canonical form ----------------
    {
        const auto a = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
        const auto b = e_bin(Op::Add, e_const(3, 32), e_const(2, 32));
        const auto sub = e_bin(Op::Sub, e_const(2, 32), e_const(3, 32));
        check(a07::semantic_hash(a) == a07::semantic_hash(b),
              "semantic_hash: Add(2,3) == Add(3,2) (commutative sort)");
        check(a07::semantic_hash(a) != a07::semantic_hash(sub),
              "semantic_hash: different operator => different hash");
    }

    // Helper: a reachable target = Add(Const(2,32), Const(3,32)).
    auto reachable = []() {
        a07::SynthRequest r;
        r.target = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
        r.grammar = {Op::Add, Op::Const, Op::Sub};
        r.immediates = {2, 3};
        r.width = 32;
        r.budget = Budget{100000, 100000, 100000, 8};
        return r;
    };

    // ---- 2. Found ONLY via sound reflexivity + proof-grade certificate ------
    {
        const auto req = reachable();
        const auto out = a07::synthesize(req, nullptr);
        check(out.status == SynthesisStatus::Found,
              "Found: reachable target reaches status Found");
        check(!a07::is_null_candidate(out.candidate),
              "Found: a real candidate was adopted (not null)");
        check(is_proof_grade(out.certificate.verdict),
              "Found: certificate verdict is proof-grade (Certified/Proved)");
        check(out.certificate.independently_checkable(),
              "Found: certificate is independently checkable (evidence recomputes)");
        check(out.certificate.is_proof(),
              "Found: certificate.is_proof() is true");
        check(a07::verify_synthesis_certificate(out, req.target),
              "Found: independent certificate re-check passes");
        check(a07::canonical_sexp(out.candidate) == a07::canonical_sexp(req.target),
              "Found: adopted candidate is canonical-form identical to target");
        check(out.detail.find("reflexivity") != std::string::npos,
              "Found: detail states the SOUND reason (reflexivity)");
        check(out.detail.find("differential test proves it") == std::string::npos,
              "Found: detail does NOT claim 'differential test proves it'");
        check(out.explored > 0,
              "Found: explored counts the verified candidates");
    }

    // ---- 3. Budget exhaustion: no candidate, never a false proof ------------
    {
        auto req = reachable();
        req.budget = Budget{100000, 1, 100000, 8}; // max_candidates = 1
        const auto out = a07::synthesize(req, nullptr);
        check(out.status == SynthesisStatus::Exhausted ||
                  out.status == SynthesisStatus::Unknown,
              "Exhausted: tiny max_candidates -> Exhausted/Unknown");
        check(a07::is_null_candidate(out.candidate),
              "Exhausted: candidate is the null sentinel");
        check(!is_proof_grade(out.certificate.verdict),
              "Exhausted: certificate is NOT proof-grade");
        check(!out.certificate.is_proof(),
              "Exhausted: certificate.is_proof() is false");
        check(!a07::verify_synthesis_certificate(out, req.target),
              "Exhausted: independent certificate check fails (no proof)");
    }

    // ---- 4. Memoization + counterexample reuse + NO false proof -------------
    // Target x*2 (Mul) is unreachable: grammar has only Add. Add(x,x) equals
    // x*2 on EVERY sampled input (Inconclusive) but must NOT be adopted:
    // bounded concrete evaluation is evidence, never a proof.
    {
        a07::SynthRequest req;
        req.target = e_bin(Op::Mul, e_var("x", 32), e_const(2, 32));
        req.grammar = {Op::Add, Op::Const};
        req.immediates = {2, 4}; // two constants => structurally-similar candidates
        req.width = 32;
        req.budget = Budget{20000, 200, 20000, 4};
        const auto ex = a07::synthesize_ex(req, nullptr);
        const auto &out = ex.outcome;
        const auto &st = ex.stats;

        check(out.status != SynthesisStatus::Found,
              "No false proof: unreachable target is NOT Found");
        check(a07::is_null_candidate(out.candidate),
              "No false proof: no candidate adopted (null)");
        check(!out.certificate.is_proof(),
              "No false proof: certificate is not a proof");
        check(st.inconclusive > 0,
              "No false proof: Add(x,x) matched all samples -> Inconclusive, "
              "NOT adopted");
        check(st.refuted > 0,
              "Counterexample reuse: some candidates were DISPROVED");
        check(st.counterexample_reuses > 0,
              "Counterexample reuse: cached counterexample was REPLAYED to skip "
              "a structurally-similar candidate");
        check(st.memo_hits > 0,
              "Memoization: commutative duplicates collapsed (memo_hits > 0)");
        check(st.distinct <= st.generated,
              "Memoization: distinct <= generated (dedup reduces explored)");
        check(out.explored == st.examined,
              "explored == number of independently-verified candidates");
        check(st.budget_exhausted || st.examined > 0,
              "Search terminated under a bounded, shared budget");
        std::cout << "     stats: generated=" << st.generated
                  << " distinct=" << st.distinct
                  << " memo_hits=" << st.memo_hits
                  << " examined=" << st.examined
                  << " refuted=" << st.refuted
                  << " inconclusive=" << st.inconclusive
                  << " cex_reuses=" << st.counterexample_reuses << "\n";
    }

    // ---- 5. Direct EquivalenceVerifier: refuted candidate is never a proof --
    {
        a07::BudgetLedger ledger(Budget{10000, 10000, 10000, 8});
        const auto target = e_bin(Op::Add, e_var("x", 32), e_const(5, 32));
        a07::EquivalenceVerifier ver(target, ledger, nullptr);
        std::string why;
        const auto c1 = ver.check(e_bin(Op::Add, e_var("x", 32), e_const(7, 32)), why);
        const auto c2 = ver.check(e_bin(Op::Sub, e_var("x", 32), e_const(9, 32)), why);
        const auto ci = ver.check(target, why); // identity
        check(c1 == a07::EquivalenceVerifier::Check::Disproved,
              "Verifier: x+7 refuted by concrete eval (not adopted)");
        check(c2 == a07::EquivalenceVerifier::Check::Disproved,
              "Verifier: a different opcode signature is refuted too");
        check(ver.reuse_skips() == 1 && ver.counterexamples_cached() == 1,
              "Verifier: cross-signature reuse does not duplicate cached samples");
        check(ci == a07::EquivalenceVerifier::Check::SoundIdentity,
              "Verifier: the target itself is a SOUND identity (reflexivity)");
        check(why.find("reflexivity") != std::string::npos,
              "Verifier: identity reason is reflexivity");
    }

    // Candidate-only variables still need concrete bindings for sampling.
    {
        a07::BudgetLedger ledger(Budget{10000, 10000, 10000, 8});
        a07::EquivalenceVerifier ver(e_const(0, 32), ledger, nullptr);
        const auto y = e_var("y", 32);
        std::string why;
        check(ver.check(e_bin(Op::Sub, y, y), why) ==
                  a07::EquivalenceVerifier::Check::Inconclusive,
              "Verifier: y-y versus zero is not falsely refuted by an unbound y");
        check(ver.check(e_bin(Op::Add, y, e_const(1, 32)), why) ==
                  a07::EquivalenceVerifier::Check::Disproved,
              "Verifier: candidate-only variable has a concrete refuting input");
    }

    // The triangular production loop avoids materializing the mirror at all.
    {
        const auto target = e_bin(Op::Sub, e_var("x", 32), e_var("y", 32));
        a07::SynthRequest req{target, {Op::Add}, {}, 32, Budget{1000, 100, 100, 1}};
        a07::BudgetLedger ledger(req.budget);
        a07::CandidateStream stream(req, ledger);
        while (stream.next()) {}
        check(ledger.emitted == 5 && stream.stats().generated == 5 && !stream.budget_limited(),
              "Production pruning: two atoms and three unordered sums");
        req.budget.max_nodes = 4;
        const auto bounded = a07::synthesize_ex(req, nullptr);
        check(bounded.stats.budget_exhausted && bounded.outcome.status == SynthesisStatus::Exhausted,
              "Generation storage cap reports budget exhaustion");
    }

    std::cout << "==== " << g_pass << " passed, " << g_fail << " failed ====\n";
    return g_fail == 0 ? 0 : 1;
}
