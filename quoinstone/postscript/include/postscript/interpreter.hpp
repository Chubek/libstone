#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::postscript {
/// Stack text is bottom first. Guest stdout is a separate byte stream.
struct Result {
    std::string stack;
    std::string error;
    std::size_t offset = 0; // zero-based byte position on PostScript error
    std::string stdout_bytes{}; // Raw bytes emitted by this submission.
};
/// Evaluate in a fresh PostScript VM.
Result evaluate(std::string_view source, std::size_t stack_limit = 1024);
/// Sorted runtime names available for editor completion in a default session.
std::vector<std::string> builtin_operator_names();
} // namespace quoinstone::postscript
