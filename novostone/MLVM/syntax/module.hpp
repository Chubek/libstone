#pragma once

#include "../dialect/registry.h"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace mlvm::syntax {

struct Operation {
    std::string name;
    std::vector<std::string> operands;
    std::vector<std::string> results;
    std::vector<std::string> literals;
    std::vector<std::string> operand_types;
    std::vector<std::string> result_types;
    std::size_t offset = 0;
};

struct Module {
    std::vector<Operation> operations;
};

class ParseError : public std::runtime_error {
public:
    ParseError(std::size_t offset, const std::string& message)
        : std::runtime_error(message), offset_(offset) {}
    std::size_t offset() const noexcept { return offset_; }

private:
    std::size_t offset_;
};

// Reads a flat SSA module against an existing schema registry. Value names
// include '%'. Report syntax and semantic failures at zero-based byte offsets.
// The returned module owns its data and does not borrow from the registry.
Module parse(std::string_view source, const mlvm_dialect_registry& registry);

} // namespace mlvm::syntax
