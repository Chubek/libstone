#include <dynamo/facet.hpp>

#include "adapters/adapter.hpp"
#include "facet_callback.hpp"

#include <stdexcept>
#include <string>

namespace dynamo {

std::string_view to_string(FacetCallbackType type) noexcept {
    using enum FacetCallbackType;
    switch (type) {
    case boolean: return "boolean";
    case integer: return "integer";
    case string: return "string";
    }
    return "unknown";
}

std::string_view to_string(FacetCallbackStatus status) noexcept {
    using enum FacetCallbackStatus;
    switch (status) {
    case ok: return "ok";
    case not_found: return "not_found";
    case schema_mismatch: return "schema_mismatch";
    case capability_denied: return "capability_denied";
    case resource_limit: return "resource_limit";
    case cancelled: return "cancelled";
    case evaluation_error: return "evaluation_error";
    }
    return "evaluation_error";
}

const FacetCallbackSignature *facet_callback_signature(const FacetDescriptor &facet) noexcept {
    return facet.callback ? &facet.callback->signature : nullptr;
}

FacetCallbackResult invoke_facet_callback(const Model &model, std::string_view facet_kind,
                                         std::string_view facet_name, const FacetCallbackCall &call,
                                         const FacetCallbackOptions &options) {
    using enum FacetCallbackStatus;
    if (options.stop.stop_requested())
        return {cancelled, std::nullopt, "callback cancelled"};
    if (call.protocol != facet_callback_protocol)
        return {schema_mismatch, std::nullopt, "expected " + std::string(facet_callback_protocol)};
    const auto *facet = model.find_facet(facet_kind, facet_name);
    if (!facet || !facet->callback || facet->callback->signature.name != call.name)
        return {not_found, std::nullopt, "no matching facet callback"};
    auto result = detail::execute_callback(*facet->callback, call, options);
    if (result.status != ok) {
        const auto &begin = facet->callback->signature.location.begin;
        result.detail = facet->source_path + ":" + std::to_string(begin.line) +
                        ":" + std::to_string(begin.column) + ": " + result.detail;
    }
    return result;
}

FacetResult run_facet(const FacetRun &run)
{
    if (run.facet.callback)
        throw std::runtime_error("callback facet requires explicit typed invocation");
    const std::string &kind = run.facet.kind;
    if (kind == "analysis")
        return adapter::run_analysis(run);
    if (kind == "rewrite")
        return adapter::run_rewrite(run);
    if (kind == "proof")
        return adapter::run_proof(run);
    if (kind == "synthesis")
        return adapter::run_synthesis(run);
    throw std::runtime_error("unsupported facet kind: " + kind);
}

} // namespace dynamo
