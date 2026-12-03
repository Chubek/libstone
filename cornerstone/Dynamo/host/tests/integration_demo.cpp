// ===========================================================================
// Dynamo full cross-engine integration demonstration (owned/assembled by A00).
// Compiled AFTER all agent branches merge, when every module header is present
// in one tree. Loads the "wave" IR (defined ONLY by public declarations) and the
// distinct "threeaddr" IR, then drives EVERY facet over the SAME canonical model,
// and demonstrates VERIFIED lowering between the two representations.
//
// Build (from cornerstone/Dynamo):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/integration_demo.cpp -o /tmp/integration_demo
//   /tmp/integration_demo examples/09-wave-dialect
// (those are two separate documented commands; join them on one line to run)
// ===========================================================================
#include <dynamo/semantic.hpp>
#include <dynamo/semantic_ext.hpp>
#include <dynamo/ccamr_profile.hpp>
#include <dynamo/ir_gen.hpp>
#include <dynamo/abstract_analysis.hpp>
#include <dynamo/rewrite_engine.hpp>
#include <dynamo/proof_engine.hpp>
#include <dynamo/synthesis_engine.hpp>
#include <dynamo/effect_interp.hpp>
#include <dynamo/lowering.hpp>
#include <dynamo/pipeline.hpp>
#include <dynamo/testing.hpp>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#ifndef DYNAMO_EXAMPLE_DIR
#define DYNAMO_EXAMPLE_DIR "examples/09-wave-dialect"
#endif

using namespace dynamo::sem;

static int PASS = 0, FAIL = 0;
static void ck(bool c, const std::string &m) {
    if (c) { ++PASS; std::cout << "[PASS] " << m << "\n"; }
    else   { ++FAIL; std::cout << "[FAIL] " << m << "\n"; }
}
static std::string slurp(const std::string &p) {
    std::ifstream f(p);
    std::stringstream s; s << f.rdbuf(); return s.str();
}

int main(int argc, char **argv) {
    // CTest runs from the build dir where the relative path does not exist;
    // accept argv[1], an env override, or the compile-time default (A00 wires
    // -DDYNAMO_EXAMPLE_DIR=... through CMake for the demo test targets).
    std::string ex = (argc > 1) ? argv[1]
                     : (std::getenv("DYNAMO_EXAMPLE_DIR")
                            ? std::getenv("DYNAMO_EXAMPLE_DIR")
                            : DYNAMO_EXAMPLE_DIR);
    Budget budget; // generous but bounded (shared across generation+verification)

    // ---- load public declarations + contracts -----------------------------
    const std::string wj = slurp(ex + "/dialect.sem.json");
    const std::string tj = slurp(ex + "/threeaddr.sem.json");
    const std::string lj = slurp(ex + "/contracts/lowering.contract.json");
    const std::string pj = slurp(ex + "/contracts/pipeline.json");
    ck(!wj.empty() && !tj.empty() && !lj.empty() && !pj.empty(),
       "loaded wave/threeaddr declarations + lowering/pipeline contracts");
    SemanticModel wave  = SemanticModel::from_json(wj);
    SemanticModel three = SemanticModel::from_json(tj);
    ck(wave.size() == 11 && three.size() == 11,
       "both IR models loaded from declarations (11 operations each)");
    ck(wave.find("wadd")->representation != three.find("add")->representation,
       "the two IRs are genuinely distinct representations (wave vs linear)");

    // ---- A01 canonical model authority ------------------------------------
    ck(a01::validate_strict(wave).ok(), "A01 validate_strict(wave) ok");
    a01::ModelRegistry reg;
    ck(reg.add(wave) && reg.add(three), "A01 ModelRegistry registers both IRs");
    ck(reg.compatible("wave", "threeaddr"), "A01 semantic-version compatibility");
    ck(!a01::query_by_effect(wave, Effect::ReadsMemory).empty(),
       "A01 query_by_effect(ReadsMemory) -> wload");
    ck(a01::query_by_trait(wave, Trait::Commutative).size() >= 3,
       "A01 query_by_trait(Commutative) -> >= 3 wave ops");
    ck(a01::structurally_equivalent(wave.find("wadd")->semantics,
                                    wave.find("wadd")->semantics),
       "A01 structurally_equivalent (reflexivity fast path)");

    // ---- A02 CCAMR ingestion / bounded callbacks --------------------------
    const std::string profile = R"SEXP((dynamo-profile
  (name wave)
  (operation wadd
    (operands (a int:32) (b int:32))
    (results (r int:32))
    (traits Pure Commutative)
    (effects Pure)
    (semantics (Add 32 (Var 32 "a") (Var 32 "b"))))))SEXP";
    auto ing = a02::ingest(profile, budget);
    ck(ing.status == a02::ProfileStatus::Ok && ing.model.size() >= 1,
       "A02 ingest maps a CCAMR declaration into the canonical model");
    auto cb = a02::eval_callback("(Add 32 (Const 32 2) (Const 32 3))", {}, budget);
    ck(cb.status == a02::ProfileStatus::Ok && cb.value.defined &&
       cb.value.value.bits == 5, "A02 bounded callback eval 2+3 = 5");
    ck(a02::capability_allowed(Op::Add) && !a02::capability_allowed(Op::Load),
       "A02 capability whitelist allows pure ops, denies Load");

    // ---- A03 generic IR generation (no hardcoded opcodes) -----------------
    auto gen = a03::generate_c11(wave);
    ck(gen.ok, "A03 generate_c11(wave) ok");
    bool all_ops = true;
    for (const auto &o : wave.operations())
        if (gen.c11_header.find(o.name) == std::string::npos) all_ops = false;
    ck(all_ops, "A03 generated C11 contains EVERY wave op (declaration-driven)");
    ck(a03::operation_descriptors(wave).size() == 11,
       "A03 emits 11 operation descriptors");
    const std::string valid_program =
        "{\"ops\":[{\"name\":\"wconst\",\"args\":[5],\"result\":\"c\"},"
        "{\"name\":\"wconst\",\"args\":[7],\"result\":\"d\"},"
        "{\"name\":\"wadd\",\"args\":[\"c\",\"d\"],\"result\":\"r\"}]}";
    ck(a03::verify_structure(wave, json::parse(valid_program)),
       "A03 structural verifier accepts a valid wave program");
    ck(a03::type_check(wave, json::parse(valid_program)).ok(),
       "A03 type checker accepts a typed wave program");

    // ---- A08 executable semantics / effect system -------------------------
    auto i1 = a08::interpret(wave, "wadd",
        std::map<std::string,Value>{{"a",{0xFFFFFFFFULL,32}},{"b",{2,32}}}, budget);
    ck(i1.terminated && !i1.trapped &&
       (i1.result.value.bits & 0xFFFFFFFFULL) == 1ULL,
       "A08 interpret wadd: 0xFFFFFFFF + 2 = 1 (mod 2^32, UB-free)");
    auto i2 = a08::interpret(wave, "wneg",
        std::map<std::string,Value>{{"x",{5,32}}}, budget);
    ck(i2.terminated && (i2.result.value.bits & 0xFFFFFFFFULL) == 0xFFFFFFFBULL,
       "A08 interpret wneg(5)");
    auto i3 = a08::interpret(wave, "wtrap", {}, budget);
    ck(i3.trapped, "A08 interpret wtrap -> trapped (no UB)");
    ck(a08::infer_effects(wave.find("wstore")->semantics).has(Effect::WritesMemory),
       "A08 infer_effects derives WritesMemory from semantics (no opcode switch)");
    ck(a08::definedness_preserved(wave.find("wadd")->semantics),
       "A08 definedness preserved for pure arithmetic");

    // ---- A04 abstract interpretation --------------------------------------
    auto an = a04::analyze(wave, "wadd",
        std::map<std::string,Value>{{"a",{2,32}},{"b",{3,32}}},
        a04::LatticeKind::Constant, budget);
    ck(an.facts.count("r") && an.facts.at("r") == "5",
       "A04 analyze wadd(2,3) = 5 (transfer derived from SemExpr)");

    // ---- A05 rewriting / proof-gated adoption -----------------------------
    auto rules = a05::derive_rules(wave);
    ck(!rules.empty(), "A05 derive_rules(wave) non-empty");
    SemExpr prog = e_bin(Op::Add, e_var("x", 32), e_const(0, 32));
    a05::RewriteRule az;
    az.name = "add_zero";
    az.pattern = e_bin(Op::Add, e_var("$x", 32), e_const(0, 32));
    az.replacement = e_var("$x", 32);
    az.guard = "true";
    auto rw = a05::apply(wave, prog, az, budget);
    ck(rw.status == RewriteStatus::Applied && rw.certificate.independently_checkable(),
       "A05 sound rewrite Applied with independently-checkable certificate");

    // ---- A06 proof / translation validation -------------------------------
    ck(a06::classify_check("sat", "sat", false, "none") != Verdict::Proved,
       "A06 expect:sat + sat NEVER proved (instruction 73 fix)");
    ck(a06::classify_check("unsat", "unsat", false, "none") == Verdict::Proved,
       "A06 unsat + expect:unsat => Proved");
    auto pe = a06::prove_equivalence(wave.find("wadd")->semantics,
                                     wave.find("wadd")->semantics, budget);
    ck(pe.verdict == Verdict::Certified && pe.certificate.independently_checkable(),
       "A06 prove_equivalence reflexive => Certified");
    ck(a06::to_smtlib2(wave.find("wadd")->semantics).find("bvadd") != std::string::npos,
       "A06 SMT-LIB2 obligation derived from canonical semantics");

    // ---- A07 bounded synthesis / superoptimization ------------------------
    a07::SynthRequest sr;
    sr.target = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
    sr.grammar = {Op::Add, Op::Const, Op::Sub};
    sr.immediates = {0, 1, 2, 3};
    sr.width = 32;
    sr.budget = budget;
    auto sy = a07::synthesize(sr, &wave);
    ck(sy.status == SynthesisStatus::Found && sy.certificate.independently_checkable(),
       "A07 bounded synthesis Found with verified certificate");

    // ---- A09 VERIFIED lowering between two distinct IRs -------------------
    auto lc = a09::parse_contract(lj);
    auto lo = a09::verify_lowering(wave, three, lc, budget);
    ck(lo.ok && is_proof_grade(lo.verdict),
       "A09 verified lowering wave -> threeaddr is proof-grade");
    bool certs_ok = lo.certificates.size() >= 11;
    for (const auto &c : lo.certificates)
        certs_ok = certs_ok && c.independently_checkable();
    ck(certs_ok, "A09 all lowering certificates independently checkable");

    // ---- A10 dependency-aware pipeline ------------------------------------
    auto pl = a10::parse_pipeline(pj);
    ck(!pl.stages.empty(), "A10 parse_pipeline resolves facet schedule");
    ck(!a10::has_cycle(pl), "A10 pipeline is acyclic");
    ck(!a10::topo_order(pl).empty(), "A10 topo_order deterministic");
    // Demonstrate the SAFETY gate (instruction 58): the "rewrite" stage
    // declares requires="certificate:analysis". A runner that never produces
    // that certificate must be REFUSED (no unverified transformation may
    // propagate). Supplying a valid, independently-checkable certificate lets
    // the same pipeline execute deterministically.
    auto naive_runner = [](const a10::Stage &s,
                           const std::map<std::string, Artifact> &) -> Artifact {
        Artifact a; a.id = s.id; a.type = "fact"; a.payload_json = "{}";
        a.verified = true; return a;
    };
    auto refused = a10::execute(pl, naive_runner);
    ck(!refused.ok, "A10 REFUSES a pipeline whose required certificate is absent");
    // Build a real versioned, independently-checkable certificate payload.
    Certificate vc;
    vc.kind = "analysis"; vc.subject = "wave:analysis-facts";
    vc.source_hash = stable_id("wave"); vc.target_hash = stable_id("facts");
    vc.verdict = Verdict::Certified; vc.solver = "reflexivity";
    vc.rules = {"sound-norm"};
    vc.evidence = Certificate::compute_evidence(
        vc.source_hash, vc.target_hash, vc.verdict, vc.subject, vc.rules);
    const std::string certjson = vc.to_json();
    auto cert_runner = [certjson](const a10::Stage &s,
                                  const std::map<std::string, Artifact> &) -> Artifact {
        Artifact a; a.id = "fact:" + s.id; a.type = "fact"; a.payload_json = "{}";
        a.verified = true;
        if (s.id == "analyze") { // the analysis facet also emits its certificate
            a.id = "certificate:analysis"; a.type = "certificate";
            a.payload_json = certjson;
        }
        return a;
    };
    auto run = a10::execute(pl, cert_runner);
    // DEFECT F-1: this certificate is a self-hash over producer-supplied fields,
    // so the legacy executor must refuse it. Proof-required pipelines are only
    // authorized by a10::strict::execute_strict with a replayable certificate
    // bound to the exact obligation. See pipeline_authorization_test.
    ck(!run.ok, "A10 REFUSES legacy self-hashed certificate authorization (F-1)");
    ck(!run.authorization_established,
       "A10 never reports legacy authorization as established");

    // ---- A11 property/fuzz/differential correctness -----------------------
    ck(a11::fuzz_semantics(50, budget).failed == 0,
       "A11 fuzz_semantics: no failures");
    ck(a11::differential_check(wave.find("wadd")->semantics,
                               wave.find("wadd")->semantics, 50, budget),
       "A11 differential_check agrees (EVIDENCE only, not a universal proof)");

    std::cout << "\n==== INTEGRATION DEMO: PASS=" << PASS << " FAIL=" << FAIL
              << " ====\n";
    std::cout << "The 'wave' dialect (added by public declarations only) acquired\n"
              << "interpretation, analysis, rewriting, proof, synthesis, IR generation\n"
              << "and VERIFIED lowering to a distinct IR representation.\n";
    std::cout << "Differential/bounded checks are evidence, NOT universal proof;\n"
              << "proof-grade claims rest on sound canonicalization + certificates.\n";
    return FAIL == 0 ? 0 : 1;
}
