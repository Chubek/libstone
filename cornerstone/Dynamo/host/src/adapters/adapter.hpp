#ifndef DYNAMO_ADAPTER_HPP
#define DYNAMO_ADAPTER_HPP

#include <dynamo/facet.hpp>

namespace dynamo::adapter {

// Each adapter translates between Dynamo's normalized model + contracts and
// one Pebble's real API. These are implemented one per facet under
// adapters/analysis.cpp, rewrite.cpp, proof.cpp and synthesis.cpp.

AnalysisResult run_analysis(const FacetRun &run);
RewriteResult run_rewrite(const FacetRun &run);
ProofResult run_proof(const FacetRun &run);
SynthesisResult run_synthesis(const FacetRun &run);

} // namespace dynamo::adapter

#endif
