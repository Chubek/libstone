#pragma once

#include <ccamr/ast.hpp>
#include <dynamo/facet_callback.hpp>

namespace dynamo::detail {

struct FacetCallback {
    FacetCallbackSignature signature;
    ccamr::Chunk ast; // Owns the entry function and all of its children.
    const ccamr::Expr *expression;
};

FacetCallbackResult execute_callback(const FacetCallback &callback, const FacetCallbackCall &call,
                                     const FacetCallbackOptions &options);

} // namespace dynamo::detail
