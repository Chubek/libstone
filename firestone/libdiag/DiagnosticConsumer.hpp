#pragma once
#include "Diagnostic.hpp"
#include <functional>

namespace firestone::diag {
// Callbacks receive the accepted diagnostic; copy it to retain it. They run
// synchronously and may throw. They must not mutate the engine during dispatch.
using DiagnosticConsumer = std::function<void(const Diagnostic&)>;
} // namespace firestone::diag
