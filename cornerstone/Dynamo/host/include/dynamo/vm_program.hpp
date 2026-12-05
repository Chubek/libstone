#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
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

// A raw-input rejection raised before a document or byte buffer becomes a
// model. `code()` is a stable machine-readable class; `message()` is the human
// text. The type derives from std::invalid_argument so existing callers and the
// driver's diagnostics keep working unchanged, and what() ends with the code in
// square brackets for stderr readers.
class InputRejected : public std::invalid_argument {
public:
    InputRejected(std::string code, std::string message)
        : std::invalid_argument(message + " [" + code + "]"),
          code_(std::move(code)), message_(std::move(message)) {}

    const std::string &code() const noexcept { return code_; }
    const std::string &message() const noexcept { return message_; }

private:
    std::string code_;
    std::string message_;
};

} // namespace dynamo
