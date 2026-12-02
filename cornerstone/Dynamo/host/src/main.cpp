#include <dynamo/facet.hpp>
#include <dynamo/ldynamo.hpp>
#include <json/json.h>

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

dynamo::Source read_source(const Json::Value &value)
{
    return {value["path"].asString(), value["text"].asString()};
}

struct Request {
    dynamo::Project project;
    std::string contract_json;
};

Request read_request()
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
    return {std::move(project), std::move(contract)};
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

void run(const dynamo::Model &model, std::string_view kind, const char *name,
         const std::string &contract)
{
    const dynamo::FacetDescriptor *facet = name ? model.find_facet(kind, name) : nullptr;
    if (!facet) {
        for (const auto &candidate : model.facets()) {
            if (candidate.kind == kind) {
                facet = &candidate;
                break;
            }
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
                Json::Value v(Json::objectValue);
                v["verdict"] = value.verdict;
                v["discharge"] = value.discharge;
                v["detail"] = value.detail;
                v["engine"] = value.engine;
                return v;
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
    }, dynamo::run_facet({model, *facet, contract}));

    Json::Value envelope(Json::objectValue);
    envelope["kind"] = std::string(kind);
    envelope["name"] = facet->name;
    envelope["result"] = result;
    std::cout << envelope << '\n';
}

} // namespace

int main(int argc, char **argv)
{
    std::string_view verb = argc > 1 ? argv[1] : "";
    const bool is_build = verb == "build" && argc == 2;
    const bool is_facet = verb == "facet" && (argc == 3 || argc == 4);
    const bool is_run = verb == "run" && (argc == 3 || argc == 4);
    if (!is_build && !is_facet && !is_run) {
        std::cerr << "dynamo-host: expected build, facet KIND [NAME], or run KIND [NAME]\n";
        return 2;
    }

    try {
        auto request = read_request();
        auto model = dynamo::build(request.project);
        if (is_build)
            std::cout << dynamo::emit_c11(model);
        else if (is_facet)
            dispatch(model, argv[2], argc == 4 ? argv[3] : nullptr);
        else
            run(model, argv[2], argc == 4 ? argv[3] : nullptr, request.contract_json);
        return std::cout ? 0 : 1;
    } catch (const std::exception &error) {
        std::cerr << "dynamo " << verb << ": " << error.what() << '\n';
        return 1;
    }
}
