#include <dynamo/documentation.hpp>
#include <dynamo/facet.hpp>
#include <dynamo/ldynamo.hpp>
#include <dynamo/invariants.hpp>
#include <dynamo/register_vm.hpp>
#include <dynamo/register_vm_bytecode.hpp>
#include <dynamo/register_vm_lift.hpp>
#include <dynamo/ssa.hpp>
#include <dynamo/ssa_compare.hpp>
#include <dynamo/ssa_rewrite.hpp>
#include <dynamo/stack_vm.hpp>
#include <dynamo/stack_vm_bytecode.hpp>

#include "ssa_json.hpp"

#include <charconv>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

dynamo::Source read_source(const Json::Value &value)
{
    return {value["path"].asString(), value["text"].asString()};
}

struct Request {
    dynamo::Project project;
    std::string contract_json;
    std::string project_root;
    std::string program_json;
    std::optional<std::string> candidate_json;
    std::optional<std::string> invariants_json;
    bool allow_lua_invariants = false;
};

Request read_request(bool require_program)
{
    Json::CharReaderBuilder reader;
    Json::CharReaderBuilder::strictMode(&reader.settings_);
    Json::Value request;
    std::string error;
    if (!Json::parseFromStream(reader, std::cin, &request, &error))
        throw std::runtime_error("invalid driver request: " + error);
    if (request["protocol"] != "dynamo.host/v1" || !request["facets"].isArray())
        throw std::runtime_error("invalid driver request: expected dynamo.host/v1");

    dynamo::Project project{
        request["name"].asString(),
        request["kind"].asString(),
        read_source(request["control"]),
        {},
    };
    for (const auto &facet : request["facets"])
        project.facets.push_back({facet["kind"].asString(), read_source(facet["source"])});

    std::string contract;
    if (request.isMember("contract") && !request["contract"].isNull()) {
        Json::StreamWriterBuilder writer;
        contract = Json::writeString(writer, request["contract"]);
    }
    std::string project_root;
    if (request.isMember("project_root")) {
        const auto &root = request["project_root"];
        if (!root.isString() || !std::filesystem::path(root.asString()).is_absolute())
            throw std::runtime_error("invalid driver request: project_root must be an absolute path");
        project_root = root.asString();
    }
    std::string program;
    std::optional<std::string> candidate;
    if (require_program) {
        const bool compare = request.isMember("candidate");
        const auto &source = request["program"];
        if (!source.isString())
            throw std::runtime_error(compare
                ? "invalid driver request: source program must contain the JSON text"
                : "invalid driver request: program must contain the JSON text");
        program = source.asString();
        if (compare) {
            const auto &value = request["candidate"];
            if (!value.isString())
                throw std::runtime_error("invalid driver request: candidate must contain the SSA JSON text");
            candidate = value.asString();
        }
    }
    std::optional<std::string> invariants;
    if (request.isMember("invariants")) {
        if (!require_program || !request["invariants"].isString())
            throw std::runtime_error("invalid driver request: invariants must contain the contract JSON text");
        invariants = request["invariants"].asString();
    }
    bool allow_lua = false;
    if (request.isMember("allow_lua_invariants")) {
        if (!invariants || !request["allow_lua_invariants"].isBool())
            throw std::runtime_error("invalid driver request: allow_lua_invariants requires invariants and a boolean");
        allow_lua = request["allow_lua_invariants"].asBool();
    }
    return {std::move(project), std::move(contract), std::move(project_root),
            std::move(program), std::move(candidate), std::move(invariants), allow_lua};
}

Json::Value describe(const dynamo::FacetDescriptor &facet)
{
    Json::Value result(Json::objectValue);
    result["kind"] = facet.kind;
    result["name"] = facet.name;
    result["ir"] = facet.ir;
    result["form"] = facet.form;
    result["source"] = facet.source_path;
    return result;
}

// Decode a serialized JSON payload, or fall back to a plain string when the
// payload is not valid JSON (an adapter should not emit malformed JSON, but a
// defensive fallback keeps the host's own output well-formed).
Json::Value decode(const std::string &json)
{
    if (json.empty())
        return Json::Value(Json::nullValue);
    Json::CharReaderBuilder reader;
    Json::Value value;
    std::string error;
    std::istringstream stream(json);
    if (Json::parseFromStream(reader, stream, &value, &error))
        return value;
    return Json::Value(json);
}

void dispatch(const dynamo::Model &model, std::string_view kind, const char *name)
{
    Json::Value profiles(Json::arrayValue);
    if (name) {
        const auto *facet = model.find_facet(kind, name);
        if (facet)
            profiles.append(describe(*facet));
    } else {
        for (const auto &facet : model.facets()) {
            if (facet.kind == kind)
                profiles.append(describe(facet));
        }
    }

    if (profiles.empty()) {
        std::string message = "no " + std::string(kind) + " facet";
        if (name)
            message += " named '" + std::string(name) + "'";
        throw std::runtime_error(message);
    }

    std::cout << profiles << '\n';
}

Json::Value encode_proof(const dynamo::ProofResult &proof)
{
    Json::Value result(Json::objectValue);
    result["verdict"] = proof.verdict;
    result["discharge"] = proof.discharge;
    result["detail"] = proof.detail;
    result["engine"] = proof.engine;
    return result;
}

Json::Value run(const dynamo::Model &model, std::string_view kind, const char *name,
                const Request &request, bool require_unique = false)
{
    const dynamo::FacetDescriptor *facet = nullptr;
    if (name) {
        facet = model.find_facet(kind, name);
    } else {
        for (const auto &candidate : model.facets()) {
            if (candidate.kind != kind)
                continue;
            if (facet)
                throw std::runtime_error("multiple " + std::string(kind) +
                                         " facets; select one with --name");
            facet = &candidate;
            if (!require_unique)
                break;
        }
    }
    if (!facet) {
        std::string message = "no " + std::string(kind) + " facet";
        if (name)
            message += " named '" + std::string(name) + "'";
        throw std::runtime_error(message);
    }

    Json::Value result;
    std::visit([&](const auto &value) {
        result = [&]() -> Json::Value {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, dynamo::AnalysisResult>) {
                Json::Value v(Json::objectValue);
                v["status"] = value.status;
                v["facts"] = decode(value.facts_json);
                v["engine"] = value.engine;
                return v;
            } else if constexpr (std::is_same_v<T, dynamo::RewriteResult>) {
                Json::Value v(Json::objectValue);
                v["status"] = value.status;
                v["changed"] = value.changed;
                v["output"] = decode(value.output_json);
                v["preconditions"] = decode(value.preconditions_json);
                v["preservation"] = decode(value.preservation_json);
                v["engine"] = value.engine;
                return v;
            } else if constexpr (std::is_same_v<T, dynamo::ProofResult>) {
                return encode_proof(value);
            } else if constexpr (std::is_same_v<T, dynamo::SynthesisResult>) {
                Json::Value v(Json::objectValue);
                v["verification"] = value.verification;
                v["candidate"] = decode(value.candidate_json);
                v["detail"] = value.detail;
                v["engine"] = value.engine;
                return v;
            }
            return Json::Value(Json::nullValue);
        }();
    }, dynamo::run_facet({model, *facet, request.contract_json, request.project_root}));

    Json::Value envelope(Json::objectValue);
    envelope["kind"] = std::string(kind);
    envelope["name"] = facet->name;
    envelope["result"] = std::move(result);
    return envelope;
}

Json::Value encode_diagnostics(const std::vector<dynamo::SsaDiagnostic> &failures)
{
    Json::Value diagnostics(Json::arrayValue);
    for (const auto &failure : failures) {
        Json::Value diagnostic(Json::objectValue);
        diagnostic["code"] = failure.code;
        diagnostic["message"] = failure.message;
        if (failure.block)
            diagnostic["block"] = *failure.block;
        if (failure.instruction)
            diagnostic["instruction"] = static_cast<Json::UInt64>(*failure.instruction);
        diagnostics.append(std::move(diagnostic));
    }
    return diagnostics;
}

Json::Value verify_program(const dynamo::Model &model, std::string_view program_json)
{
    const auto program = dynamo::parse_ssa_program(program_json);
    const auto failures = dynamo::verify_ssa_program(model, program);
    Json::Value response(Json::objectValue);
    response["kind"] = "ssa-program";
    response["name"] = model.name();
    response["engine"] = "firestone/libir/SimpleSSAGraph";
    response["valid"] = failures.empty();
    response["diagnostics"] = encode_diagnostics(failures);
    return response;
}

int verify_invariants(const dynamo::Model &model, std::string_view program_json,
                      std::string_view contract_json, bool allow_lua)
{
    const auto contract = dynamo::parse_invariants_contract(contract_json);
    const auto program = dynamo::parse_ssa_program(program_json);
    const auto results = dynamo::evaluate_invariants(model, program, contract, {allow_lua});
    Json::Value response(Json::objectValue);
    response["kind"] = "ssa-invariants";
    response["name"] = model.name();
    response["invariants"] = Json::Value(Json::arrayValue);
    bool all_satisfied = true;
    for (const auto &result : results) {
        Json::Value item(Json::objectValue);
        item["name"] = result.name;
        item["kind"] = result.kind;
        item["detail"] = result.detail;
        using enum dynamo::InvariantStatus;
        switch (result.status) {
        case satisfied: item["status"] = "satisfied"; break;
        case violated: item["status"] = "violated"; break;
        case unknown: item["status"] = "unknown"; break;
        }
        all_satisfied = all_satisfied && result.status == dynamo::InvariantStatus::satisfied;
        response["invariants"].append(std::move(item));
    }
    std::cout << response << '\n';
    return std::cout && all_satisfied ? 0 : 1;
}

dynamo::SsaProgram parse_comparison_side(std::string_view json, const char *side)
{
    try {
        return dynamo::parse_ssa_program(json);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(std::string(side) + ": " + error.what());
    }
}

Json::Value compare_programs(const dynamo::Model &model, std::string_view source_json,
                            std::string_view candidate_json)
{
    const auto source = parse_comparison_side(source_json, "source");
    const auto candidate = parse_comparison_side(candidate_json, "candidate");
    const auto comparison = dynamo::compare_ssa_programs(model, source, candidate);
    Json::Value response(Json::objectValue);
    response["kind"] = "ssa-comparison";
    response["name"] = model.name();
    response["source_diagnostics"] = encode_diagnostics(comparison.source_diagnostics);
    response["candidate_diagnostics"] = encode_diagnostics(comparison.candidate_diagnostics);
    response["result"] = comparison.proof ? encode_proof(*comparison.proof)
                                          : Json::Value(Json::nullValue);
    return response;
}

int rewrite_program(const dynamo::Model &model, std::string_view source_json,
                    std::span<const std::string> passes)
{
    const auto source = dynamo::parse_ssa_program(source_json);
    const auto rewrite = dynamo::rewrite_ssa_pipeline(model, source, passes);
    using enum dynamo::SsaRewriteStatus;
    Json::Value response(Json::objectValue);
    response["kind"] = "ssa-rewrite";
    response["name"] = model.name();
    response["rule"] = rewrite.rule;
    switch (rewrite.status) {
    case invalid: response["status"] = "invalid"; break;
    case unchanged: response["status"] = "unchanged"; break;
    case rejected: response["status"] = "rejected"; break;
    case proved: response["status"] = "proved"; break;
    case certified: response["status"] = "certified"; break;
    }
    response["removed"] = Json::UInt64(rewrite.removed);
    Json::Value steps(Json::arrayValue);
    for (const auto &step : rewrite.steps) {
        Json::Value entry(Json::objectValue);
        entry["pass"] = step.pass;
        entry["changed"] = Json::UInt64(step.changed);
        steps.append(std::move(entry));
    }
    response["passes"] = std::move(steps);
    const auto &comparison = rewrite.comparison;
    response["source_diagnostics"] = encode_diagnostics(comparison.source_diagnostics);
    response["candidate_diagnostics"] = encode_diagnostics(comparison.candidate_diagnostics);
    response["result"] = comparison.proof ? encode_proof(*comparison.proof)
                                          : Json::Value(Json::nullValue);
    response["candidate"] = rewrite.candidate ? dynamo::detail::encode_ssa_program(*rewrite.candidate)
                                              : Json::Value(Json::nullValue);
    if (rewrite.certificate) {
        response["certificate"]["rule"] = rewrite.certificate->rule;
        response["certificate"]["checked"] = Json::UInt64(rewrite.certificate->checked);
    }
    std::cout << response << '\n';
    return std::cout && (rewrite.status == proved || rewrite.status == certified ||
                         rewrite.status == unchanged) ? 0 : 1;
}

std::optional<std::size_t> step_budget(const char *steps)
{
    if (!steps)
        return std::nullopt;
    const std::string_view text(steps);
    std::size_t count = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, count);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::invalid_argument("--steps must be a representable nonnegative integer");
    return count;
}

template<class Integer>
int write_vm_result(const dynamo::Model &model, const char *kind,
                    const dynamo::VmProgramResult<Integer> &result, std::ostream &out = std::cout)
{
    using enum dynamo::VmProgramStatus;
    Json::Value response(Json::objectValue);
    response["kind"] = kind;
    response["name"] = model.name();
    response["valid"] = result.status != invalid;
    switch (result.status) {
    case invalid: response["status"] = "invalid"; break;
    case verified: response["status"] = "verified"; break;
    case returned: response["status"] = "returned"; break;
    case budget_exhausted: response["status"] = "budget_exhausted"; break;
    case trapped: response["status"] = "trapped"; break;
    }
    response["engine"] = "firestone/libvm";
    if (result.value)
        response["value"] = Json::Int64(*result.value);
    if (result.steps)
        response["steps"] = Json::UInt64(*result.steps);
    response["diagnostics"] = Json::Value(Json::arrayValue);
    for (const auto &failure : result.diagnostics) {
        Json::Value diagnostic(Json::objectValue);
        diagnostic["code"] = failure.code;
        diagnostic["message"] = failure.message;
        if (failure.instruction)
            diagnostic["instruction"] = Json::UInt64(*failure.instruction);
        if (failure.function)
            diagnostic["function"] = *failure.function;
        response["diagnostics"].append(std::move(diagnostic));
    }
    out << response << '\n';
    return out && (result.status == verified || result.status == returned) ? 0 : 1;
}

int lift_register_program(const dynamo::Model &model, const dynamo::RegisterVmProgram &program,
                          std::optional<std::size_t> budget)
{
    // The target is a fixed graphical view, not execution of project Lua.
    // Decimal Lua byte escapes preserve arbitrary model names without injection.
    std::string name = "\"";
    for (unsigned char c : model.name()) {
        name += '\\';
        name += static_cast<char>('0' + c / 100);
        name += static_cast<char>('0' + (c / 10) % 10);
        name += static_cast<char>('0' + c % 10);
    }
    name += '"';
    const auto target = dynamo::build({model.name(), "graphical",
        {"register-lift.lua", "return {name = " + name + ", kind = 'graphical'}"}, {}});
    const auto lifted = dynamo::lift_register_vm_program(model, program, target);
    if (lifted.status != dynamo::RegisterVmLiftStatus::lifted) {
        Json::Value response(Json::objectValue);
        response["kind"] = "register-lift";
        response["name"] = model.name();
        response["status"] = lifted.status == dynamo::RegisterVmLiftStatus::invalid ? "invalid" : "refused";
        response["diagnostics"] = Json::Value(Json::arrayValue);
        for (const auto &failure : lifted.diagnostics) {
            Json::Value diagnostic(Json::objectValue);
            diagnostic["code"] = failure.code;
            diagnostic["message"] = failure.message;
            if (failure.instruction) diagnostic["instruction"] = Json::UInt64(*failure.instruction);
            if (failure.function) diagnostic["function"] = *failure.function;
            response["diagnostics"].append(std::move(diagnostic));
        }
        response["ssa_diagnostics"] = encode_diagnostics(lifted.ssa_diagnostics);
        std::cerr << response << '\n';
        return 1;
    }
    std::cout << dynamo::detail::encode_ssa_program(*lifted.program) << '\n';
    if (budget) {
        const auto status = write_vm_result(model, "register-program",
            dynamo::check_register_vm_program(model, program, budget), std::cerr);
        return std::cout ? status : 1;
    }
    return std::cout ? 0 : 1;
}

std::vector<std::uint8_t> bytecode_snapshot(std::string_view hex, std::size_t maximum,
                                             std::string_view label)
{
    if (hex.size() > 2 * maximum || hex.size() % 2 != 0)
        throw std::invalid_argument(std::string(label) + " must be at most " +
                                    std::to_string(maximum) + " bytes of hex");
    const auto nibble = [label](char c) -> unsigned {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        throw std::invalid_argument(std::string(label) + " must contain lowercase hex");
    };
    std::vector<std::uint8_t> bytes;
    bytes.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2)
        bytes.push_back(static_cast<std::uint8_t>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    return bytes;
}

} // namespace

int main(int argc, char **argv)
{
    std::string_view verb = argc > 1 ? argv[1] : "";
    const bool is_build  = verb == "build"  && argc == 2;
    const bool is_doc    = verb == "doc"    && argc == 2;
    const bool is_verify = verb == "verify" && (argc == 2 || argc == 3);
    const bool is_verify_program = verb == "verify-program" && argc >= 2;
    const bool is_rewrite = is_verify_program && argc > 2;
    const bool is_stack_bytecode = verb == "verify-stack-bytecode";
    const bool is_verify_stack = (verb == "verify-stack-program" || is_stack_bytecode) &&
                                 (argc == 2 || argc == 3);
    const bool is_bytecode = verb == "verify-register-bytecode" || verb == "lift-register-bytecode";
    const bool is_verify_register = (verb == "verify-register-program" || verb == "verify-register-bytecode") &&
                                    (argc == 2 || argc == 3);
    const bool is_lift_register = (verb == "lift-register-program" || verb == "lift-register-bytecode") &&
                                  (argc == 2 || argc == 3);
    const bool is_verify_vm = is_verify_stack || is_verify_register || is_lift_register;
    const bool is_facet  = verb == "facet"  && (argc == 3 || argc == 4);
    const bool is_run    = verb == "run"    && (argc == 3 || argc == 4);
    if (!is_build && !is_doc && !is_verify && !is_verify_program && !is_verify_vm && !is_facet && !is_run) {
        std::cerr << "dynamo-host: expected build, doc, facet KIND [NAME], run KIND [NAME], "
                     "verify [NAME], verify-program [PASS ...], verify-stack-program [STEPS], "
                     "verify-stack-bytecode [STEPS], verify-register-program [STEPS], "
                     "lift-register-program [STEPS], verify-register-bytecode [STEPS], "
                     "or lift-register-bytecode [STEPS]\n";
        return 2;
    }

    try {
        auto request = read_request(is_verify_program || is_verify_vm);
        auto model = dynamo::build(request.project);
        if (is_build)
            std::cout << dynamo::emit_c11(model);
        else if (is_doc)
            std::cout << dynamo::emit_markdown(model);
        else if (is_verify) {
            const auto response = run(model, "proof", argc == 3 ? argv[2] : nullptr,
                                      request, true);
            std::cout << response << '\n';
            if (response["result"]["verdict"] != "proved")
                return 1;
        } else if (is_verify_vm) {
            if (request.invariants_json)
                throw std::invalid_argument("--invariants requires an SSA program");
            if (request.candidate_json)
                throw std::invalid_argument("VM verification does not accept a candidate");
            const auto budget = step_budget(argc == 3 ? argv[2] : nullptr);
            if (is_verify_stack) {
                const auto program = is_stack_bytecode
                    ? dynamo::decode_stack_vm_bytecode(model,
                          bytecode_snapshot(request.program_json, dynamo::max_stack_vm_bytecode_bytes,
                                            "stack bytecode snapshot"))
                    : dynamo::parse_stack_vm_program(request.program_json);
                return write_vm_result(model, "stack-program", dynamo::check_stack_vm_program(model, program, budget));
            }
            const auto program = is_bytecode
                ? dynamo::decode_register_vm_bytecode(model,
                      bytecode_snapshot(request.program_json, dynamo::max_register_vm_bytecode_bytes,
                                        "register bytecode snapshot"))
                : dynamo::parse_register_vm_program(request.program_json);
            if (is_lift_register)
                return lift_register_program(model, program, budget);
            return write_vm_result(model, "register-program", dynamo::check_register_vm_program(model, program, budget));
        } else if (is_verify_program) {
            if (request.invariants_json) {
                if (is_rewrite || request.candidate_json)
                    throw std::invalid_argument("--invariants cannot be used with --rewrite or --against");
                return verify_invariants(model, request.program_json, *request.invariants_json,
                                         request.allow_lua_invariants);
            }
            dynamo::validate_invariants_contract(model, {model.name(), {}});
            if (is_rewrite) {
                if (request.candidate_json)
                    throw std::invalid_argument("SSA rewriting does not accept a supplied candidate");
                std::vector<std::string> passes(argv + 2, argv + argc);
                return rewrite_program(model, request.program_json, passes);
            }
            if (request.candidate_json) {
                const auto response = compare_programs(model, request.program_json,
                                                       *request.candidate_json);
                std::cout << response << '\n';
                const auto &result = response["result"];
                if (result.isNull() || result["verdict"] != "proved")
                    return 1;
            } else {
                const auto response = verify_program(model, request.program_json);
                std::cout << response << '\n';
                if (!response["valid"].asBool())
                    return 1;
            }
        } else if (is_facet)
            dispatch(model, argv[2], argc == 4 ? argv[3] : nullptr);
        else if (is_run)
            std::cout << run(model, argv[2], argc == 4 ? argv[3] : nullptr,
                             request) << '\n';
        return std::cout ? 0 : 1;
    } catch (const std::exception &error) {
        std::cerr << "dynamo " << (is_verify_program || is_verify_vm ? "verify" : verb)
                  << ": " << error.what() << '\n';
        return 1;
    }
}
