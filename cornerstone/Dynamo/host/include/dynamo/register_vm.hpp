#ifndef DYNAMO_REGISTER_VM_HPP
#define DYNAMO_REGISTER_VM_HPP

#include <dynamo/vm_program.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {

class Model;

struct RegisterVmProfile {
    std::string register_type;
    std::size_t register_count = 0;
    std::vector<std::pair<std::string, std::string>> state;
    std::vector<std::string> operations;
    std::string register_state, memory_state;
    std::vector<std::string> normalise, recover;
    std::vector<std::pair<std::string, std::string>> semantics; // Operation name, binding.
};

struct RegisterVmOperation {
    std::string op;
    std::optional<std::size_t> destination;
    std::vector<std::size_t> arguments;
    std::optional<std::int64_t> immediate;
    std::vector<std::size_t> targets;
};

struct RegisterVmProgram {
    std::string ir;
    std::vector<RegisterVmOperation> instructions;
};

using RegisterVmResult = VmProgramResult<std::int64_t>;

// Throws std::invalid_argument on malformed dynamo.register-program.v1 JSON.
RegisterVmProgram parse_register_vm_program(std::string_view json);

// Verify instruction shape, control flow and definite assignment. With an
// instruction budget, execute from instruction 0 with all registers unassigned.
RegisterVmResult check_register_vm_program(const Model &model, const RegisterVmProgram &program,
                                          std::optional<std::size_t> step_budget = std::nullopt);

} // namespace dynamo

#endif
