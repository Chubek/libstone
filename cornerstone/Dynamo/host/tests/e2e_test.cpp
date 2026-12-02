// Exercise all four adapters and reference documentation on one authored IR.
// The proof covers the add-zero rule used by the rewrite fixture. Analysis
// and synthesis use separate inputs; this is not a dataflow pipeline.
#include <dynamo/documentation.hpp>
#include <dynamo/facet.hpp>

#include <json/json.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;

void check(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

dynamo::Source read_file(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    check(input.is_open(), "cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

Json::Value parse_json(const std::string &text, const std::string &label) {
    Json::CharReaderBuilder reader;
    Json::CharReaderBuilder::strictMode(&reader.settings_);
    Json::Value value;
    std::string errors;
    std::istringstream input(text);
    if (!Json::parseFromStream(reader, input, &value, &errors))
        throw std::runtime_error(label + ": " + errors);
    return value;
}

const dynamo::FacetDescriptor &facet(const dynamo::Model &model, std::string_view kind) {
    const auto name = std::string(kind) + ".threeaddr";
    const auto *descriptor = model.find_facet(kind, name);
    check(descriptor != nullptr, "missing facet " + name);
    return *descriptor;
}

std::string field(const dynamo::FacetDescriptor &descriptor, std::string_view key) {
    for (const auto &entry : descriptor.payload) {
        if (entry.name && *entry.name == key) {
            if (const auto *value = std::get_if<std::string>(&entry.value))
                return *value;
            break;
        }
    }
    throw std::runtime_error(descriptor.name + ": missing string field " + std::string(key));
}

template <class Result>
Result run(const dynamo::Model &model, const dynamo::FacetDescriptor &descriptor,
           const dynamo::Source &contract) {
    auto outcome = dynamo::run_facet({model, descriptor, contract.text});
    const auto *result = std::get_if<Result>(&outcome);
    check(result != nullptr, descriptor.name + ": wrong result variant");
    return *result;
}

void test_example(const fs::path &example) {
    const auto facets = example / "facets";
    const auto contracts = example / "contracts";
    const auto model = dynamo::build({
        "threeaddr", "linear", read_file(facets / "ir.threeaddr.lua"),
        {{"analysis", read_file(facets / "analysis.threeaddr.lua")},
         {"rewrite", read_file(facets / "rewrite.threeaddr.lua")},
         {"proof", read_file(facets / "proof.threeaddr.lua")},
         {"synthesis", read_file(facets / "synthesis.threeaddr.lua")}},
    });
    check(model.name() == "threeaddr" && model.kind() == "linear" &&
              model.operation_count() == 4 && model.facets().size() == 4,
          "unexpected threeaddr model");

    const auto constants = read_file(contracts / "constants.json");
    const auto analysis = run<dynamo::AnalysisResult>(model, facet(model, "analysis"), constants);
    check(analysis.status == "complete" && analysis.engine.find("wetstone::df::sccp") != std::string::npos,
          "expected complete Wetstone SCCP, got " + analysis.status + " (" + analysis.engine + ")");
    const auto facts = parse_json(analysis.facts_json, "analysis facts");
    const auto expected_facts = parse_json(R"json([
        {"value":"r0", "kind":"constant", "constant":2},
        {"value":"r1", "kind":"constant", "constant":40},
        {"value":"r2", "kind":"top"},
        {"value":"r3", "kind":"bottom"}
    ])json", "expected SCCP facts");
    check(facts["ir"] == "threeaddr" && facts["facet"] == "analysis" && facts["facts"] == expected_facts,
          "unexpected SCCP facts: " + analysis.facts_json);

    const auto program = read_file(contracts / "rewrites.json");
    const auto rewrite = run<dynamo::RewriteResult>(model, facet(model, "rewrite"), program);
    check(rewrite.status == "applied" && rewrite.changed &&
              rewrite.engine.starts_with("blackstone ") && rewrite.engine.ends_with("kernels=[add_zero]"),
          "expected Blackstone to apply only add_zero, got " + rewrite.status + " (" + rewrite.engine + ")");
    const auto before = parse_json(program.text, program.path)["program"];
    const auto after = parse_json(rewrite.output_json, "rewritten program");
    check(before.isArray() && before.size() == 3 && before[1]["op"] == "add" &&
              before[1]["operands"].isArray() && before[1]["operands"].size() == 2 &&
              before[1]["operands"][1]["imm"].isIntegral() && before[1]["operands"][1]["imm"].asInt64() == 0,
          "expected an add with a zero immediate in the rewrite fixture");
    auto expected = before;
    expected[1]["op"] = "copy";
    expected[1]["operands"].resize(1);
    check(after == expected, "expected add(x, 0) to become copy(x): " + rewrite.output_json);

    const auto &proof_facet = facet(model, "proof");
    const auto obligation = read_file(example / field(proof_facet, "script"));
    const auto goal = parse_json(obligation.text, obligation.path);
    check(goal["id"] == field(proof_facet, "obligation") && goal["id"] == "threeaddr.add-zero" &&
              goal["source"] == "add(x, 0)" && goal["candidate"] == "copy(x)",
          "proof obligation does not name the demonstrated add-zero rewrite");
    const auto proof = run<dynamo::ProofResult>(model, proof_facet, obligation);
    check(proof.verdict == "proved" && proof.engine == "headstone/SMTLIB2" &&
              proof.discharge.find("QF_BV") != std::string::npos &&
              parse_json(proof.detail, "proof detail")["reason"] == "negated goal unsatisfiable",
          "expected SMT-LIB2 to prove the add-zero rule, got " + proof.verdict + ": " + proof.detail);

    const auto &synthesis_facet = facet(model, "synthesis");
    const auto grammar = read_file(example / field(synthesis_facet, "grammar"));
    const auto synthesis = run<dynamo::SynthesisResult>(model, synthesis_facet, grammar);
    check(synthesis.verification == "proved" && synthesis.engine == "headstone/SMTLIB2" &&
              synthesis.detail.find("solver returned unsat") != std::string::npos,
          "expected a solver-verified increment candidate, got " + synthesis.verification + ": " + synthesis.detail);
    const auto candidate = parse_json(synthesis.candidate_json, "synthesis candidate");
    check(candidate["program"] == "add(x, 1)" && candidate["expression"] == "(bvadd x (_ bv1 8))" &&
              candidate["instruction_count"] == 1,
          "unexpected synthesized increment: " + synthesis.candidate_json);

    const auto markdown = dynamo::emit_markdown(model);
    check(markdown.starts_with("# IR: `threeaddr`") && markdown.find("`add(dst, a, b)") != std::string::npos,
          "generated Markdown is missing the IR heading or add signature");
    for (const auto &descriptor : model.facets())
        check(markdown.find("`" + descriptor.name + "`") != std::string::npos,
              "generated Markdown is missing " + descriptor.name);
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 01-linear-3ac");
        // Absolute facet source paths let Blackstone find kernels relative to
        // the example's repository even when CTest is run from /tmp.
        test_example(fs::absolute(argv[1]).lexically_normal());
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Dynamo end-to-end: " << error.what() << '\n';
        return 1;
    }
}
