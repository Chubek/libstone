#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::postscript {
/// @implstring Each evaluation owns a fresh CCAMR VM. Stack text is bottom first.
struct Result {
    std::string stack;
    std::string error;
    std::size_t offset = 0; // zero-based byte position on PostScript error
};
Result evaluate(std::string_view source, std::size_t stack_limit = 1024);
/// Sorted runtime names available for editor completion in a default session.
std::vector<std::string> builtin_operator_names();
} // namespace quoinstone::postscript
