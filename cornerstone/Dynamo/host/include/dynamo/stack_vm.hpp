#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace dynamo {

struct StackVmInstruction {
    std::string name;
    // Literal bytes and opaque encoding markers, in declaration order.
    std::vector<std::variant<std::uint8_t, std::string>> encoding;
    std::size_t pop = 0;
    std::size_t push = 0;
};

// Declaration metadata only: no instruction execution, decoding or stack verification.
struct StackVmProfile {
    std::string value_type;
    std::string verification;
    std::vector<std::pair<std::string, std::string>> state; // Ordered name/type pairs.
    std::vector<StackVmInstruction> instructions;
};

} // namespace dynamo
