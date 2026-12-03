#pragma once

#include <dynamo/vm_program.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace dynamo {

class Model;

struct StackVmInstruction {
    std::string name;
    // Literal bytes and opaque encoding markers, in declaration order.
    std::vector<std::variant<std::uint8_t, std::string>> encoding;
    std::size_t pop = 0;
    std::size_t push = 0;
    std::optional<std::string> semantics;
};

struct StackVmProfile {
    std::string value_type;
    std::string verification;
    std::vector<std::pair<std::string, std::string>> state; // Ordered name/type pairs.
    std::vector<StackVmInstruction> instructions;
};

struct StackVmOperation {
    std::string op;
    std::optional<std::int32_t> immediate;
    std::vector<std::size_t> targets; // Zero-based source instruction indices.
    std::optional<std::size_t> cell; // Fixed VM-owned i32 cell, never a host address.
    std::optional<std::string> callee; // Entry IR name or a declared function name.
};

struct StackVmFunction {
    std::string name;
    std::vector<StackVmOperation> instructions;
};

struct StackVmProgram {
    std::string ir;
    std::vector<StackVmOperation> instructions;
    std::vector<std::int32_t> memory; // Explicit initial value for every cell.
    std::vector<StackVmFunction> functions; // Zero-argument, i32-result functions.
    std::size_t call_depth = 64; // Includes the entry activation; supported range 1..64.
};

using StackVmDiagnostic = VmProgramDiagnostic;
using StackVmStatus = VmProgramStatus;
using StackVmResult = VmProgramResult<std::int32_t>;

// Throws std::invalid_argument on malformed dynamo.stack-program.v1 JSON.
StackVmProgram parse_stack_vm_program(std::string_view json);

// Verify the declared i32 CFG and reachable stack heights. With a budget, execute it.
// See docs/09-stack-vm-programs.md for fixed cells, internal calls and resource limits.
StackVmResult check_stack_vm_program(const Model &model, const StackVmProgram &program,
                                    std::optional<std::size_t> step_budget = std::nullopt);

} // namespace dynamo
