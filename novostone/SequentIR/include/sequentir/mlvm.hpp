#pragma once

#include "sequentir/scheduling.hpp"
#include <string_view>

namespace sequentir {
// Available when built with SEQUENTIR_HAS_MLVM. Compile verified scalar IR
// to binary CCIR (the artifact consumed by `mlvm verify` and `mlvm run`).
// The MLVM main chunk invokes entry with the supplied, normalized arguments.
std::string compile_mlvm(const Program&, const std::string& entry,
                         const std::vector<std::uint32_t>& arguments = {},
                         const PipelineOptions& = {});

// Deserialize, lower and execute through MLVM with its default runtime limits.
// Return u32 or bool (0/1); reject any other result type or out-of-range value.
std::uint32_t execute_mlvm(std::string_view artifact);
} // namespace sequentir
