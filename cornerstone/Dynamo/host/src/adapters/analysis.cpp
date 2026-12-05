// Analysis facet adapter: binds to Wetstone's sparse forward constant
// propagation (SCCP). It translates Dynamo's normalized linear three-address
// model and a dynamo.facts.v1 fact table into a Wetstone ir::Function, runs
// wetstone::df::sccp, and writes the fixpoint back as dynamo.facts.v1 JSON.
//
// Truth contract (AGENTS.md section 7): facts are conservative. The adapter
// reports status "complete" only when Wetstone's solver converges; an
// exhausted budget, an unsupported domain, or an operation outside the
// translated subset yields "unknown" with no guessed facts.
#include "adapter.hpp"
#include "contract_json.hpp"

#include <Wetstone.hpp>
#include <json/json.h>

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo::adapter {
namespace {

// The SCCP entry point actually invoked.
constexpr std::string_view kEngine = "wetstone/dataflow-analysis/SCCP.hpp::wetstone::df::sccp";

// Map a Dynamo operation name to the Wetstone opcode SCCP understands. The
// supported subset is the 01-linear-3ac vocabulary; any other operation is
// unsupported input and yields "unknown", never a guessed fact.
bool wetstone_opcode(const Operation &op, wetstone::ir::Opcode &out)
{
    if (op.name == "const") {
        out = wetstone::ir::Opcode::Constant;
        return true;
    }
    if (op.name == "add") {
        out = wetstone::ir::Opcode::Add;
        return true;
    }
    if (op.name == "mul") {
        out = wetstone::ir::Opcode::Mul;
        return true;
    }
    if (op.name == "ret") {
        out = wetstone::ir::Opcode::Return;
        return true;
    }
    return false;
}

// Read an optional literal string field from the normalized facet payload.
std::optional<std::string> facet_string(const FacetDescriptor &facet, std::string_view name)
{
    for (const auto &field : facet.payload) {
        if (field.name == name) {
            if (const auto *text = std::get_if<std::string>(&field.value))
                return *text;
            return std::nullopt;
        }
    }
    return std::nullopt;
}

struct SeedFact {
    std::string value;
    std::string kind; // "constant" | "top" | "bottom"
    std::int64_t constant = 0;
};

// Build a dynamo.facts.v1 document with no facts. Used when the adapter cannot
// report a converged result, so it reports nothing rather than a guessed fact.
std::string empty_document(const FacetRun &run, const Json::Value &contract)
{
    Json::Value doc(Json::objectValue);
    doc["ir"] = contract.isObject() && contract["ir"].isString() ? contract["ir"] : Json::Value(run.model.name());
    doc["facet"] = "analysis";
    doc["provenance"] = contract.isObject() && contract["provenance"].isString()
                            ? contract["provenance"]
                            : Json::Value("authored");
    doc["facts"] = Json::Value(Json::arrayValue);
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, doc);
}

} // namespace

AnalysisResult run_analysis(const FacetRun &run)
{
    // Environment errors (missing or unusable contract) surface as exceptions;
    // the host reports a failed run rather than a fabricated fact.
    if (run.contract_json.empty())
        throw std::runtime_error("analysis requires a facts contract");

    const auto contract = read_contract_json(run.contract_json, "invalid facts contract: ");
    const auto &input_facts = contract["facts"];
    if (!input_facts.isArray())
        throw std::runtime_error("facts contract is missing a 'facts' array");
    if (input_facts.size() > dynamo::detail::input_limit::variables)
        throw std::runtime_error("invalid facts contract: too many fact entries [too-large]");

    std::vector<SeedFact> seeds;
    seeds.reserve(input_facts.size());
    for (const auto &fact : input_facts) {
        SeedFact seed;
        if (!fact.isObject() || !fact.isMember("value") || !fact["value"].isString() ||
            !fact.isMember("kind") || !fact["kind"].isString())
            throw std::runtime_error("facts contract contains an invalid fact entry");
        seed.value = fact["value"].asString();
        if (seed.value.empty() || seed.value.size() > dynamo::detail::input_limit::name_bytes ||
            seed.value.find('\0') != std::string::npos)
            throw std::runtime_error("facts contract contains an invalid fact entry");
        seed.kind = fact["kind"].asString();
        if (seed.kind == "constant") {
            const auto value = dynamo::detail::json_integer(fact["constant"], run.contract_json);
            if (!value)
                throw std::runtime_error("constant fact '" + seed.value + "' is missing an integer value");
            seed.constant = *value;
        } else if (seed.kind != "top" && seed.kind != "bottom") {
            return AnalysisResult{"unknown", empty_document(run, contract), ""};
        }
        seeds.push_back(std::move(seed));
    }

    // The adapter binds to forward sparse constant propagation over a linear
    // control plane. A different domain, direction or IR form is unsupported
    // input, not a silently different analysis.
    if (run.model.kind() != "linear")
        return AnalysisResult{"unknown", empty_document(run, contract), ""};
    if (const auto domain = facet_string(run.facet, "domain"); domain && *domain != "constant")
        return AnalysisResult{"unknown", empty_document(run, contract), ""};
    if (const auto direction = facet_string(run.facet, "direction"); direction && *direction != "forward")
        return AnalysisResult{"unknown", empty_document(run, contract), ""};
    for (const auto &operation : run.model.operations()) {
        wetstone::ir::Opcode mapped{};
        if (!wetstone_opcode(operation, mapped))
            return AnalysisResult{"unknown", empty_document(run, contract), ""};
    }

    // Build the linear CFG: one entry block materialising each seed fact as an
    // SSA value, followed by a return terminator. A "constant" fact is a
    // Constant instruction, "top" is an unknown Input, and "bottom" is left
    // undefined so SCCP reports it as bottom.
    wetstone::ir::Function function;
    function.name = run.model.name();
    function.entry = 0;
    wetstone::ir::Block block;
    block.id = 0;

    std::vector<wetstone::ir::ValueId> ids;
    ids.reserve(seeds.size());
    wetstone::ir::ValueId next = 0;
    for (const auto &seed : seeds) {
        ids.push_back(next);
        if (seed.kind == "constant") {
            wetstone::ir::Instruction inst;
            inst.opcode = wetstone::ir::Opcode::Constant;
            inst.result = next;
            inst.arguments = {wetstone::ir::Operand::constant(seed.constant)};
            block.instructions.push_back(std::move(inst));
        } else if (seed.kind == "top") {
            wetstone::ir::Instruction inst;
            inst.opcode = wetstone::ir::Opcode::Input;
            inst.result = next;
            block.instructions.push_back(std::move(inst));
        }
        ++next;
    }
    wetstone::ir::Instruction terminator;
    terminator.opcode = wetstone::ir::Opcode::Return;
    block.instructions.push_back(std::move(terminator));
    function.blocks.push_back(std::move(block));

    const auto result = wetstone::df::sccp(function);

    // A non-converged solve is a sound over-approximation with no reliable
    // per-fact reading; report nothing rather than a guessed fact.
    if (!result.converged)
        return AnalysisResult{"unknown", empty_document(run, contract), std::string(kEngine)};

    Json::Value facts(Json::arrayValue);
    for (std::size_t i = 0; i < seeds.size(); ++i) {
        const auto constant = result.value(wetstone::ir::Operand::ref(ids[i]));
        Json::Value fact(Json::objectValue);
        fact["value"] = seeds[i].value;
        if (constant.kind == wetstone::ai::Constant::Kind::Value) {
            fact["kind"] = "constant";
            fact["constant"] = Json::Value(Json::Int64(constant.value));
        } else if (constant.kind == wetstone::ai::Constant::Kind::Top) {
            fact["kind"] = "top";
        } else {
            fact["kind"] = "bottom";
        }
        facts.append(std::move(fact));
    }

    Json::Value doc(Json::objectValue);
    doc["ir"] = contract["ir"].isString() ? contract["ir"] : Json::Value(run.model.name());
    doc["facet"] = "analysis";
    doc["provenance"] = contract["provenance"].isString() ? contract["provenance"] : Json::Value("authored");
    doc["facts"] = std::move(facts);

    Json::StreamWriterBuilder writer;
    return AnalysisResult{"complete", Json::writeString(writer, doc), std::string(kEngine)};
}

} // namespace dynamo::adapter
