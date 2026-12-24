#pragma once
#include "Diagnostic.hpp"

namespace firestone::diag {
// Exact equality, not just code or location: distinct suggestions, evidence
// and paths at the same span must survive.
inline bool contains_diagnostic(const Diagnostics& diagnostics, const Diagnostic& candidate) {
    return std::find(diagnostics.begin(), diagnostics.end(), candidate) != diagnostics.end();
}
} // namespace firestone::diag
