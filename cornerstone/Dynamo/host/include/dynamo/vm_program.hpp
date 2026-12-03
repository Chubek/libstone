#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace dynamo {

struct VmProgramDiagnostic {
    std::string code;
    std::string message;
    std::optional<std::size_t> instruction; // Zero-based.
    std::optional<std::string> function; // Named internal callee; absent for entry.
};

enum class VmProgramStatus { invalid, verified, returned, budget_exhausted, trapped };

template<class Integer>
struct VmProgramResult {
    VmProgramStatus status = VmProgramStatus::invalid;
    std::vector<VmProgramDiagnostic> diagnostics;
    std::optional<Integer> value;  // Only for returned.
    std::optional<std::size_t> steps; // Includes return; absent for traps.
};

} // namespace dynamo
