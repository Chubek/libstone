#pragma once
#include <postscript/operator.hpp>

namespace quoinstone::postscript::detail {

// Shared by the bundled operator loader and host-supplied operator registry.
OperatorInfo parse_operator(std::string_view source);
OperatorCatalog make_operator_catalog(std::vector<OperatorInfo> entries);

// The name and source must come from parse_operator or a validated registry.
void append_operator_registration(std::string& code, std::string_view name,
                                  std::string_view source);
// On a collision, throws std::invalid_argument and leaves code unchanged.
void append_operator_registrations(std::string& code, const OperatorRegistry& registry,
                                   const OperatorCatalog& builtins);

} // namespace quoinstone::postscript::detail
