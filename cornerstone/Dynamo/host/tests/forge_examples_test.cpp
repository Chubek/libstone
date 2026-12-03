// ===========================================================================
// Forge worked-project integration test (owned by A00).
//
// Loads the sizable public semantic declarations from examples/10..12 and
// drives EVERY facet engine over the SAME canonical model, proving the examples
// are executable (not illustrative): validation/registry, C11 generation, ingest,
// interpretation/effects, analysis, rewriting, proof/solver, synthesis, verified
// multi-level lowering + lift, dependency-aware pipeline, and fuzz harness.
//
// Build (standalone):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/forge_examples_test.cpp -o /tmp/forge_examples_test
//   /tmp/forge_examples_test [EXAMPLES_DIR]
// (join the two documented commands on one line to run)
// CTest passes the absolute examples/ dir and also bakes it as
// -DDYNAMO_EXAMPLES_DIR (so this works from the build dir).
// ===========================================================================
#include <dynamo/semantic.hpp>
#include <dynamo/semantic_ext.hpp>
#include <dynamo/semantic_host.hpp>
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

#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#ifndef DYNAMO_EXAMPLES_DIR
#define DYNAMO_EXAMPLES_DIR "examples"
#endif

using namespace dynamo::sem;

static int PASS = 0, FAIL = 0;
static void ck(bool c, const std::string &m) {
    if (c) { ++PASS; std::cout << "[PASS] " << m << "\n"; }
    else   { ++FAIL; std::cout << "[FAIL] " << m << "\n"; }
}
static std::string slurp(const std::string &p) {
    std::ifstream f(p);
    if (!f) throw std::runtime_error("cannot read example file: " + p);
    std::stringstream s; s << f.rdbuf(); return s.str();
}

int main(int argc, char **argv) {
    const std::string ex = (argc > 1) ? argv[1]
                         : (std::getenv("DYNAMO_EXAMPLES_DIR")
                                ? std::getenv("DYNAMO_EXAMPLES_DIR")
                                : DYNAMO_EXAMPLES_DIR);
    Budget budget; // generous but bounded

    // ---- load the three public declarations + contracts --------------------
    const std::string forge_j = slurp(ex + "/10-forge-ir/forge.sem.json");
    const std::string mirth_j = slurp(ex + "/12-forge-lowering/mirth.sem.json");
    const std::string stack_j = slurp(ex + "/12-forge-lowering/stackvm.sem.json");
    const std::string lower_gl = slurp(ex + "/12-forge-lowering/contracts/lowering.graph.json");
    const std::string lower_ls = slurp(ex + "/12-forge-lowering/contracts/lowering.linear.json");
    const std::string pipeline_j = slurp(ex + "/11-forge-facets/contracts/pipeline.json");

    SemanticModel forge   = SemanticModel::from_json(forge_j);
    SemanticModel mirth   = SemanticModel::from_json(mirth_j);
    SemanticModel stackvm = SemanticModel::from_json(stack_j);
    ck(forge.size() == 34 && mirth.size() == 34 && stackvm.size() == 22,
       "loaded 3 sizable declarations (forge=34, mirth=34, stackvm=22 ops)");
    ck(SemanticModel::from_json(forge.to_json()).canonical_hash() == forge.canonical_hash(),
       "deterministic serialization round-trip (stable canonical hash)");

    // ---- A01 canonical model authority ------------------------------------
    ck(a01::validate_strict(forge).ok() && a01::validate_strict(mirth).ok() &&
       a01::validate_strict(stackvm).ok(),
       "A01 strict validation of all three IR declarations");
    a01::ModelRegistry reg;
    ck(reg.add(forge) && reg.add(mirth) && reg.add(stackvm),
       "A01 registry holds the whole multi-level project");
    ck(reg.compatible("forge", "mirth") && !a01::query_by_trait(forge, Trait::Commutative).empty(),
       "A01 version compatibility + trait query over the 34-op IR");

    // ---- W1 driver reachability (canonical report) ------------------------
    const std::string report = a13::semantic_report(forge_j);
    ck(report.find("dynamo.semantic-report/v1") != std::string::npos &&
       report.find("\"name\":\"forge\"") != std::string::npos &&
       report.find("\"validation_ok\":true") != std::string::npos,
       "W1 canonical-model report reachable for the sizable IR");

    // ---- A03 generic IR generation (no hardcoded opcodes) -----------------
    auto gen = a03::generate_c11(forge);
    bool all_ops = gen.ok;
    for (const auto &o : forge.operations())
        if (gen.c11_header.find(o.name) == std::string::npos) all_ops = false;
    ck(all_ops && a03::operation_descriptors(forge).size() == 34,
       "A03 generates C11 descriptors for ALL 34 ops from declarations");

    // ---- W3 canonical declaration ingest ----------------------------------
    auto ing = a02::ingest_semantic_model(forge_j, budget);
    ck(ing.status == a02::ProfileStatus::Ok && ing.model.size() == 34,
       "W3 ingests the canonical .sem.json declaration (34 ops)");
    ck(a02::ingest_semantic_model("{bad", budget).status == a02::ProfileStatus::Malformed,
       "W3 rejects a malformed declaration explicitly");

    // ---- A08 executable semantics / effect system -------------------------
    auto i1 = a08::interpret(forge, "add",
        std::map<std::string,Value>{{"a",{0xFFFFFFFFULL,32}},{"b",{2,32}}}, budget);
    ck(i1.terminated && (i1.result.value.bits & 0xFFFFFFFFULL) == 1ULL,
       "A08 interpret add: 0xFFFFFFFF + 2 = 1 (mod 2^32, UB-free)");
    auto i2 = a08::interpret(forge, "neg",
        std::map<std::string,Value>{{"x",{5,32}}}, budget);
    ck(i2.terminated && (i2.result.value.bits & 0xFFFFFFFFULL) == 0xFFFFFFFBULL,
       "A08 interpret neg(5)");
    auto i3 = a08::interpret(forge, "trap", {}, budget);
    ck(i3.trapped, "A08 interpret trap -> trapped");
    auto i4 = a08::interpret(forge, "udiv",
        std::map<std::string,Value>{{"a",{10,32}},{"b",{0,32}}}, budget);
    ck(i4.trapped, "A08 udiv by zero traps (no UB)");
    ck(a08::infer_effects(forge.find("store")->semantics).has(Effect::WritesMemory),
       "A08 infers WritesMemory from store semantics (no opcode switch)");

    // ---- A04 abstract interpretation --------------------------------------
    auto an = a04::analyze(forge, "add",
        std::map<std::string,Value>{{"a",{2,32}},{"b",{3,32}}},
        a04::LatticeKind::Constant, budget);
    ck(an.facts.count("r") && an.facts.at("r") == "5",
       "A04 constant analysis of add(2,3)=5 (transfer from SemExpr)");

    // ---- A05 rewriting (proof-gated) --------------------------------------
    auto rules = a05::derive_rules(forge);
    ck(!rules.empty(), "A05 derives rewrite rules from the 34-op IR");
    SemExpr prog = e_bin(Op::Add, e_var("x", 32), e_const(0, 32));
    a05::RewriteRule az;
    az.name = "add_zero";
    az.pattern = e_bin(Op::Add, e_var("$x", 32), e_const(0, 32));
    az.replacement = e_var("$x", 32);
    az.guard = "true";
    auto rw = a05::apply(forge, prog, az, budget);
    ck(rw.status == RewriteStatus::Applied && rw.certificate.independently_checkable(),
       "A05 sound add-zero rewrite Applied with checkable certificate");

    // ---- W2 proof: interchangeable solver + sound non-reflexive discharge -
    a06::DischargeConfig cfg; // empty solver => honest Unknown unless sound path
    auto pe = a06::prove_equivalence_ext(
        e_unary(Op::Neg, e_var("x", 32)),
        e_bin(Op::Sub, e_const(0, 32), e_var("x", 32)), cfg);
    ck(pe.verdict == Verdict::Certified && pe.certificate.independently_checkable(),
       "W2 non-reflexive Neg(x)==Sub(0,x) discharged by sound canonicalization");
    ck(a06::classify_check("sat", "sat", false, "none") != Verdict::Proved,
       "expect:sat + sat is NEVER proved (regression)");
    a06::DischargeConfig with_solver;
    with_solver.solver = [](const std::string &script) -> a06::SolverOutcome {
        return {script.find("(check-sat)") != std::string::npos
                    ? Verdict::Unknown : Verdict::Unknown, "fake solver inconclusive"};
    };
    auto pu = a06::prove_equivalence_ext(
        e_bin(Op::Add, e_var("x", 32), e_const(1, 32)),
        e_var("x", 32), with_solver);
    ck(!is_proof_grade(pu.verdict),
       "W2 injected solver unknown -> NOT proof-grade");

    // ---- A07 / W2 synthesis (bounded, verified) ---------------------------
    a07::SynthRequest sr;
    sr.target = e_bin(Op::Add, e_const(2, 32), e_const(3, 32));
    sr.grammar = {Op::Add, Op::Const, Op::Sub};
    sr.immediates = {0, 1, 2, 3};
    sr.width = 32;
    sr.budget = budget;
    auto sy = a07::synthesize(sr, &forge);
    ck(sy.status == SynthesisStatus::Found && sy.certificate.independently_checkable(),
       "A07 bounded synthesis Found with verified certificate");
    a07::SynthVerifier verifier = [](const SemExpr &c, const SemExpr &t) -> Verdict {
        return expr_to_sexp(c) == expr_to_sexp(t) ? Verdict::Certified : Verdict::Unknown;
    };
    auto syx = a07::synthesize_ext(sr, &forge, verifier);
    ck(syx.status != SynthesisStatus::Found ||
       syx.certificate.independently_checkable(),
       "W2 verifier-gated synthesis never adopts an unverified candidate");

    // ---- A09 / W3 verified multi-level lowering + lift ---------------------
    auto cgl = a09::parse_contract(lower_gl);
    auto gl = a09::verify_lowering(forge, mirth, cgl, budget);
    ck(gl.ok && is_proof_grade(gl.verdict),
       "A09 forge(graph) -> mirth(linear) lowering is proof-grade");
    bool gl_certs = gl.certificates.size() >= 34;
    for (const auto &c : gl.certificates)
        gl_certs = gl_certs && c.independently_checkable();
    ck(gl_certs, "A09 all graph->linear certificates independently checkable");
    auto lift_out = a09::lift(forge, mirth, cgl, budget);
    ck(lift_out.ok && is_proof_grade(lift_out.verdict),
       "W3 bidirectional lift round-trip is proof-grade");
    auto cls = a09::parse_contract(lower_ls);
    auto ls = a09::verify_lowering(mirth, stackvm, cls, budget);
    ck(ls.ok && is_proof_grade(ls.verdict),
       "A09 mirth(linear) -> stackvm lowering is proof-grade");

    // ---- A10 dependency-aware pipeline ------------------------------------
    auto pl = a10::parse_pipeline(pipeline_j);
    ck(pl.stages.size() == 6 && !a10::has_cycle(pl),
       "A10 parses the 6-stage Forge facet schedule (acyclic)");
    Certificate vc;
    vc.kind = "analysis"; vc.subject = "forge:analysis-facts";
    vc.source_hash = stable_id("forge"); vc.target_hash = stable_id("facts");
    vc.verdict = Verdict::Certified; vc.solver = "reflexivity";
    vc.rules = {"sound-norm"};
    vc.evidence = Certificate::compute_evidence(
        vc.source_hash, vc.target_hash, vc.verdict, vc.subject, vc.rules);
    const std::string certjson = vc.to_json();
    auto run = a10::execute(pl,
        [certjson](const a10::Stage &s, const std::map<std::string, Artifact> &) -> Artifact {
            Artifact a; a.id = "fact:" + s.id; a.type = "fact";
            a.payload_json = "{}"; a.verified = true;
            if (s.id == "analyze") {
                a.id = "certificate:analysis"; a.type = "certificate";
                a.payload_json = certjson;
            }
            return a;
        });
    ck(!run.ok, "A10 REFUSES legacy self-hashed certificate authorization (F-1)");
    ck(!run.authorization_established,
       "A10 never reports legacy authorization as established");

    // ---- A11 property/fuzz correctness ------------------------------------
    ck(a11::fuzz_semantics(50, budget).failed == 0,
       "A11 fuzz harness: no failures over the canonical evaluator");

    std::cout << "\n==== FORGE EXAMPLES: PASS=" << PASS << " FAIL=" << FAIL << " ====\n";
    std::cout << "Differential/bounded checks are evidence, NOT universal proof;\n"
              << "proof-grade claims rest on sound canonicalization + certificates.\n";
    return FAIL == 0 ? 0 : 1;
}
