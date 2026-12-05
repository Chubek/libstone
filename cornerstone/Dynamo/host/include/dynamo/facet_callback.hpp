#ifndef DYNAMO_FACET_CALLBACK_HPP
#define DYNAMO_FACET_CALLBACK_HPP

#include <dynamo/ldynamo.hpp>

#include <map>
#include <stop_token>

namespace dynamo {

inline constexpr std::string_view facet_callback_protocol = "dynamo.facet-callback/v1";
inline constexpr std::size_t facet_callback_max_fields = 32;

enum class FacetCallbackType { boolean, integer, string };
std::string_view to_string(FacetCallbackType type) noexcept;

using FacetCallbackScalar = std::variant<bool, std::int64_t, std::string>;
using FacetCallbackFields = std::map<std::string, FacetCallbackScalar, std::less<>>;
using FacetCallbackSchema = std::map<std::string, FacetCallbackType, std::less<>>;

struct FacetCallbackSignature {
    std::string name; // Exact CCAMR directive target.
    FacetCallbackSchema inputs;
    FacetCallbackSchema imports;
    FacetCallbackType output;
    SourceRange location; // Entry function; path is FacetDescriptor::source_path.
};

const FacetCallbackSignature *facet_callback_signature(const FacetDescriptor &facet) noexcept;

struct FacetCallbackCall {
    std::string_view protocol;
    std::string_view name;
    FacetCallbackFields inputs;
    FacetCallbackFields imports;
};

struct FacetCallbackOptions {
    bool allow_imports = false; // Read-only, caller-supplied scalar data.
    std::size_t max_steps = 8192; // Validation and evaluation share this budget.
    std::size_t max_string_bytes = 8192; // Per string, including the result.
    std::stop_token stop = {};
};

enum class FacetCallbackStatus {
    ok, not_found, schema_mismatch, capability_denied, resource_limit,
    cancelled, evaluation_error
};
std::string_view to_string(FacetCallbackStatus status) noexcept;

struct FacetCallbackResult {
    FacetCallbackStatus status;
    std::optional<FacetCallbackScalar> value; // Present only on success.
    std::string detail;
};

// Resolve an exact model-owned facet and callback target. The returned scalar
// is callback data; it does not authorize or verify a facet result.
FacetCallbackResult invoke_facet_callback(const Model &model, std::string_view facet_kind,
                                         std::string_view facet_name, const FacetCallbackCall &call,
                                         const FacetCallbackOptions &options = {});

} // namespace dynamo

#endif
