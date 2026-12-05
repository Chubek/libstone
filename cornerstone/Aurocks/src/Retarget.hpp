#pragma once

#include "aurocks/Compiler.hpp"

namespace aurocks::detail {

std::string emitM4(const Grammar& grammar, const Analysis& analysis,
                   std::string_view entrypoint, std::vector<Diagnostic>& diagnostics);

} // namespace aurocks::detail
