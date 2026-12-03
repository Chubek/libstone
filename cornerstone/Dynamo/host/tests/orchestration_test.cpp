// ===========================================================================
// W09 -- executable facet orchestration test (production stage executors).
//
// Runs the three Forge worked projects end to end through
// dynamo::sem::a14::execute_project:
//   examples/10-forge-ir        ingest + validate          (derived schedule)
//   examples/11-forge-facets    the declared 6-stage pipeline
//   examples/12-forge-lowering  ingest + validate + lowering (derived schedule)
//
// What is asserted is REAL engine output, not a callback's self-report:
//   * analysis facts produced by a04 and cross-checked against the normative
//     evaluator (ground agreement);
//   * a transformed program whose rewrite step was re-derived by a05;
//   * a solver/certificate-gated proof result whose basis is re-derived by this
//     layer (canonical forms, not the engine's verdict string);
//   * a verified synthesis candidate (a07 + a06 verifier gate);
//   * Forge -> Mirth -> StackVM lowering verified by a09, plus the lift
//     round-trip;
//   * honest negative controls: unknown/timeout never proved, an untrusted
//     solver is discarded, bounded evidence only refutes, tampered gate
//     artifacts are refused.
//
// Build:
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/orchestration_test.cpp -o /tmp/orchestration_test
//   /tmp/orchestration_test [EXAMPLES_DIR]
// ===========================================================================
#include <dynamo/facet_executor.hpp>

#include <cstdlib>
#include <iostream>
#include <string>

using namespace dynamo::sem;
using namespace dynamo::sem::a14;

static int PASS = 0, FAIL = 0;
static void ck(bool cond, const std::string &what) {
    if (cond) { ++PASS; std::cout << "[PASS] " << what << "\n"; }
    else { ++FAIL; std::cout << "[FAIL] " << what << "\n"; }
}
static std::string sexp_of(const SemExpr &e) {
    try { return expr_to_sexp(e); } catch (...) { return "<unserializable>"; }
}
static std::string stage_table(const ExecutionReport &rep) {
    std::string s;
    for (const auto &st : rep.stages)
        s += "  " + st.id + " [" + st.facet + "] -> " + stage_status_name(st.status) + ": " +
             st.detail + "\n";
    return s;
}

int main(int argc, char **argv) {
    const std::string ex = (argc > 1) ? argv[1]
                         : (std::getenv("DYNAMO_EXAMPLES_DIR")
                                ? std::getenv("DYNAMO_EXAMPLES_DIR")
                                : "examples");
    const std::string p10 = ex + "/10-forge-ir";
    const std::string p11 = ex + "/11-forge-facets";
    const std::string p12 = ex + "/12-forge-lowering";

    // ----------------------------------------------------------------------
    // A. Discovery + ingest + validation + contract scanning
    // ----------------------------------------------------------------------
    std::cout << "\n== A. discovery / ingest / validate / contracts ==\n";
    const Discovery d10 = discover_project(p10);
    const Discovery d11 = discover_project(p11);
    const Discovery d12 = discover_project(p12);
    ck(d10.ok && d11.ok && d12.ok, "discover_project accepts all three Forge projects");
    ck(d10.project.name == "forge" && d11.project.name == "forgeopt" &&
       d12.project.name == "forgelower",
       "discovered project names (forge / forgeopt / forgelower)");
    ck(d10.project.schema == "dynamo.ir/v1" && d11.project.kind == "forgeopt" &&
       d12.project.kind == "forgelower",
       "discovered schema + ir.kind fields");

    const std::vector<Discovery> projects{d10, d11, d12};
    const ModelCatalog models = load_models(projects, Budget{});
    const ModelEntry *forge = models.find("forge");
    const ModelEntry *mirth = models.find("mirth");
    const ModelEntry *stackvm = models.find("stackvm");
    ck(forge && mirth && stackvm, "ModelCatalog ingested forge/mirth/stackvm from *.sem.json");
    ck(forge && forge->operation_count == 34 && mirth && mirth->operation_count == 34 &&
       stackvm && stackvm->operation_count == 22,
       "real a02 ingest: forge=34, mirth=34, stackvm=22 operations");
    ck(forge && forge->validation_ok && mirth && mirth->validation_ok &&
       stackvm && stackvm->validation_ok,
       "real a01::validate_strict accepted every ingested model");
    ck(SemanticModel::from_json(forge->model.to_json()).canonical_hash() == forge->canonical_hash,
       "ingested model serialization round-trips to the same canonical hash");

    const ContractCatalog contracts = scan_contracts(projects);
    const ContractSet *c11 = contracts.find_root(d11.project.root);
    const ContractSet *c12 = contracts.find_root(d12.project.root);
    ck(c11 && c11->analysis.ok && c11->rewrites.ok && c11->obligation.ok &&
       c11->synthesis.ok && c11->pipeline.ok,
       "11-forge-facets: analysis + rewrites + obligation + synthesis + pipeline contracts parsed");
    ck(c11 && c11->rewrites.rules.size() == 4 && c11->analysis.transfers.size() == 3 &&
       c11->synthesis.instructions.size() == 4,
       "typed contract content: 4 rewrite rules, 3 analysis transfers, 4 grammar instructions");
    ck(c12 && c12->lowerings.size() == 2 && c12->lowerings[0].contract.source == "forge" &&
       c12->lowerings[1].contract.target == "stackvm",
       "12-forge-lowering: forge->mirth and mirth->stackvm lowering contracts parsed");
    ck(!c11->pipeline.pipeline.stages.empty() &&
       c11->pipeline.pipeline.stages.size() == 6,
       "declared pipeline selects 6 stages (ingest, analyze, rewrite, prove, synthesize, lower)");

    // ----------------------------------------------------------------------
    // B. examples/10-forge-ir: derived schedule, ingest + validate only
    // ----------------------------------------------------------------------
    std::cout << "\n== B. 10-forge-ir (derived schedule) ==\n";
    ExecutorOptions opt10;
    const ExecutionReport r10 = execute_project(d10, contracts, models, opt10);
    std::cout << stage_table(r10);
    ck(r10.ok, "10-forge-ir executes to completion");
    ck(r10.schedule_source.find("derived") != std::string::npos &&
       r10.stages.size() == 2 && r10.stages[0].facet == "ingest" &&
       r10.stages[1].facet == "validate",
       "no pipeline document => derived ingest+validate schedule");
    const auto it_model = r10.artifacts.find("model");
    ck(it_model != r10.artifacts.end() && it_model->second.model.primary == "forge" &&
       it_model->second.model.models.size() == 1,
       "ingest produced a typed model artifact for forge");
    ck(it_model != r10.artifacts.end() && !it_model->second.verified,
       "a validated model is NOT marked verified (validation is not a proof)");
    ck(r10.artifacts.find("validation") != r10.artifacts.end(),
       "validate stage produced a re-validated validation artifact");

    // ----------------------------------------------------------------------
    // C. examples/11-forge-facets: the declared pipeline, end to end
    // ----------------------------------------------------------------------
    std::cout << "\n== C. 11-forge-facets (declared pipeline) ==\n";
    ExecutorOptions opt;
    opt.primary_model = "forge"; // 11 declares contracts only; the model lives in 10/12
    opt.budget = Budget{};
    opt.evidence_width = 4;
    opt.evidence_cases = 256;

    // Without a resolved model the ingest stage must refuse, not guess.
    const ExecutionReport r11_nomodel = execute_project(d11, contracts, models, ExecutorOptions{});
    bool all_refused = !r11_nomodel.stages.empty();
    for (const auto &s : r11_nomodel.stages)
        all_refused = all_refused && s.status == StageStatus::Refused;
    ck(!r11_nomodel.ok && all_refused &&
       r11_nomodel.stages.front().facet == "ingest" &&
       r11_nomodel.stages.front().detail.find("no canonical semantic model") !=
           std::string::npos,
       "11-forge-facets without primary_model refuses ingest and cascades (no model guess)");

    ProgramArtifact seed;
    std::string why;
    const bool seed_ok = program_from_semantics(
        forge->model, "add",
        {{"a", e_var("x", 32)}, {"b", e_const(0, 32)}}, seed, why);
    ck(seed_ok && sexp_of(seed.expr) == "(Add 32 (Var 32 \"x\") (Const 32 0))",
       "seed program instantiated from the model's declared `add` semantics: " +
           sexp_of(seed.expr));
    opt.seed_program = seed;
    opt.have_seed_program = true;

    const ExecutionReport r11 = execute_project(d11, contracts, models, opt);
    std::cout << stage_table(r11);
    ck(r11.ok, "11-forge-facets executes every declared stage");
    ck(r11.stages.size() == 6 && r11.stages[0].facet == "ingest" &&
       r11.stages[1].facet == "analysis" && r11.stages[2].facet == "rewrite" &&
       r11.stages[3].facet == "proof" && r11.stages[4].facet == "synthesis" &&
       r11.stages[5].facet == "lowering",
       "declared stage order resolved by a10::topo_order (ingest..lowering)");

    // ---- analysis: real facts + ground agreement -------------------------
    const auto it_facts = r11.artifacts.find("facts");
    ck(it_facts != r11.artifacts.end() && it_facts->second.facts.ground_agreement,
       "analysis produced facts whose Constant results agree with the normative evaluator");
    if (it_facts != r11.artifacts.end()) {
        const FactArtifact &fa = it_facts->second.facts;
        bool add_fact = false, select_fact = false;
        for (const auto &o : fa.ops) {
            if (o.op != "add") continue;
            for (const auto &l : o.lattices)
                if (l.lattice == "Constant")
                    for (const auto &kv : l.facts)
                        if (kv.first == "r" && kv.second == "3") add_fact = true;
        }
        for (const auto &g : fa.ground)
            if (g.op == "select" && g.agrees && g.eval_defined && g.eval_bits == 2)
                select_fact = true;
        ck(add_fact, "a04 constant fact for add(1,2) is r=3 (transferred from SemExpr)");
        ck(select_fact, "a04/normative ground pair select(cond=1,t=2,f=3) evaluates to 2");
        ck(fa.ops.size() == 3, "facts cover all three declared transfer ops");
    }
    const auto it_cert_an = r11.artifacts.find("certificate:analysis");
    ck(it_cert_an != r11.artifacts.end() && it_cert_an->second.verified,
       "certificate:analysis re-derives as a GROUND-evaluation certificate");
    if (it_cert_an != r11.artifacts.end()) {
        ProofBasis gb = ProofBasis::None;
        std::string gwhy;
        ck(recheck_facts_artifact(it_cert_an->second, models, &gb, &gwhy) &&
           gb == ProofBasis::GroundEvaluation,
           "independent re-check of the ground certificate returns GroundEvaluation");
    }

    // ---- rewrite: transformed program, re-derived ------------------------
    const auto it_prog = r11.artifacts.find("program");
    ck(it_prog != r11.artifacts.end() && it_prog->second.verified,
       "rewrite adopted a proof-gated transformed program (verified)");
    if (it_prog != r11.artifacts.end()) {
        const ProgramArtifact &pa = it_prog->second.program;
        ck(pa.transformed && pa.steps.size() == 1 && pa.steps[0].rule == "add_zero",
           "the applied rule is the contract's add_zero");
        ck(sexp_of(pa.expr) == "(Var 32 \"x\")",
           "program transformed to x (the model's declared add with b=0)");
        ck(pa.steps[0].rechecked && pa.steps[0].basis == ProofBasis::SoundCanonicalization,
           "rewrite step independently re-derived by a05::check_certificate");
        ck(sexp_of(pa.seed) != sexp_of(pa.expr), "seed and final programs differ");
    }

    // ---- proof: certificate/solver gated, basis re-derived ---------------
    const auto it_proof = r11.artifacts.find("certificate");
    ck(it_proof != r11.artifacts.end() && it_proof->second.verified &&
       it_proof->second.proof.proof_grade(),
       "proof artifact is proof-grade and verified");
    if (it_proof != r11.artifacts.end()) {
        const ProofArtifact &pa = it_proof->second.proof;
        ck(pa.basis == ProofBasis::SoundCanonicalization &&
           pa.proof_scope == "universal",
           "proof basis is sound canonicalization (no solver), universal scope");
        ck(pa.obligation_id == "forge-add-zero" && pa.declared_expect == "unsat",
           "proof is bound to the declared dynamo.obligation/v1 id/expect");
        ck(pa.steps.size() == 1 && pa.steps[0].independent,
           "each discharge step was independently re-derived");
        ck(!pa.solver_used && pa.solver_note.find("no external solver") != std::string::npos,
           "no external solver was bound (honest Unknown path not needed)");
        ck(pa.evidence.cases_checked == 16 && pa.evidence.exhaustive &&
           pa.evidence.mismatches == 0,
           "finite-domain evidence: 16/16 low-nibble cases agree (labelled evidence only)");
        ck(pa.evidence.note.find("EVIDENCE") != std::string::npos,
           "evidence report states it is not a universal proof");
        ProofBasis pb = ProofBasis::None;
        std::string pwhy;
        ck(recheck_proof_artifact(it_proof->second, &pb, &pwhy) &&
           pb == ProofBasis::SoundCanonicalization,
           "independent re-check of the proof artifact re-derives the basis");
    }

    // ---- synthesis: verified candidate -----------------------------------
    const auto it_cand = r11.artifacts.find("candidate");
    ck(it_cand != r11.artifacts.end() && it_cand->second.verified &&
       it_cand->second.candidate.independently_verified,
       "synthesis candidate independently verified");
    if (it_cand != r11.artifacts.end()) {
        const CandidateArtifact &ca = it_cand->second.candidate;
        ck(ca.status == SynthesisStatus::Found,
           "a07 status is Found (a candidate was adopted)");
        ck(sexp_of(ca.candidate) == "(Var 32 \"x\")" &&
           expr_to_sexp(a06::canonical_form(ca.candidate)) ==
               expr_to_sexp(a06::canonical_form(ca.target)),
           "candidate is x and canonicalises to the target Add(x,0)");
        ck(ca.verifier_engine.find("a06") != std::string::npos,
           "candidate was gated by the a06 equivalence verifier");
    }

    // ---- lowering: Forge -> Mirth -> StackVM -----------------------------
    const auto it_low = r11.artifacts.find("lowered");
    ck(it_low != r11.artifacts.end() && it_low->second.verified,
       "lowering chain is proof-grade and verified");
    if (it_low != r11.artifacts.end()) {
        const LoweringArtifact &la = it_low->second.lower;
        ck(la.hops.size() == 2 && la.hops[0].source == "forge" &&
           la.hops[0].target == "mirth" && la.hops[1].source == "mirth" &&
           la.hops[1].target == "stackvm",
           "hops are forge(graph) -> mirth(linear) -> stackvm(stack_vm)");
        bool all_good = true;
        for (const auto &h : la.hops)
            all_good = all_good && h.ok && h.certificates_checked && h.lift_ok &&
                       h.basis == ProofBasis::SoundCanonicalization;
        ck(all_good, "every hop is canonical-form reflexivity with checkable certificates "
                     "and a proof-grade lift round-trip");
        ck(!la.candidate_hash.empty(),
           "the synthesis candidate is recorded as the lowering stage's input fingerprint");
    }

    // ----------------------------------------------------------------------
    // D. Honest negative controls
    // ----------------------------------------------------------------------
    std::cout << "\n== D. honesty controls ==\n";

    // (1) A non-canonical claim with no solver is NOT proved.
    ProgramArtifact bogus;
    bogus.expr = e_var("x", 32);
    bogus.seed = e_bin(Op::Add, e_var("x", 32), e_const(1, 32));
    bogus.width = 32;
    bogus.variables = {"x"};
    bogus.origin = "test:add(x,1)";
    bogus.transformed = true;
    bogus.rules_source = "<test>";
    RewriteStep fake_step;
    fake_step.rule = "fake_claim";
    fake_step.before = bogus.seed;
    fake_step.after = bogus.expr;
    fake_step.engine_verdict = Verdict::Certified; // a self-report, must not be trusted
    fake_step.rechecked = true;
    bogus.steps.push_back(fake_step);
    a14::Artifact bogus_a = make_artifact(ArtifactKind::Program, "program", "program/json",
                                     jwrite(bogus.to_j()), "test");
    bogus_a.program = bogus;
    bogus_a.verified = true; // simulate an upstream artifact claiming verified
    const a14::Artifact *model11 = &r11.artifacts.at("model");
    const StageResult no_solver =
        run_proof(d11, *model11, bogus_a, models, *contracts.find_obligation(d11.project.root),
                  ExecutorOptions{}, "proof", "certificate");
    ck(no_solver.status == StageStatus::Ok && !no_solver.artifacts.at(0).verified &&
       !no_solver.artifacts.at(0).proof.proof_grade(),
       "Add(x,1)==x with no solver: stage runs but the result is NOT proved");
    ck(no_solver.artifacts.at(0).proof.basis == ProofBasis::Unknown,
       "undischarged claim basis is Unknown (engine self-report ignored)");

    // (2) A trusted solver reporting `timeout` is never proved.
    ExecutorOptions timeout_opt;
    timeout_opt.solver = [](const std::string &) -> a06::SolverOutcome {
        return {Verdict::Unknown, "timeout"};
    };
    timeout_opt.solver_trusted = true;
    const StageResult timed_out =
        run_proof(d11, *model11, bogus_a, models, *contracts.find_obligation(d11.project.root),
                  timeout_opt, "proof", "certificate");
    ck(!timed_out.artifacts.at(0).verified &&
       timed_out.artifacts.at(0).proof.basis == ProofBasis::Unknown,
       "solver timeout => Unknown, never proved");
    ck(timed_out.artifacts.at(0).proof.solver_used &&
       timed_out.artifacts.at(0).proof.solver_note.find("trusted") != std::string::npos,
       "the timeout backend was bound and its outcome was honestly mapped");

    // (3) An UNTRUSTED solver claiming a proof is discarded (a06 hazard).
    ExecutorOptions fake_opt;
    fake_opt.solver = [](const std::string &) -> a06::SolverOutcome {
        return {Verdict::Certified, "bogus-reason"}; // a06::solver_token would read `unsat`
    };
    fake_opt.solver_trusted = false;
    const StageResult fake =
        run_proof(d11, *model11, bogus_a, models, *contracts.find_obligation(d11.project.root),
                  fake_opt, "proof", "certificate");
    ck(!fake.artifacts.at(0).verified &&
       fake.artifacts.at(0).proof.basis == ProofBasis::Unknown,
       "untrusted backend claiming Certified is discarded (no fabricated proof)");
    ck(fake.artifacts.at(0).proof.solver_note.find("NOT acknowledged") != std::string::npos,
       "the execution records why the backend outcome was discarded");

    // (4) A trusted backend with a raw `unsat` token IS admissible, labelled external.
    ExecutorOptions unsat_opt;
    unsat_opt.solver = [](const std::string &script) -> a06::SolverOutcome {
        return {Verdict::Proved, script.find("(check-sat)") != std::string::npos ? "unsat"
                                                                                : "unknown"};
    };
    unsat_opt.solver_trusted = true;
    const StageResult via_solver =
        run_proof(d11, *model11, bogus_a, models, *contracts.find_obligation(d11.project.root),
                  unsat_opt, "proof", "certificate");
    ck(via_solver.artifacts.at(0).verified &&
       via_solver.artifacts.at(0).proof.basis == ProofBasis::SolverUnsat,
       "trusted backend + raw unsat => SolverUnsat basis, verified, labelled external");

    // (5) Bounded evidence only refutes.
    const EvidenceReport ev = bounded_differential(
        e_bin(Op::Add, e_var("x", 32), e_const(1, 32)), e_var("x", 32), {"x"}, 4, 256, Budget{});
    ck(ev.mismatches > 0 && !ev.first_counterexample.empty(),
       "bounded evidence finds a counterexample for Add(x,1)==x: " + ev.first_counterexample);
    ck(ev.note.find("never establishes") != std::string::npos,
       "bounded evidence states it cannot establish a universal claim");

    // (6) A tampered `certificate:analysis` gate is refused.
    a14::Artifact tampered = it_cert_an->second;
    {
        json::J j = json::parse(tampered.payload_json);
        for (auto &kv : j.obj) {
            if (kv.first != "ground") continue;
            if (kv.second.k != json::J::K::Arr || kv.second.arr.empty()) continue;
            for (auto &field : kv.second.arr.front().obj)
                if (field.first == "constant_fact") field.second = json::J::S("999999");
        }
        tampered.payload_json = jwrite(j);
    }
    ProofBasis tb = ProofBasis::None;
    std::string twhy;
    const bool tamper_rejected = !recheck_facts_artifact(tampered, models, &tb, &twhy);
    ck(tamper_rejected, "tampered ground fact fails independent re-check: " + twhy);
    const StageResult gated =
        run_rewrite(d11, *model11, it_facts->second, &tampered, models,
                    *contracts.find_rewrites(d11.project.root), seed, opt, "rewrite", "program");
    ck(gated.status == StageStatus::Refused,
       "rewrite stage refuses a gate artifact that fails re-check (fail-closed)");

    // (7) A negative rewrite control: a rule that cannot match leaves the program alone.
    ProgramArtifact neg_seed;
    const bool neg_ok = program_from_semantics(
        forge->model, "add", {{"a", e_var("x", 32)}, {"b", e_const(1, 32)}}, neg_seed, why);
    ck(neg_ok, "negative control seed built from the model (add with b=1)");
    const StageResult no_match =
        run_rewrite(d11, *model11, it_facts->second, &it_cert_an->second, models,
                    *contracts.find_rewrites(d11.project.root), neg_seed, opt, "rewrite", "program");
    ck(no_match.status == StageStatus::Ok && !no_match.artifacts.at(0).verified &&
       !no_match.artifacts.at(0).program.transformed &&
       sexp_of(no_match.artifacts.at(0).program.expr) == sexp_of(neg_seed.expr),
       "no matching rule: the program is unchanged and nothing is claimed verified");

    // (8) Synthesis with an insufficient grammar adopts nothing.
    SynthesisContract narrow = *contracts.find_synthesis(d11.project.root);
    narrow.source = "(Add 32 (Var 32 \"x\") (Const 32 1))"; // not reachable with `and`
    narrow.instructions = {"and"};
    narrow.max_instructions = 2;
    narrow.max_candidates = 64;
    const StageResult no_cand =
        run_synthesis(d11, *model11, it_prog->second, &it_proof->second, models, narrow, opt, "synthesis", "candidate");
    ck(no_cand.status == StageStatus::Ok && !no_cand.artifacts.at(0).verified &&
       !no_cand.artifacts.at(0).candidate.independently_verified,
       "insufficient grammar: no candidate adopted, nothing marked verified");

    // ----------------------------------------------------------------------
    // E. examples/12-forge-lowering: derived schedule
    // ----------------------------------------------------------------------
    std::cout << "\n== E. 12-forge-lowering (derived schedule) ==\n";
    const ExecutionReport r12 = execute_project(d12, contracts, models, ExecutorOptions{});
    std::cout << stage_table(r12);
    ck(r12.ok && r12.stages.size() == 3 && r12.stages[0].facet == "ingest" &&
       r12.stages[1].facet == "validate" && r12.stages[2].facet == "lowering" &&
       r12.schedule_source.find("derived") != std::string::npos,
       "12-forge-lowering derives ingest->validate->lowering and completes");
    ck(r12.artifacts.at("model").model.primary == "forge",
       "the lowering chain head (forge) selects the primary model for 12");
    const auto it_low12 = r12.artifacts.find("lowered");
    ck(it_low12 != r12.artifacts.end() && it_low12->second.verified &&
       it_low12->second.lower.hops.size() == 2,
       "12-forge-lowering verifies both hops (forge->mirth->stackvm)");

    // ----------------------------------------------------------------------
    // Summary
    // ----------------------------------------------------------------------
    std::cout << "\n== report (11-forge-facets) ==\n";
    const std::string report = r11.to_json();
    ck(!report.empty() && report.find("\"protocol\":\"dynamo.facet-execution/v1\"") !=
                              std::string::npos &&
       report.find("\"ok\":true") != std::string::npos,
       "execution report serializes deterministically with the protocol tag");
    std::cout << "report bytes=" << report.size() << " hash="
              << stable_id(report) << "\n";

    std::cout << "\n==== W09 ORCHESTRATION: PASS=" << PASS << " FAIL=" << FAIL << " ====\n";
    std::cout << "Honest verdicts: analysis facts are a GROUND claim; the rewrite/proof/\n"
                 "lowering results rest on re-derived sound canonicalization; synthesis is\n"
                 "verifier-gated; finite-domain execution is evidence only; unknown/timeout\n"
                 "and untrusted backends are never proved.\n";
    return FAIL == 0 ? 0 : 1;
}
