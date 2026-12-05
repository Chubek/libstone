// W08 -- certificate bundles, offline replay, invalidation, outcome classes.
//
// Compile + run (single line):
//   c++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/bundle_replay_test.cpp -o /tmp/bundle && /tmp/bundle
//
// Header-only, no fixtures on disk. What this establishes:
//   * export -> import -> export is byte-identical (canonical encoding);
//   * offline replay re-derives both obligations from the bundle text alone,
//     after the run that produced it is gone, and cannot upgrade a claim;
//   * editing one payload invalidates exactly its transitive dependents and no
//     invalidated artifact is reported as verified;
//   * the stable-ID rule: equal (name,type,payload) collides by identity,
//     equal payloads share a content hash, unequal payloads never share an id;
//   * nine classes of malformed bundle, each refused with its own code;
//   * the total outcome mapping, one case per enum value;
//   * a bundle is published by rename, and a truncated file is refused.

#include <dynamo/bundle.hpp>

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace sem = dynamo::sem;
namespace strict = dynamo::sem::a10::strict;
namespace b = dynamo::sem::a10::bundle;
namespace json = dynamo::sem::json;

static int g_checks = 0;
static int g_failures = 0;

static void check(bool ok, const std::string &label) {
  ++g_checks;
  std::cout << (ok ? "PASS " : "FAIL ") << label << "\n";
  if (!ok) ++g_failures;
}

static void check_code(const b::ImportResult &r, const std::string &want,
                       const std::string &label) {
  check(!r.ok && r.refusal.code == want,
        label + " [code=" + (r.refusal.code.empty() ? "<none>" : r.refusal.code) +
            (r.refusal.detail.empty() ? "" : "; " + r.refusal.detail) + "]");
}

// ---------------------------------------------------------------------------
// Fixture run: ingest -> certify -> rewrite -> certify2 -> rewrite2
//   source --(ob1)--> target --(ob2)--> final
// `note` is deliberately unrelated to the chain.
// ---------------------------------------------------------------------------
static std::string program_payload(const sem::SemExpr &e) {
  json::J j = json::J::O();
  j.obj.emplace_back("semantics", json::J::S(sem::expr_to_sexp(e)));
  return json::write(j);
}

static std::string facts_payload() {
  json::J j = json::J::O();
  json::J a = json::J::A();
  a.arr.push_back(json::J::S("independent"));
  j.obj.emplace_back("facts", std::move(a));
  return json::write(j);
}

static std::string cert_payload(const std::string &obligation,
                                const sem::SemExpr &lhs,
                                const sem::SemExpr &rhs) {
  strict::ReplayCertificate c;
  c.obligation = obligation;
  c.kind = "equivalence";
  c.domain = {8, {"x"}};
  c.lhs = sem::expr_to_sexp(lhs);
  c.rhs = sem::expr_to_sexp(rhs);
  c.source_hash = strict::semantics_hash(c.lhs);
  c.target_hash = strict::semantics_hash(c.rhs);
  c.rules = {"docs/17-bitvector-semantics"};
  return c.to_json();
}

static const char *kPipelineDocument = R"({
  "protocol": "dynamo.pipeline-strict/v1",
  "version": "1.0.0",
  "name": "bundle-chain",
  "stages": [
    {"id": "ingest", "facet": "ingest", "needs": [], "produces": ["source", "note"],
     "input_types": {}, "output_types": {"source": "program", "note": "facts"}},
    {"id": "certify", "facet": "proof", "needs": ["source"], "produces": ["certificate"],
     "input_types": {"source": "program"}, "output_types": {"certificate": "certificate"}},
    {"id": "rewrite", "facet": "rewrite", "needs": ["source", "certificate"],
     "produces": ["target"],
     "input_types": {"source": "program", "certificate": "certificate"},
     "output_types": {"target": "program"},
     "certificate": "certificate", "obligation": "ob1"},
    {"id": "certify2", "facet": "proof", "needs": ["target"], "produces": ["certificate2"],
     "input_types": {"target": "program"}, "output_types": {"certificate2": "certificate"}},
    {"id": "rewrite2", "facet": "rewrite", "needs": ["target", "certificate2"],
     "produces": ["final"],
     "input_types": {"target": "program", "certificate2": "certificate"},
     "output_types": {"final": "program"},
     "certificate": "certificate2", "obligation": "ob2"}
  ],
  "obligations": [
    {"id": "ob1", "kind": "equivalence", "source": "source", "target": "target",
     "width": 8, "variables": ["x"]},
    {"id": "ob2", "kind": "equivalence", "source": "target", "target": "final",
     "width": 8, "variables": ["x"]}
  ]
})";

static std::map<std::string, std::string> fixture_payloads() {
  const auto x = sem::e_var("x", 8);
  const auto one = sem::e_const(1, 8);
  const auto add_x_1 = sem::e_bin(sem::Op::Add, x, one);
  const auto add_1_x = sem::e_bin(sem::Op::Add, one, x);
  return {
      {"source", program_payload(add_x_1)},
      {"note", facts_payload()},
      {"certificate", cert_payload("ob1", add_x_1, add_1_x)},
      {"target", program_payload(add_1_x)},
      {"certificate2", cert_payload("ob2", add_1_x, add_x_1)},
      // `final` carries the same bytes as `source`: equal payloads, different
      // artifact name => equal content hash, different artifact id.
      {"final", program_payload(add_x_1)},
  };
}

static std::map<std::string, std::string> fixture_types() {
  return {{"source", "program"},      {"note", "facts"},
          {"certificate", "certificate"}, {"target", "program"},
          {"certificate2", "certificate"}, {"final", "program"}};
}

static strict::StrictRun fixture_run() {
  const auto payloads = fixture_payloads();
  const auto types = fixture_types();
  strict::StrictRunner runner = [payloads, types](
                                    const strict::StrictStage &stage,
                                    const std::map<std::string, strict::StrictArtifact> &) {
    strict::StrictOutputs out;
    for (const auto &name : stage.produces) {
      sem::Artifact a;
      a.id = name;
      a.type = types.at(name);
      a.payload_json = payloads.at(name);
      a.verified = true; // producer self-report; never authorization
      out.by_name.emplace(name, a);
    }
    return out;
  };
  strict::StrictResolver resolver =
      [](const strict::StrictStage &stage,
         const std::map<std::string, strict::StrictArtifact> &available) {
        strict::StrictAcks acks;
        for (const auto &n : stage.needs)
          acks.emplace_back(n, available.at(n).provenance);
        return acks;
      };
  return strict::execute_strict_text(kPipelineDocument, runner, resolver);
}

// The fixture is built here and only its canonical bytes leave this function:
// every replay test below runs from the text, with the run out of scope.
static std::string fixture_bundle_text(strict::StrictRun *keep = nullptr) {
  strict::StrictRun run = fixture_run();
  if (keep) *keep = run;
  b::ExportOptions opts;
  opts.producer_name = "dynamo-bundle-test";
  opts.producer_version = "0.1";
  opts.pipeline = "bundle-chain";
  opts.inputs.push_back({"pipeline.json", "pipeline-document", kPipelineDocument});
  const b::ExportResult r = b::try_export_bundle(run, opts);
  if (!r.ok) {
    std::cerr << "fixture export refused [" << r.refusal.code << "]: "
              << r.refusal.detail << "\n";
    return std::string();
  }
  return r.text;
}

// Rebuild a bundle's bytes after mutating the parsed document. The model
// canonicalises again, so only semantic defects survive to the refusal checks.
static std::string reserialise(const std::string &text,
                               const std::function<void(json::J &)> &mutate) {
  json::J j = json::parse(text);
  mutate(j);
  return b::detail::canonical(j);
}

static json::J *field(json::J &j, const std::string &key) {
  for (auto &p : j.obj)
    if (p.first == key) return &p.second;
  return nullptr;
}

static void erase(json::J &j, const std::string &key) {
  for (std::size_t i = 0; i < j.obj.size(); ++i)
    if (j.obj[i].first == key) {
      j.obj.erase(j.obj.begin() + static_cast<std::ptrdiff_t>(i));
      return;
    }
}

static bool replace_once(std::string &text, const std::string &from,
                         const std::string &to) {
  const auto pos = text.find(from);
  if (pos == std::string::npos) return false;
  text.replace(pos, from.size(), to);
  return true;
}

static void test_exact_binding() {
  const auto model = sem::SemanticModel("proof-fixture").to_json();
  auto execute = [&](std::string target_suffix, std::string claim_model,
                     strict::Scheme claim_scheme = strict::Scheme::Auto,
                     bool add_assumptions = false, bool noncanonical_witness = false) {
    auto parsed = strict::parse_strict_pipeline(kPipelineDocument);
    parsed.pipeline.binding_model = model;
    auto payloads = fixture_payloads();
    const auto types = fixture_types();
    for (auto &[name, payload] : payloads) {
      if (types.at(name) != "program") continue;
      auto j = json::parse(payload);
      j.obj.emplace_back("protocol", json::J::S(strict::kBoundProgramProtocol));
      j.obj.emplace_back("width", json::J::I(8));
      j.obj.emplace_back("variables", json::J::A());
      field(j, "variables")->arr.push_back(json::J::S("x"));
      if (add_assumptions && name == "target")
        j.obj.emplace_back("assumptions", json::J::A());
      payload = json::write(j);
    }
    return strict::execute_strict(
        parsed.pipeline, [&](const auto &stage, const auto &inputs) {
          if (inputs.size() != stage.needs.size())
            throw std::runtime_error("runner saw undeclared input");
          strict::StrictOutputs out;
          for (const auto &name : stage.produces) {
            std::string payload = payloads.at(name);
            if (types.at(name) == "certificate") {
              const std::string ob_id = name == "certificate" ? "ob1" : "ob2";
              const auto &ob = parsed.pipeline.obligations.at(ob_id);
              const auto &source = inputs.at(ob.source_artifact);
              strict::ReplayCertificate cert;
              cert.obligation = ob_id;
              cert.kind = ob.kind;
              cert.domain = ob.domain;
              cert.lhs = json::parse(source.payload_json).str("semantics");
              cert.rhs = json::parse(payloads.at(ob.target_artifact)).str("semantics");
              cert.source_hash = strict::semantics_hash(cert.lhs);
              cert.target_hash = strict::semantics_hash(cert.rhs);
              if (noncanonical_witness) cert.lhs += " ";
              cert.scheme = claim_scheme;
              cert.binding = strict::proof_binding(
                  claim_model, ob, name == "certificate" ? "rewrite" : "rewrite2",
                  source, "program", payloads.at(ob.target_artifact));
              payload = cert.to_json();
            }
            if (name == "target") payload += target_suffix;
            sem::Artifact artifact;
            artifact.id = name;
            artifact.type = types.at(name);
            artifact.payload_json = std::move(payload);
            artifact.verified = true;
            out.by_name.emplace(name, std::move(artifact));
          }
          return out;
        }, [](const auto &stage, const auto &available) {
          strict::StrictAcks acks;
          for (const auto &n : stage.needs) acks.emplace_back(n, available.at(n).provenance);
          return acks;
        });
  };
  const auto good = execute("", model);
  check(good.ok && good.artifacts.at("target").proof_authorized,
        "v2 exact payload certificates authorize their targets");
  for (const auto &run : {
           execute(" ", model), execute("", model + " "),
           execute("", model, strict::Scheme::Affine),
           execute("", model, strict::Scheme::Auto, true),
           execute("", model, strict::Scheme::Auto, false, true)}) {
    check(!run.ok && !run.artifacts.count("target") && !run.artifacts.count("certificate2"),
          "changed payload, model, evidence scheme, assumptions or witness block the target and consumer");
  }
  std::string lowering = kPipelineDocument;
  replace_once(lowering, R"("facet": "rewrite")", R"("facet": "lowering")");
  const auto invalid_lowering = strict::parse_strict_pipeline(lowering);
  check(!invalid_lowering.ok && invalid_lowering.errors.front().find("payload replay checker") !=
                                    std::string::npos,
        "lowering cannot substitute a generic scalar term obligation");
  b::ExportOptions opts;
  opts.pipeline = "bundle-chain";
  opts.inputs.push_back({"pipeline.json", "pipeline-document", kPipelineDocument});
  const auto exported = b::try_export_bundle(good, opts);
  check(exported.ok && exported.text.find(b::kBoundProtocol) != std::string::npos,
        "a successful strict run exports the v2 bundle: " + exported.refusal.detail);
  if (!exported.ok) return;
  check(b::replay_bundle(exported.text).fully_proved, "v2 proof is re-derived offline");
  const auto wrong_model = reserialise(exported.text, [](json::J &root) {
    field(root, "binding_model")->s = sem::SemanticModel("different-model").to_json();
  });
  const auto rejected = b::replay_bundle(wrong_model);
  check(rejected.ok && !rejected.fully_proved && rejected.proved_obligations == 0,
        "offline binding refuses the altered model and blocks dependent approval");
  const auto wrong_domain = reserialise(exported.text, [](json::J &root) {
    for (auto &stage : field(root, "stages")->arr)
      if (stage.str("id") == "rewrite") ++field(*field(stage, "domain"), "width")->i;
  });
  check_code(b::import_bundle(wrong_domain), "bundle.obligation-mismatch",
             "v2 bundle domain must match the original schedule");
  const auto altered_payload = reserialise(exported.text, [](json::J &root) {
    for (auto &artifact : field(root, "artifacts")->arr) {
      if (artifact.str("name") != "final") continue;
      const auto name = artifact.str("name");
      const auto type = artifact.str("type");
      auto &payload = field(artifact, "payload")->s;
      payload += " ";
      field(artifact, "id")->s = b::artifact_id_text(name, type, payload);
      field(artifact, "content_hash")->s = std::to_string(b::content_hash_of(type, payload));
      std::vector<std::pair<std::string, sem::EntityId>> inputs;
      for (const auto &dep : *artifact.array("derived_from"))
        inputs.emplace_back(dep.str("name"), std::stoull(dep.str("provenance")));
      field(artifact, "provenance")->s = std::to_string(
          strict::provenance_seal(artifact.str("producer"), type, payload, inputs));
    }
  });
  const auto tampered = b::replay_bundle(altered_payload);
  check(tampered.ok && tampered.proved_obligations == 1 && !tampered.fully_proved,
        "recomputed IDs do not authorize a byte-distinct final payload");
  auto no_schedule = opts;
  no_schedule.inputs.clear();
  check(!b::try_export_bundle(good, no_schedule).ok,
        "bound export requires the original schedule");
}

static void test_scalar_lowering() {
  auto schedule = json::parse(kPipelineDocument);
  auto &stages = field(schedule, "stages")->arr;
  stages.resize(3);
  field(stages.back(), "facet")->s = "lowering";
  auto &obligations = field(schedule, "obligations")->arr;
  obligations.resize(1);
  field(obligations.front(), "kind")->s = strict::kScalarLowering;
  const std::string document = json::write(schedule);

  const auto x = sem::e_var("x", 8);
  const auto a = sem::e_var("a", 8);
  auto operation_model = [](const char *name, const sem::SemExpr &body) {
    sem::OperationDecl decl;
    decl.name = "step";
    decl.operands = {{"a", sem::t_int(8)}};
    decl.results = {{"r", sem::t_int(8)}};
    decl.effects = sem::Effect::Pure;
    decl.semantics = body;
    sem::SemanticModel model(name);
    model.add_operation(std::move(decl));
    return model;
  };
  const auto source_model = operation_model("lower-source", a);
  auto payload = [&](const sem::SemanticModel &model) {
    auto j = json::J::O();
    j.obj.emplace_back("protocol", json::J::S(strict::kStrictOperationProtocol));
    j.obj.emplace_back("model", json::parse(model.to_json()));
    j.obj.emplace_back("operation", json::J::S("step"));
    auto bindings = json::J::O();
    bindings.obj.emplace_back("a", json::J::S(sem::expr_to_sexp(x)));
    j.obj.emplace_back("bindings", std::move(bindings));
    return json::write(j);
  };
  auto parsed = strict::parse_strict_pipeline(document);
  parsed.pipeline.binding_model = source_model.to_json();
  const auto types = fixture_types();
  auto execute = [&](const std::string &target_payload, const sem::SemExpr &claimed_rhs) {
    return strict::execute_strict(
        parsed.pipeline, [&](const auto &stage, const auto &inputs) {
          std::map<std::string, std::string> bytes{
              {"source", payload(source_model)}, {"target", target_payload},
              {"note", facts_payload()}};
          if (stage.id == "certify") {
            const auto &ob = parsed.pipeline.obligations.at("ob1");
            strict::ReplayCertificate cert;
            cert.obligation = ob.id;
            cert.kind = ob.kind;
            cert.domain = ob.domain;
            cert.lhs = sem::expr_to_sexp(x);
            cert.rhs = sem::expr_to_sexp(claimed_rhs);
            cert.source_hash = strict::semantics_hash(cert.lhs);
            cert.target_hash = strict::semantics_hash(cert.rhs);
            cert.binding = strict::proof_binding(parsed.pipeline.binding_model, ob, "rewrite",
                                                 inputs.at("source"), "program", target_payload);
            bytes["certificate"] = cert.to_json();
          }
          strict::StrictOutputs out;
          for (const auto &name : stage.produces) {
            sem::Artifact artifact;
            artifact.id = name;
            artifact.type = types.at(name);
            artifact.payload_json = bytes.at(name);
            out.by_name.emplace(name, std::move(artifact));
          }
          return out;
        }, [](const auto &stage, const auto &available) {
          strict::StrictAcks acks;
          for (const auto &n : stage.needs) acks.emplace_back(n, available.at(n).provenance);
          return acks;
        });
  };
  const auto zero = sem::e_const(0, 8);
  const auto target = operation_model("lower-target", sem::e_bin(sem::Op::Add, a, zero));
  const auto good = execute(payload(target), sem::e_bin(sem::Op::Add, x, zero));
  check(good.ok, "lowering re-derives the actual operation applications");
  b::ExportOptions opts;
  opts.pipeline = "bundle-chain";
  opts.inputs.push_back({"pipeline.json", "pipeline-document", document});
  const auto exported = b::try_export_bundle(good, opts);
  check(exported.ok && b::replay_bundle(exported.text).fully_proved,
        "operation lowering replays offline from the v2 bundle: " + exported.refusal.detail);
  if (good.ok) {
    const auto &lowered = good.artifacts.at("target");
    const strict::Obligation ob{"next", "rewrite", "target", "rewritten", {8, {"x"}}};
    strict::StrictArtifact result, evidence;
    result.id = ob.target_artifact;
    result.type = "program";
    auto j = json::parse(program_payload(x));
    j.obj.emplace_back("protocol", json::J::S(strict::kBoundProgramProtocol));
    j.obj.emplace_back("width", json::J::I(8));
    j.obj.emplace_back("variables", json::J::A());
    field(j, "variables")->arr.push_back(json::J::S("x"));
    result.payload_json = json::write(j);
    strict::ReplayCertificate cert;
    cert.obligation = ob.id;
    cert.kind = ob.kind;
    cert.domain = ob.domain;
    cert.lhs = sem::expr_to_sexp(sem::e_bin(sem::Op::Add, x, zero));
    cert.rhs = sem::expr_to_sexp(x);
    cert.source_hash = strict::semantics_hash(cert.lhs);
    cert.target_hash = strict::semantics_hash(cert.rhs);
    cert.binding = strict::proof_binding(good.binding_model, ob, "simplify", lowered,
                                         result.type, result.payload_json);
    evidence.payload_json = cert.to_json();
    check(strict::replay_artifact_terms(ob, "simplify", good.binding_model,
                                       lowered, result, evidence).verified(),
          "a subsequent term rewrite re-derives a lowered operation input");
  }

  const auto bad_target = operation_model("lower-target",
      sem::e_bin(sem::Op::Add, a, sem::e_const(1, 8)));
  const auto forged = execute(payload(bad_target), x);
  check(!forged.ok && !forged.artifacts.count("target"),
        "a certificate with exact bytes and a forged identity term cannot release changed lowering");
  const auto false_claim = execute(payload(bad_target),
                                  sem::e_bin(sem::Op::Add, x, sem::e_const(1, 8)));
  check(!false_claim.ok && !false_claim.artifacts.count("target") &&
            false_claim.diagnostics.back().find("counterexample") != std::string::npos,
        "a faithful but invalid lowering witness is concretely refuted");
}

// ---------------------------------------------------------------------------
// A. canonical round-trip
// ---------------------------------------------------------------------------
static void test_round_trip() {
  std::cout << "== A. round-trip and canonical encoding ==\n";
  const std::string text = fixture_bundle_text();
  check(!text.empty(), "the fixture run exports a bundle");
  check(text.find("\"protocol\":\"dynamo.certificate-bundle/v1\"") !=
            std::string::npos,
        "the bundle is the versioned, self-describing protocol");
  check(text.find("\"producer\":{\"name\":\"dynamo-bundle-test\"") !=
            std::string::npos,
        "the producer is recorded");
  check(fixture_bundle_text() == text,
        "two exports of the same run are byte-identical (no clock, no locale)");

  const b::ImportResult first = b::import_bundle(text);
  check(first.ok, "the exported bundle imports");
  if (!first.ok) return;
  check(first.bundle.canonical() == text, "import -> export is byte-identical");
  check(first.bundle.artifacts.size() == 6, "six artifacts are recorded");
  check(first.bundle.stages.size() == 5, "five stages are recorded");
  check(first.bundle.order == std::vector<std::string>({"ingest", "certify",
                                                        "rewrite", "certify2",
                                                        "rewrite2"}),
        "the executed stage order is recorded");
  check(first.bundle.artifacts[0].name == "certificate",
        "artifacts are canonically ordered by name");
  check(first.bundle.artifacts[0].payload == fixture_payloads().at("certificate"),
        "the certificate payload is carried byte-exact");
  check(first.bundle.inputs.size() == 1 &&
            first.bundle.inputs[0].payload == kPipelineDocument,
        "the original pipeline document is carried byte-exact");
  check(first.bundle.canonical() == b::import_bundle(first.bundle.canonical()).bundle.canonical(),
        "re-import of a re-export is stable");
}

// ---------------------------------------------------------------------------
// B. offline replay from the bundle alone
// ---------------------------------------------------------------------------
static void test_offline_replay() {
  std::cout << "== B. offline replay ==\n";
  // Build, then drop the run: only the text crosses this line.
  const std::string text = fixture_bundle_text();
  const b::ReplayReport rep = b::replay_bundle(text);
  check(rep.ok, "replay accepts the bundle");
  check(rep.refusal.code.empty(), "replay reports no refusal");
  check(rep.obligations == 2, "two obligations are recorded");
  check(rep.proved_obligations == 2, "both are re-derived from the record");
  check(rep.fully_proved, "the bundle replays as FULLY-PROVED");
  bool all_agree = true, saw_rewrite = false, saw_ingest = false;
  for (const auto &s : rep.stages) {
    if (s.offline != s.recorded) all_agree = false;
    if (s.id == "rewrite" || s.id == "rewrite2")
      saw_rewrite = s.offline == b::Outcome::Proved && s.authorized;
    if (s.id == "ingest") saw_ingest = s.offline == b::Outcome::Sampled;
  }
  check(all_agree, "every stage's offline outcome equals the recorded outcome");
  check(saw_rewrite, "term obligations re-derive as proved");
  check(saw_ingest, "a stage without an obligation is sampled, not proved");
  for (const auto &a : rep.artifacts)
    if (a.name == "target")
      check(a.authorized && a.offline == b::Outcome::Proved,
            "the proof artifact is authorized by re-derived proof");

  // The report is machine readable and canonical.
  const std::string j = rep.canonical();
  check(j.find("\"protocol\":\"dynamo.certificate-bundle-report/v1\"") !=
            std::string::npos,
        "the replay report carries its own protocol");
  check(j.find("\"fully_proved\":true") != std::string::npos,
        "the report states fully_proved in JSON");
  check(b::detail::canonical(json::parse(j)) == j, "the report is canonical JSON");

  // A bundle whose recorded verdict is `sampled` cannot be replayed as proved.
  std::string downgraded = text;
  const bool edited = replace_once(downgraded, "\"outcome\":\"proved\"",
                                   "\"outcome\":\"sampled\"");
  check(edited, "the fixture contains a proved outcome to downgrade");
  const b::ImportResult sr = b::import_bundle(reserialise(downgraded, [](json::J &) {}));
  check(!sr.ok, "a proved artifact downgraded to sampled no longer authorizes "
                "[code=" + sr.refusal.code + "]");

  // The trust rule: a recorded decision authorizes the trusted artifact, but a
  // dependent obligation is NOT satisfied by it and is downgraded.
  const std::string trusted = reserialise(text, [](json::J &j) {
    json::J *arts = field(j, "artifacts");
    for (auto &a : arts->arr)
      if (field(a, "name")->s == "target") {
        field(a, "outcome")->s = "trusted";
        field(a, "authorized")->b = true;
      }
    json::J *stages = field(j, "stages");
    for (auto &st : stages->arr)
      if (field(st, "id")->s == "rewrite") field(st, "outcome")->s = "trusted";
    json::J *sum = field(j, "summary");
    field(*sum, "proved")->i = 1;
    field(*sum, "trusted")->i = 1;
    json::J *tr = field(j, "trust");
    json::J d = json::J::O();
    d.obj.emplace_back("subject", json::J::S("target"));
    d.obj.emplace_back("decision", json::J::S("accepted"));
    d.obj.emplace_back("reason", json::J::S("native hook contract, reviewed"));
    d.obj.emplace_back("by", json::J::S("w08-test"));
    tr->arr.push_back(std::move(d));
  });
  const b::ReplayReport tr = b::replay_bundle(trusted);
  check(tr.ok, "a bundle with a recorded trust decision imports");
  bool trusted_ok = false, dependent_denied = false;
  for (const auto &st : tr.stages) {
    if (st.id == "rewrite") trusted_ok = st.offline == b::Outcome::Trusted && st.authorized;
    if (st.id == "rewrite2")
      dependent_denied = !st.authorized && !b::may_authorize(st.offline);
  }
  check(trusted_ok, "a trusted claim is honoured only through its recorded decision");
  check(dependent_denied,
        "a dependent obligation is not satisfied by a trusted input");
  check(!tr.fully_proved && tr.proved_obligations == 0,
        "a trusted input never counts as a proved obligation");

  // Re-execution disabled: structural replay cannot claim proof.
  b::ReplayOptions structural;
  structural.reexecute = false;
  const b::ReplayReport srep = b::replay_bundle(text, structural);
  check(srep.ok && !srep.fully_proved && srep.proved_obligations == 0,
        "structural-only replay never claims a proof");
}

// ---------------------------------------------------------------------------
// C. invalidation
// ---------------------------------------------------------------------------
static void test_invalidation() {
  std::cout << "== C. invalidation ==\n";
  const std::string text = fixture_bundle_text();
  const b::ImportResult ir = b::import_bundle(text);
  if (!ir.ok) {
    check(false, "invalidation fixture imports");
    return;
  }
  const auto payloads = fixture_payloads();
  const auto types = fixture_types();

  // Edit `source`: the whole chain must fall, `note` must not.
  b::Edit e;
  e.name = "source";
  e.type = types.at("source");
  e.payload = program_payload(sem::e_bin(sem::Op::Add, sem::e_var("x", 8),
                                         sem::e_const(2, 8)));
  const b::InvalidationReport r = b::invalidate_bundle(ir.bundle, {e});
  check(r.ok, "invalidation computes [code=" + r.refusal.code + "]");
  const std::vector<std::string> want = {"certificate", "certificate2", "final",
                                         "source", "target"};
  check(r.invalidated == want,
        "editing one payload invalidates exactly its transitive dependents");
  check(r.unchanged == std::vector<std::string>({"note"}),
        "the unrelated artifact is untouched");
  check(r.stale_stages == std::vector<std::string>({"certify", "certify2", "ingest",
                                                    "rewrite", "rewrite2"}),
        "every stage whose output is invalidated is marked stale");
  bool no_false_verification = true, downgraded = true;
  for (const auto &en : r.entries) {
    const bool invalid =
        std::find(want.begin(), want.end(), en.name) != want.end();
    if (invalid && en.authorized_after) no_false_verification = false;
    if (invalid && en.after != b::Outcome::Unsupported) downgraded = false;
  }
  check(no_false_verification,
        "no invalidated artifact is reported as authorized/verified");
  check(downgraded, "an invalidated artifact's outcome becomes unsupported");
  check(r.canonical().find("\"operation\":\"invalidate\"") != std::string::npos,
        "the invalidation report is machine readable");

  // Edit `target`: only the suffix falls.
  b::Edit t;
  t.name = "target";
  t.payload = program_payload(sem::e_bin(sem::Op::Add, sem::e_var("x", 8),
                                         sem::e_const(3, 8)));
  const b::InvalidationReport rt = b::invalidate_bundle(ir.bundle, {t});
  check(rt.ok && rt.invalidated == std::vector<std::string>({"certificate2",
                                                             "final", "target"}),
        "editing an intermediate artifact invalidates only its suffix");
  check(rt.unchanged == std::vector<std::string>({"certificate", "note", "source"}),
        "the prefix and the unrelated artifact survive");

  // Editing an unrelated artifact invalidates only itself.
  b::Edit n;
  n.name = "note";
  n.payload = facts_payload() + " ";
  const b::InvalidationReport rn = b::invalidate_bundle(ir.bundle, {n});
  check(rn.ok && rn.invalidated == std::vector<std::string>({"note"}) &&
            rn.stale_stages == std::vector<std::string>({"ingest"}),
        "editing an unrelated artifact leaves the chain alone");

  // An edit that reproduces the recorded bytes changes nothing.
  b::Edit same;
  same.name = "source";
  same.payload = payloads.at("source");
  const b::InvalidationReport rs = b::invalidate_bundle(ir.bundle, {same});
  check(rs.ok && rs.invalidated.empty() &&
            rs.unchanged.size() == rs.entries.size(),
        "an edit that reproduces the payload invalidates nothing");

  // An unknown artifact is reported, never invented.
  b::Edit ghost;
  ghost.name = "ghost";
  ghost.payload = "{}";
  const b::InvalidationReport rg = b::invalidate_bundle(ir.bundle, {ghost});
  check(rg.ok && rg.unknown == std::vector<std::string>({"ghost"}) &&
            rg.invalidated.empty(),
        "an edit for an absent artifact is reported as unknown");
}

// ---------------------------------------------------------------------------
// D. collision audit
// ---------------------------------------------------------------------------
static void test_collisions() {
  std::cout << "== D. stable ids and collisions ==\n";
  const std::string p1 = "{\"semantics\":\"(add x 1)\"}";
  const std::string p2 = "{\"semantics\":\"(add x 2)\"}";
  check(b::artifact_id_text("a", "program", p1) ==
            b::artifact_id_text("a", "program", p1),
        "equal (name,type,payload) collide by identity");
  check(b::artifact_id_text("a", "program", p1) !=
            b::artifact_id_text("a", "program", p2),
        "equal names with different payloads never share an id");
  check(b::artifact_id_text("a", "program", p1) !=
            b::artifact_id_text("b", "program", p1),
        "different names with equal payloads are different artifacts by id");
  check(b::content_hash_of("program", p1) == b::content_hash_of("program", p1),
        "equal payloads share a content hash (content identity is intentional)");

  const std::string text = fixture_bundle_text();
  const b::ImportResult ir = b::import_bundle(text);
  if (!ir.ok) {
    check(false, "collision fixture imports");
    return;
  }
  const b::ArtifactRecord *source = ir.bundle.artifact("source");
  const b::ArtifactRecord *final = ir.bundle.artifact("final");
  check(source && final && source->content_hash == final->content_hash,
        "two artifacts with equal payloads share a content hash inside a bundle");
  check(source && final && source->id != final->id,
        "the same two artifacts have different artifact ids");
  const b::ArtifactRecord *target = ir.bundle.artifact("target");
  check(target && target->content_hash != source->content_hash,
        "unequal payloads have unequal content hashes");

  // A duplicate id (a cloned artifact entry) is refused, not merged.
  const std::string clone = reserialise(text, [](json::J &j) {
    json::J *arts = field(j, "artifacts");
    json::J copy = arts->arr.front();
    json::J *name = field(copy, "name");
    name->s = "clone";
    arts->arr.push_back(copy);
  });
  check_code(b::import_bundle(clone), "bundle.duplicate-artifact-id",
             "a duplicate artifact id is refused");

  // A changed payload without a recomputed id is refused: unequal payloads may
  // never keep an identity.
  const std::string tampered = reserialise(text, [](json::J &j) {
    json::J *arts = field(j, "artifacts");
    for (auto &a : arts->arr) {
      json::J *name = field(a, "name");
      if (name && name->s == "target") {
        json::J *payload = field(a, "payload");
        payload->s = "{\"semantics\":\"(add x 9)\"}";
      }
    }
  });
  check_code(b::import_bundle(tampered), "bundle.id-mismatch",
             "an unequal payload under a reused id is refused");
}

// ---------------------------------------------------------------------------
// E. malformed bundles
// ---------------------------------------------------------------------------
static void test_malformed() {
  std::cout << "== E. malformed bundles ==\n";
  const std::string text = fixture_bundle_text();

  check_code(b::import_bundle(""), "bundle.empty", "an empty bundle is refused");
  check_code(b::import_bundle("[]"), "bundle.not-object",
             "a non-object top level is refused");
  check_code(b::import_bundle(text.substr(0, text.size() / 2)),
             "bundle.malformed-json", "a truncated bundle is refused");
  check_code(b::import_bundle(" " + text), "bundle.not-canonical",
             "leading whitespace is not canonical");

  std::string version = text;
  check(replace_once(version, "\"version\":1", "\"version\":2"),
        "the version field is addressable");
  check_code(b::import_bundle(version), "bundle.unsupported-version",
             "an unsupported bundle version is refused");

  std::string number = text;
  check(replace_once(number, "\"version\":1", "\"version\":01"),
        "the version integer is addressable");
  check_code(b::import_bundle(number), "bundle.not-canonical",
             "a non-canonical number is refused");

  std::string proto = text;
  proto.replace(proto.find("dynamo.certificate-bundle/v1"), 28,
                "dynamo.certificate-bundle/v9");
  check_code(b::import_bundle(proto), "bundle.unknown-protocol",
             "an unknown protocol is refused");

  std::string outcome = text;
  check(replace_once(outcome, "\"outcome\":\"sampled\"", "\"outcome\":\"probably\""),
        "an outcome spelling is addressable");
  check_code(b::import_bundle(outcome), "bundle.unknown-outcome",
             "an unknown outcome spelling is refused");

  check_code(b::import_bundle(reserialise(text, [](json::J &j) { erase(j, "producer"); })),
             "bundle.missing-producer", "a bundle without a producer is refused");

  // A dangling dependency: `certificate` now claims to derive from `ghost`.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               json::J *arts = field(j, "artifacts");
               json::J *deps = field(arts->arr.front(), "derived_from");
               field(deps->arr.front(), "name")->s = "ghost";
             })),
             "bundle.dangling-input", "a dangling dependency is refused");

  // A duplicate JSON key cannot hide behind canonicalisation.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               j.obj.emplace_back("version", json::J::I(1));
             })),
             "bundle.duplicate-key", "a duplicate object key is refused");

  // The summary must describe the artifacts it counts.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               field(*field(j, "summary"), "proved")->i = 99;
             })),
             "bundle.summary-mismatch", "an inconsistent summary is refused");

  // A bundle that claims proof authorization for a sampled artifact.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               json::J *arts = field(j, "artifacts");
               for (auto &a : arts->arr)
                 if (field(a, "name")->s == "target") {
                   field(a, "outcome")->s = "sampled";
                   field(a, "authorized")->b = true;
                 }
               json::J *stages = field(j, "stages");
               for (auto &st : stages->arr)
                 if (field(st, "id")->s == "rewrite") field(st, "outcome")->s = "sampled";
               json::J *sum = field(j, "summary");
               field(*sum, "proved")->i = 1;
               field(*sum, "sampled")->i = 5;
             })),
             "bundle.unauthorized-claim",
             "authorization under a non-proving outcome is refused");

  // A recorded order that schedules a consumer before its producer.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               json::J *order = field(j, "order");
               order->arr.insert(order->arr.begin(), json::J::S("rewrite2"));
             })),
             "bundle.stage-graph",
             "a non-topological recorded order is refused");

  // A `trusted` claim with no recorded trust decision.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               json::J *arts = field(j, "artifacts");
               for (auto &a : arts->arr)
                 if (field(a, "name")->s == "target") field(a, "outcome")->s = "trusted";
               json::J *stages = field(j, "stages");
               for (auto &st : stages->arr)
                 if (field(st, "id")->s == "rewrite") field(st, "outcome")->s = "trusted";
               json::J *sum = field(j, "summary");
               field(*sum, "proved")->i = 1;
               field(*sum, "trusted")->i = 1;
             })),
             "bundle.untrusted-claim",
             "a trusted claim without a recorded decision is refused");

  // An artifact that claims a different outcome than its stage.
  check_code(b::import_bundle(reserialise(text, [](json::J &j) {
               json::J *arts = field(j, "artifacts");
               for (auto &a : arts->arr)
                 if (field(a, "name")->s == "target") {
                   field(a, "outcome")->s = "trusted";
                   field(a, "authorized")->b = true;
                 }
               json::J *sum = field(j, "summary");
               field(*sum, "proved")->i = 1;
               field(*sum, "trusted")->i = 1;
             })),
             "bundle.outcome-mismatch",
             "an artifact whose outcome disagrees with its stage is refused");

  // A truncated certificate payload: the stage's witness no longer parses.
  const b::ImportResult good = b::import_bundle(text);
  check(good.ok, "the fixture bundle is valid before certificate truncation");
  if (good.ok) {
    b::Bundle cut = good.bundle;
    for (auto &a : cut.artifacts)
      if (a.name == "certificate") a.payload = a.payload.substr(0, 40);
    const b::ReplayReport rr = b::replay_bundle(cut);
    check(!rr.fully_proved && rr.proved_obligations == 0,
          "a truncated certificate cannot be replayed as a proof [stage=" +
              (rr.stages.empty() ? std::string("<none>")
                                 : rr.stages.back().offline == b::Outcome::Malformed
                                       ? std::string("malformed")
                                       : std::string(b::to_string(rr.stages.back().offline))) +
              "]");
  }
}

// ---------------------------------------------------------------------------
// F. outcome mapping
// ---------------------------------------------------------------------------
static void test_outcome_mapping() {
  std::cout << "== F. the seven outcomes and their mapping ==\n";
  const std::array<std::string, 7> spelling = {
      "proved", "trusted", "sampled", "disproved",
      "unsupported", "budget-exhausted", "malformed"};
  bool spellings_ok = true, round_trip_ok = true;
  for (std::size_t i = 0; i < b::kAllOutcomes.size(); ++i) {
    const b::Outcome o = b::kAllOutcomes[i];
    spellings_ok = spellings_ok && b::to_string(o) == spelling[i];
    const auto back = b::outcome_from_string(spelling[i]);
    round_trip_ok = round_trip_ok && back && *back == o;
  }
  check(spellings_ok, "every outcome has its documented lowercase-hyphen spelling");
  check(round_trip_ok, "to_string/from_string round-trip for all seven");
  check(!b::outcome_from_string("unknown") && !b::outcome_from_string("Proved"),
        "no other spelling is accepted (the wire form is exact)");

  check(b::may_authorize(b::Outcome::Proved), "proved authorizes");
  check(!b::may_authorize(b::Outcome::Trusted) &&
            b::needs_trust_record(b::Outcome::Trusted),
        "trusted alone never authorizes; it needs a recorded decision");
  check(!b::may_authorize(b::Outcome::Sampled) &&
            !b::may_authorize(b::Outcome::Disproved) &&
            !b::may_authorize(b::Outcome::Unsupported) &&
            !b::may_authorize(b::Outcome::BudgetExhausted) &&
            !b::may_authorize(b::Outcome::Malformed),
        "no other outcome authorizes");

  // One case per enum value, per input enumeration. No `default:` hides a new
  // enumerator: these switches are the totality witness.
  check(b::from_discharge(b::Discharge::Discharged) == b::Outcome::Proved &&
            b::from_discharge(b::Discharge::Refuted) == b::Outcome::Disproved &&
            b::from_discharge(b::Discharge::MissingSolver) == b::Outcome::Unsupported &&
            b::from_discharge(b::Discharge::Timeout) == b::Outcome::BudgetExhausted &&
            b::from_discharge(b::Discharge::SampledCheck) == b::Outcome::Sampled &&
            b::from_discharge(b::Discharge::TrustedHook) == b::Outcome::Trusted &&
            b::from_discharge(b::Discharge::TruncatedCertificate) ==
                b::Outcome::Malformed,
        "timeout->budget-exhausted, missing solver->unsupported, "
        "sampled->sampled, trusted hook->trusted, truncated->malformed");

  const std::array<sem::Verdict, 7> verdicts = {
      sem::Verdict::Proved, sem::Verdict::Disproved, sem::Verdict::Unknown,
      sem::Verdict::Certified, sem::Verdict::Conditional,
      sem::Verdict::TrustedAssumption, sem::Verdict::Error};
  bool verdicts_ok = true;
  for (auto v : verdicts) {
    const b::Outcome o = b::from_verdict(v);
    verdicts_ok = verdicts_ok && b::outcome_from_string(b::to_string(o));
  }
  check(verdicts_ok, "every Verdict maps into the seven classes");
  check(b::from_verdict(sem::Verdict::Proved) == b::Outcome::Proved &&
            b::from_verdict(sem::Verdict::Certified) == b::Outcome::Proved &&
            b::from_verdict(sem::Verdict::Unknown) == b::Outcome::Unsupported &&
            b::from_verdict(sem::Verdict::Error) == b::Outcome::Malformed &&
            b::from_verdict(sem::Verdict::TrustedAssumption) == b::Outcome::Trusted,
        "Verdict mapping is the documented one");

  const std::array<sem::cert::ReplayStatus, 4> cert_status = {
      sem::cert::ReplayStatus::Proved, sem::cert::ReplayStatus::Disproved,
      sem::cert::ReplayStatus::Unknown, sem::cert::ReplayStatus::Error};
  bool cert_ok = true;
  for (auto s : cert_status)
    cert_ok = cert_ok && b::outcome_from_string(b::to_string(b::from_replay(s))).has_value();
  check(cert_ok, "every certificate ReplayStatus maps into the seven classes");
  check(b::from_replay(sem::cert::ReplayStatus::Proved) == b::Outcome::Proved &&
            b::from_replay(sem::cert::ReplayStatus::Unknown) ==
                b::Outcome::Unsupported &&
            b::from_replay(sem::cert::ReplayStatus::Error) == b::Outcome::Malformed,
        "a certificate 'unknown' without a reason is unsupported, never proved");

  const std::array<strict::ReplayStatus, 4> strict_status = {
      strict::ReplayStatus::Verified, strict::ReplayStatus::Rejected,
      strict::ReplayStatus::Unsupported, strict::ReplayStatus::Unknown};
  bool strict_ok = true;
  for (auto s : strict_status)
    if (s != strict::ReplayStatus::Rejected)
      strict_ok = strict_ok && b::from_strict_replay(s) != b::Outcome::Malformed;
  check(strict_ok, "every strict ReplayStatus maps");
  check(b::from_strict_replay(strict::ReplayStatus::Verified) == b::Outcome::Proved &&
            b::from_strict_replay(strict::ReplayStatus::Rejected) ==
                b::Outcome::Malformed &&
            b::from_strict_replay(strict::ReplayStatus::Unsupported) ==
                b::Outcome::Unsupported &&
            b::from_strict_replay(strict::ReplayStatus::Unknown) ==
                b::Outcome::BudgetExhausted,
        "strict replay mapping is the documented one");
  auto refusal = strict::detail::replay_outcome(strict::ReplayStatus::Rejected,
                                                "witness changed", "mismatch");
  check(b::from_strict_result(refusal) == b::Outcome::Malformed,
        "a mismatched witness is a malformed claim, never a disproof");
  refusal.code = "counterexample";
  check(b::from_strict_result(refusal) == b::Outcome::Disproved,
        "a concretely refuted obligation is disproved");

  const std::array<dynamo::payload_verification::Verdict, 3> native = {
      dynamo::payload_verification::Verdict::proved,
      dynamo::payload_verification::Verdict::disproved,
      dynamo::payload_verification::Verdict::unknown};
  bool native_ok = true;
  for (auto v : native) native_ok = native_ok && b::from_payload_verdict(v) != b::Outcome::Malformed;
  check(native_ok, "every native payload verdict maps");
  check(b::from_payload_verdict(dynamo::payload_verification::Verdict::unknown) ==
            b::Outcome::Unsupported,
        "an undecided native body is unsupported, never proved");

  const std::array<sem::AnalysisStatus, 4> analysis = {
      sem::AnalysisStatus::Complete, sem::AnalysisStatus::Partial,
      sem::AnalysisStatus::Unknown, sem::AnalysisStatus::Error};
  bool analysis_ok = true;
  for (auto s : analysis) analysis_ok = analysis_ok && b::from_analysis(s) != b::Outcome::Proved;
  check(analysis_ok, "no analysis status maps to proved");
  check(b::from_analysis(sem::AnalysisStatus::Complete) == b::Outcome::Sampled &&
            b::from_analysis(sem::AnalysisStatus::Partial) ==
                b::Outcome::BudgetExhausted,
        "a completed analysis is sampled; a partial one is budget-exhausted");

  const std::array<sem::Truth, 3> truth = {sem::Truth::Satisfied,
                                            sem::Truth::Violated,
                                            sem::Truth::Unknown};
  bool truth_ok = true;
  for (auto t : truth) truth_ok = truth_ok && b::from_truth(t) != b::Outcome::Proved;
  check(truth_ok, "no truth value maps to proved");

  const std::array<sem::SynthesisStatus, 4> synth = {
      sem::SynthesisStatus::Found, sem::SynthesisStatus::Exhausted,
      sem::SynthesisStatus::Unknown, sem::SynthesisStatus::Error};
  bool synth_ok = true;
  for (auto s : synth) synth_ok = synth_ok && b::from_synthesis(s) != b::Outcome::Proved;
  check(synth_ok, "a synthesised candidate is never proved on discovery");
}

// ---------------------------------------------------------------------------
// G. interrupted write
// ---------------------------------------------------------------------------
static void test_interrupted_write() {
  std::cout << "== G. interrupted write ==\n";
  const std::string text = fixture_bundle_text();
  const std::filesystem::path dir = std::filesystem::temp_directory_path();
  const std::filesystem::path final = dir / "dynamo_w08_bundle.json";
  const std::filesystem::path temp = dir / "dynamo_w08_bundle.json.tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
      check(false, "the temp file can be written");
      return;
    }
  }
  std::error_code ec;
  std::filesystem::rename(temp, final, ec);
  check(!ec, "a bundle is published by renaming a complete temp file");
  std::ifstream in(final, std::ios::binary);
  const std::string published((std::istreambuf_iterator<char>(in)), {});
  in.close();
  check(b::import_bundle(published).ok, "the published bundle verifies");
  check(published == text, "the published bytes are the exported bytes");

  // A writer that dies midway leaves a short file; it must be refused.
  {
    std::ofstream out(final, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size() / 3));
  }
  std::ifstream cut(final, std::ios::binary);
  const std::string partial((std::istreambuf_iterator<char>(cut)), {});
  cut.close();
  check_code(b::import_bundle(partial), "bundle.malformed-json",
             "a half-written bundle is never observed as valid");
  std::filesystem::remove(final, ec);
}

int main() {
  test_exact_binding();
  test_scalar_lowering();
  test_round_trip();
  test_offline_replay();
  test_invalidation();
  test_collisions();
  test_malformed();
  test_outcome_mapping();
  test_interrupted_write();
  std::cout << "PASS=" << g_checks << " FAIL=" << g_failures << "\n";
  return g_failures ? 1 : 0;
}
