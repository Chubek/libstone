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
    std::optional<std::size_t> cell; // Fixed VM-owned i64 cell, never a host address.
    std::optional<std::string> callee; // Entry IR name or a declared function name.
};

struct RegisterVmFunction {
    std::string name;
    std::vector<RegisterVmOperation> instructions;
};

struct RegisterVmProgram {
    std::string ir;
    std::vector<RegisterVmOperation> instructions;
    std::vector<std::int64_t> memory; // Explicit initial value for every cell.
    std::vector<RegisterVmFunction> functions; // Zero-argument, i64-result functions.
    std::size_t call_depth = 64; // Includes the entry activation; supported range 1..64.
};

using RegisterVmResult = VmProgramResult<std::int64_t>;

// Throws std::invalid_argument on malformed dynamo.register-program.v1 JSON.
RegisterVmProgram parse_register_vm_program(std::string_view json);

// Verify instruction shape, control flow and definite assignment. With an
// source-instruction budget, execute from instruction 0 with all registers
// unassigned, fresh initialized memory and bounded internal calls. See
// docs/10-register-vm-programs.md for fixed memory/function/resource limits.
RegisterVmResult check_register_vm_program(const Model &model, const RegisterVmProgram &program,
                                          std::optional<std::size_t> step_budget = std::nullopt);

} // namespace dynamo

#endif
