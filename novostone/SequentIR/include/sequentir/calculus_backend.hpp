#pragma once

#include "sequentir/calculus.hpp"

namespace sequentir::calculus {

enum class SourceTarget { c89, python3 };

// Verify and compile a closed call-by-value program with an unrestricted
// u32 or bool result. The generated source exposes seq_calculus_run().
// Unsupported forms, types, targets and strategies throw sequentir::Error.
std::string compile_source(const Program&, Strategy, SourceTarget, TypeOracle* scalar_oracle = nullptr);

} // namespace sequentir::calculus
