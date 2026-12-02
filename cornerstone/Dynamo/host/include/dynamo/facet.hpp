#ifndef DYNAMO_FACET_HPP
#define DYNAMO_FACET_HPP

#include <dynamo/ldynamo.hpp>

#include <string>
#include <variant>

namespace dynamo {

// A facet run request: the normalized model, the selected facet descriptor,
// and an optional data-plane contract as serialized JSON (empty if none).
struct FacetRun {
    const Model &model;
    const FacetDescriptor &facet;
    std::string contract_json;
    // Optional absolute project root for rewrite kernel lookup; empty preserves
    // lookup through the working directory and absolute facet source paths.
    std::string project_root = {};
};

// Truth conditions follow docs/02-semantic-facets.md and AGENTS.md section 7.
// JSON payloads are portable serialized strings; the host layer decodes them.

struct AnalysisResult {
    std::string status;      // "complete" | "unknown" | "error"
    std::string facts_json;  // dynamo.facts.v1-shaped JSON
    std::string engine;      // Pebble and entry point actually invoked
};

struct RewriteResult {
    std::string status;              // "applied" | "rejected" | "error"
    bool changed = false;
    std::string output_json;         // new representation (JSON), or "null" if unchanged
    std::string preconditions_json;  // declared preconditions
    std::string preservation_json;   // declared preservation contract
    std::string engine;
};

struct ProofResult {
    std::string verdict;    // "proved" | "disproved" | "unknown" | "trusted assumption"
    std::string discharge;  // solver and bounds used
    std::string detail;     // model / counterexample / reason text
    std::string engine;
};

struct SynthesisResult {
    std::string verification;   // "proved" | "disproved" | "unknown"
    std::string candidate_json; // candidate program / rule, still to be checked
    std::string detail;
    std::string engine;
};

using FacetResult = std::variant<AnalysisResult, RewriteResult, ProofResult,
                                 SynthesisResult>;

// Dispatch the selected facet to its bound Pebble adapter. Throws
// std::runtime_error on environment errors (missing contract, unusable input).
FacetResult run_facet(const FacetRun &run);

} // namespace dynamo

#endif
