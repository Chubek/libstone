#ifndef DYNAMO_DOCUMENTATION_HPP
#define DYNAMO_DOCUMENTATION_HPP

#include <dynamo/ldynamo.hpp>

namespace dynamo {

// Emit Markdown reference documentation for the normalized declarations.
// This does not execute callbacks or run any facet backend.
std::string emit_markdown(const Model &model);

} // namespace dynamo

#endif
