#include <dynamo/facet.hpp>

#include "adapters/adapter.hpp"

#include <stdexcept>
#include <string>

namespace dynamo {

FacetResult run_facet(const FacetRun &run)
{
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
