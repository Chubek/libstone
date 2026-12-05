#include <dynamo/abstract_analysis.hpp>
#include <dynamo/bundle.hpp>
#include <dynamo/canonical_bridge.hpp>
#include <dynamo/embed.h>
#include <dynamo/ir_gen.hpp>
#include <dynamo/program_lowering.hpp>
#include <dynamo/rewrite_engine.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>

namespace sem = dynamo::sem;
namespace pl = sem::proglower;
namespace strict = sem::a10::strict;
namespace bundle = sem::a10::bundle;
namespace fs = std::filesystem;

using Artifact = std::unique_ptr<dynamo_artifact_v2, decltype(&dynamo_artifact_destroy_v2)>;
using Model = std::unique_ptr<dynamo_model_v2, decltype(&dynamo_model_destroy_v2)>;

static void check(bool passed, const char *description) {
    if (!passed) throw std::runtime_error(description);
    std::cout << "PASS " << description << '\n';
}

static std::string read(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    return {std::istreambuf_iterator<char>(in), {}};
}

static void write(const fs::path &path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << text;
}

static Model load(std::string_view text) {
    char error[256];
    dynamo_model_v2 *model = nullptr;
    if (dynamo_model_load_v2(text.data(), text.size(), &model, error, sizeof(error)) != DYNAMO_OK_V2)
        throw std::runtime_error(error);
    return {model, dynamo_model_destroy_v2};
}

static std::string_view bytes(const Artifact &artifact) {
    const char *data = nullptr;
    size_t size = 0;
    if (dynamo_artifact_data_v2(artifact.get(), &data, &size) != DYNAMO_OK_V2)
        throw std::runtime_error("artifact has no bytes");
    return {data, size};
}

static Artifact get_artifact(const Model &model, uint32_t kind) {
    char error[256];
    dynamo_artifact_v2 *artifact = nullptr;
    if (dynamo_model_artifact_v2(model.get(), kind, &artifact, error, sizeof(error)) != DYNAMO_OK_V2)
        throw std::runtime_error(error);
    return {artifact, dynamo_artifact_destroy_v2};
}

static std::string bundle_for(const sem::SemExpr &before, const sem::SemExpr &after) {
    const std::string schedule = R"({
      "protocol":"dynamo.pipeline-strict/v1","version":"1.0.0","name":"skein-replay",
      "stages":[
        {"id":"source","facet":"ingest","needs":[],"produces":["original"],
         "input_types":{},"output_types":{"original":"program"}},
        {"id":"witness","facet":"proof","needs":["original"],"produces":["certificate"],
         "input_types":{"original":"program"},"output_types":{"certificate":"certificate"}},
        {"id":"authorize","facet":"rewrite","needs":["original","certificate"],"produces":["rewritten"],
         "input_types":{"original":"program","certificate":"certificate"},"output_types":{"rewritten":"program"},
         "certificate":"certificate","obligation":"braid-zero"}
      ],
      "obligations":[{"id":"braid-zero","kind":"equivalence","source":"original",
                      "target":"rewritten","width":8,"variables":["a","b"]}]
    })";
    strict::ReplayCertificate certificate;
    certificate.obligation = "braid-zero";
    certificate.kind = "equivalence";
    certificate.domain = {8, {"a", "b"}};
    certificate.lhs = sem::expr_to_sexp(before);
    certificate.rhs = sem::expr_to_sexp(after);
    certificate.source_hash = strict::semantics_hash(certificate.lhs);
    certificate.target_hash = strict::semantics_hash(certificate.rhs);
    certificate.rules = {"docs/17-bitvector-semantics"};
    auto payload = [](std::string_view term) {
        auto json = sem::json::J::O();
        json.obj.emplace_back("semantics", sem::json::J::S(std::string(term)));
        return sem::json::write(json);
    };
    auto run = strict::execute_strict_text(schedule,
        [&](const strict::StrictStage &stage, const auto &) {
            sem::Artifact out;
            out.id = stage.produces.at(0);
            out.type = stage.id == "witness" ? "certificate" : "program";
            out.payload_json = stage.id == "witness" ? certificate.to_json()
                : payload(stage.id == "source" ? certificate.lhs : certificate.rhs);
            return strict::StrictOutputs{{{out.id, out}}};
        },
        [](const strict::StrictStage &stage, const auto &artifacts) {
            strict::StrictAcks ack;
            for (const auto &name : stage.needs) ack.emplace_back(name, artifacts.at(name).provenance);
            return ack;
        });
    bundle::ExportOptions options;
    options.pipeline = "skein-replay";
    options.producer_name = "skein-acceptance";
    options.producer_version = "1";
    options.inputs.push_back({"schedule.json", "pipeline-document", schedule});
    const auto exported = bundle::try_export_bundle(run, options);
    if (!exported.ok) throw std::runtime_error(exported.refusal.detail);
    return exported.text;
}

static void exercise_replay(const sem::SemExpr &before, const sem::SemExpr &after) {
    auto bundle = bundle_for(before, after);
    dynamo_artifact_v2 *raw = nullptr;
    const auto status = dynamo_bundle_replay_v2(bundle.data(), bundle.size(), &raw, nullptr, 0);
    Artifact report(raw, dynamo_artifact_destroy_v2);
    check(status == DYNAMO_OK_V2 &&
          bytes(report).find("\"fully_proved\":true") != std::string_view::npos &&
          bytes(report).find("\"proved_obligations\":1") != std::string_view::npos,
          "C ABI bundle replay proves one obligation over all 65,536 inputs");
    const auto term = bundle.find("Mul 8");
    if (term == std::string::npos) throw std::runtime_error("missing bundled semantics");
    std::string tampered = bundle;
    tampered.replace(term, 3, "Sub");
    raw = nullptr;
    const auto stale = dynamo_bundle_replay_v2(tampered.data(), tampered.size(), &raw, nullptr, 0);
    Artifact stale_report(raw, dynamo_artifact_destroy_v2);
    check(stale == DYNAMO_REPLAY_REFUSED_V2 &&
          bytes(stale_report).find("\"ok\":false") != std::string_view::npos,
          "C ABI replay refuses a changed term with stale bundle hashes");
    bundle.erase(0, 1);
    raw = nullptr;
    const auto refused = dynamo_bundle_replay_v2(bundle.data(), bundle.size(), &raw, nullptr, 0);
    Artifact diagnostic(raw, dynamo_artifact_destroy_v2);
    check(refused == DYNAMO_REPLAY_REFUSED_V2 &&
          bytes(diagnostic).find("bundle.malformed-json") != std::string_view::npos,
          "C ABI malformed bundle returns refusal diagnostic");
}

static void emit_consumer(const sem::SemanticModel &model, const fs::path &directory) {
    fs::create_directories(directory);
    auto embedded = load(model.to_json());
    auto header = get_artifact(embedded, DYNAMO_ARTIFACT_C11_V2);
    embedded.reset();
    write(directory / "skein-generated.h", bytes(header));
    const auto prefix = "dyn_a03_skein_" + sem::a03::hex_of(model.canonical_hash()).substr(0, 8) + "_";
    std::string aliases;
    for (const std::string name : {"program", "inst", "op_desc", "program_create", "program_destroy",
                                  "verify", "verify_types", "execute", "serialize", "deserialize", "visit"})
        aliases += "#define " + name + " " + prefix + name + "\n";
    aliases += "#define word " + prefix + "type_int_8_2\n";
    aliases += "#define word_input " + prefix + "type_int_8_2_input\n";
    aliases += "#define boolean " + prefix + "type_bool_1\n";
    aliases += "#define boolean_input " + prefix + "type_bool_1_input\n";
    aliases += "#define build_braid " + prefix + "build_braid_0\n";
    aliases += "#define build_strand " + prefix + "build_strand_1\n";
    write(directory / "skein-aliases.h", aliases);
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    try {
        const fs::path fixtures(argv[1]);
        const auto json = read(fixtures / "skein.sem.json");
        const auto model = sem::SemanticModel::from_json(json);
        const auto profile = sem::bridge::from_ccamr_declaration(read(fixtures / "skein.sexp"));
        check(profile.ok() && profile.model.to_json() == model.to_json(),
              "CCAMR declaration and JSON frontends give one canonical dialect");
        auto embedded = load(json);
        check(dynamo_embed_abi_version_v1() == 1 && dynamo_embed_abi_version_v2() == 2,
              "embedding ABI v1 and v2 are available together");
        check(bytes(get_artifact(embedded, DYNAMO_ARTIFACT_MODEL_JSON_V2)) == model.to_json() &&
              bytes(get_artifact(embedded, DYNAMO_ARTIFACT_REFERENCE_V2)).find("braid") != std::string_view::npos,
              "embedding retrieves canonical model and generated reference");
        const uint64_t args[] = {270, 20};
        uint64_t result = 0;
        check(dynamo_model_execute_v2(embedded.get(), "braid", args, 2, 32, &result, nullptr, 0) ==
              DYNAMO_OK_V2 && result == 24, "embedding executes composed operation with overflow");
        check(dynamo_model_execute_v2(embedded.get(), "braid", args, 2, 1, &result, nullptr, 0) ==
              DYNAMO_BUDGET_EXHAUSTED_V2 && result == 24, "step refusal leaves output untouched");
        std::string extra = json;
        extra.insert(extra.find('{') + 1, "\"typo\":true,");
        dynamo_model_v2 *bad_model = nullptr;
        check(dynamo_model_load_v2(extra.data(), extra.size(), &bad_model, nullptr, 0) ==
              DYNAMO_INVALID_SOURCE_V2 && !bad_model, "embedding refuses lossy model fields");
        const std::string deep(100, '[');
        check(dynamo_model_load_v2(deep.data(), deep.size(), &bad_model, nullptr, 0) ==
              DYNAMO_BUDGET_EXHAUSTED_V2 && !bad_model, "embedding refuses raw nesting before recursive parsing");
        const auto invalid = sem::json::parse(read(fixtures / "invalid.program.json"));
        check(sem::a03::verify_structure(model, invalid) && !sem::a03::type_check(model, invalid).ok(),
              "independent invalid program has valid structure and is rejected for type mismatch");

        const auto &before = model.find("braid")->semantics;
        const auto facts = sem::a04::analyze(model, "braid", {{"a", {14, 8}}, {"b", {20, 8}}},
                                             sem::a04::LatticeKind::Constant, {});
        check(facts.status == sem::AnalysisStatus::Complete &&
              std::any_of(facts.facts.begin(), facts.facts.end(), [](const auto &f) {
                  return f.second.find("24") != std::string::npos;
              }), "constant analysis derives the wrapped result");
        sem::a05::RewriteRule rule{"braid-zero", before, before.args[0], ""};
        const auto rewrite = sem::a05::apply(model, before, rule, {});
        check(rewrite.status == sem::RewriteStatus::Applied, "canonical rewrite removes add-zero");
        exercise_replay(before, rewrite.after);

        sem::SemanticModel linear("skein-linear");
        auto product = *model.find("braid");
        product.name = "product";
        product.representation = "linear";
        product.semantics = rewrite.after;
        linear.add_operation(product);
        pl::Program graph;
        graph.ir = model.name();
        graph.representation = "graph";
        graph.parameters = {{"a", sem::t_int(8)}, {"b", sem::t_int(8)}};
        graph.instructions = {pl::app("braid", {pl::value_operand("a"), pl::value_operand("b")},
                                      "r", sem::t_int(8))};
        graph.returns = {"r"};
        const pl::ProgramLoweringContract contract{model.name(), linear.name(),
                                                   {{"braid", "product", "equivalence"}}};
        const auto lower = pl::lower_graph_to_linear(graph, model, linear, contract, {});
        check(lower.ok && sem::is_proof_grade(lower.verdict) &&
              lower.program.instructions.at(0).op == "product",
              "whole-program graph-to-linear lowering certifies the composed operation");

        for (const std::string rep : {"linear", "tree", "graph", "stack", "register", "wave", "custom"}) {
            sem::SemanticModel tagged(model.name());
            for (auto op : model.operations()) {
                op.representation = rep;
                tagged.add_operation(std::move(op));
            }
            emit_consumer(tagged, fs::path(argv[2]) / rep);
        }
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
