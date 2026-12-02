#include <dynamo/documentation.hpp>
#include <dynamo/facet.hpp>
#include <dynamo/ldynamo.hpp>
#include <dynamo/ssa.hpp>
#include <dynamo/ssa_compare.hpp>
#include <json/json.h>

#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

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
                ? "invalid driver request: source program must contain the SSA JSON text"
                : "invalid driver request: program must contain the SSA JSON text");
        program = source.asString();
        if (compare) {
            const auto &value = request["candidate"];
            if (!value.isString())
                throw std::runtime_error("invalid driver request: candidate must contain the SSA JSON text");
            candidate = value.asString();
        }
    }
    return {std::move(project), std::move(contract), std::move(project_root),
            std::move(program), std::move(candidate)};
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

} // namespace

int main(int argc, char **argv)
{
    std::string_view verb = argc > 1 ? argv[1] : "";
    const bool is_build  = verb == "build"  && argc == 2;
    const bool is_doc    = verb == "doc"    && argc == 2;
    const bool is_verify = verb == "verify" && (argc == 2 || argc == 3);
    const bool is_verify_program = verb == "verify-program" && argc == 2;
    const bool is_facet  = verb == "facet"  && (argc == 3 || argc == 4);
    const bool is_run    = verb == "run"    && (argc == 3 || argc == 4);
    if (!is_build && !is_doc && !is_verify && !is_verify_program && !is_facet && !is_run) {
        std::cerr << "dynamo-host: expected build, doc, facet KIND [NAME], run KIND [NAME], "
                     "verify [NAME], or verify-program\n";
        return 2;
    }

    try {
        auto request = read_request(is_verify_program);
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
        } else if (is_verify_program) {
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
        std::cerr << "dynamo " << (is_verify_program ? "verify" : verb)
                  << ": " << error.what() << '\n';
        return 1;
    }
}