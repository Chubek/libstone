#include <dynamo/facet.hpp>

#include <json/json.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;

dynamo::Source read(const fs::path &path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

void check(bool condition, const std::string &message)
{
    if (!condition)
        throw std::runtime_error(message);
}

const dynamo::AnalysisResult *analysis(const dynamo::FacetResult &result)
{
    const auto *value = std::get_if<dynamo::AnalysisResult>(&result);
    check(value != nullptr, "analysis facet did not return an AnalysisResult");
    return value;
}

std::optional<std::string> fact_kind(const Json::Value &facts, std::string_view name)
{
    for (const auto &fact : facts) {
        if (fact["value"].asString() == name)
            return fact["kind"].asString();
    }
    return std::nullopt;
}

std::optional<std::int64_t> fact_constant(const Json::Value &facts, std::string_view name)
{
    for (const auto &fact : facts) {
        if (fact["value"].asString() == name && fact.isMember("constant"))
            return fact["constant"].asInt64();
    }
    return std::nullopt;
}

dynamo::Project project(const fs::path &example)
{
    const auto facets = example / "facets";
    return {
        "threeaddr", "linear", read(facets / "ir.threeaddr.lua"),
        {{"analysis", read(facets / "analysis.threeaddr.lua")},
         {"rewrite", read(facets / "rewrite.threeaddr.lua")},
         {"proof", {"proof.lua", R"lua(
            return { facet = "proof", name = "equality", ir = "threeaddr", form = "linear",
                     obligation = "equivalence", script = "contracts/proof.smt2",
                     on_timeout = "unknown" }
         )lua"}},
         {"synthesis", {"synthesis.lua", R"lua(
            return { facet = "synthesis", name = "bounded", ir = "threeaddr", form = "linear",
                     algorithm = "CEGIS", grammar = "contracts/grammar.json",
                     bounds = { max_instructions = 4 } }
         )lua"}}}};
}

void test_linear_constant_propagation(const fs::path &example)
{
    const auto model = dynamo::build(project(example));
    const auto *facet = model.find_facet("analysis", "analysis.threeaddr");
    check(facet != nullptr, "missing analysis facet");

    const std::string contract_json = read(example / "contracts" / "constants.json").text;
    const dynamo::FacetResult facet_result = dynamo::run_facet({model, *facet, contract_json});
    const auto *result = analysis(facet_result);

    check(result->status == "complete", "expected status 'complete', got '" + result->status + "'");
    check(result->engine.find("wetstone") != std::string::npos &&
              result->engine.find("sccp") != std::string::npos,
          "engine did not name Wetstone SCCP: " + result->engine);

    Json::CharReaderBuilder reader;
    Json::Value doc;
    std::string error;
    std::istringstream stream(result->facts_json);
    check(Json::parseFromStream(reader, stream, &doc, &error), "facts JSON did not parse: " + error);
    check(doc["ir"].asString() == "threeaddr" && doc["facet"].asString() == "analysis",
          "facts document lost ir/facet identity");
    check(fact_kind(doc["facts"], "r0") == std::optional<std::string>("constant") &&
              fact_constant(doc["facts"], "r0") == std::optional<std::int64_t>(2),
          "r0 was not propagated to constant 2");
    check(fact_kind(doc["facts"], "r1") == std::optional<std::string>("constant") &&
              fact_constant(doc["facts"], "r1") == std::optional<std::int64_t>(40),
          "r1 was not propagated to constant 40");
    check(fact_kind(doc["facts"], "r2") == std::optional<std::string>("top"),
          "r2 was not reported as top");
    check(fact_kind(doc["facts"], "r3") == std::optional<std::string>("bottom"),
          "r3 was not reported as bottom");
}

void test_missing_contract(const fs::path &example)
{
    const auto model = dynamo::build(project(example));
    const auto *facet = model.find_facet("analysis", "analysis.threeaddr");
    bool threw = false;
    try {
        dynamo::run_facet({model, *facet, ""});
    } catch (const std::runtime_error &) {
        threw = true;
    }
    check(threw, "empty contract did not raise an environment error");
}

void test_unsupported_operation()
{
    const dynamo::Project input{
        "weird", "linear",
        {"weird.lua", R"lua(
            return { name = "weird", kind = "linear", operations = {
                { name = "const", operands = { "dst", "imm" }, result = "W" },
                { name = "frob",  operands = { "a", "b" },    result = "W" },
            }}
        )lua"},
        {{"analysis", {"analysis.weird.lua", R"lua(
            return { facet = "analysis", name = "a", ir = "weird", form = "linear",
                     domain = "constant", direction = "forward", solver = "sparse-worklist",
                     transfer = function(op, env) return {} end }
        )lua"}}}};
    const auto model = dynamo::build(input);
    const auto *facet = model.find_facet("analysis", "a");
    check(facet != nullptr, "missing custom analysis facet");

    const std::string contract = R"json({"ir":"weird","facet":"analysis","provenance":"authored",
        "facts":[{"value":"r0","kind":"constant","constant":2}]})json";
    const dynamo::FacetResult facet_result = dynamo::run_facet({model, *facet, contract});
    const auto *result = analysis(facet_result);
    check(result->status == "unknown",
          "unsupported operation did not yield 'unknown', got '" + result->status + "'");
    check(result->facts_json.find("\"facts\"") != std::string::npos &&
              result->facts_json.find("constant") == std::string::npos,
          "unsupported input must not fabricate facts");
}

} // namespace

int main(int argc, char **argv)
{
    try {
        check(argc == 2, "expected path to 01-linear-3ac");
        const fs::path example = argv[1];
        test_linear_constant_propagation(example);
        test_missing_contract(example);
        test_unsupported_operation();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
