#ifndef DYNAMO_REGISTER_VM_HPP
#define DYNAMO_REGISTER_VM_HPP

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace dynamo {

// Register-machine declarations only; no binary lifting or execution.
struct RegisterVmProfile {
    std::string register_type;
    std::size_t register_count = 0;
    std::vector<std::pair<std::string, std::string>> state;
    std::vector<std::string> operations;
    std::string register_state, memory_state;
    std::vector<std::string> normalise, recover;
};

} // namespace dynamo

#endif
