#pragma once

#include <dynamo/vm_program.hpp>

#include <libvm/Dispatch.hpp>

namespace dynamo::detail {

inline std::optional<std::size_t> vm_instruction_index(std::size_t index) {
    return index == firestone::vm::no_index ? std::nullopt : std::optional{index};
}

template<class Integer>
VmProgramResult<Integer> invalid_vm_program(std::string code, std::string message,
                                           std::optional<std::size_t> index = std::nullopt) {
    return {VmProgramStatus::invalid, {{std::move(code), std::move(message), index}},
            std::nullopt, std::nullopt};
}

template<class Integer, class Runner>
VmProgramResult<Integer> check_vm_module(const firestone::vm::Module &module, firestone::vm::Index entry,
                                        std::optional<std::size_t> steps, std::size_t operand_depth,
                                        Runner runner, std::size_t verify_budget) {
    namespace vm = firestone::vm;
    using enum VmProgramStatus;
    const auto failures = module.verify(verify_budget);
    if (!failures.empty()) {
        VmProgramResult<Integer> result;
        for (const auto &failure : failures)
            result.diagnostics.push_back({failure.code, failure.message,
                                          vm_instruction_index(failure.instruction)});
        return result;
    }
    if (!steps)
        return {verified, {}, std::nullopt, std::nullopt};

    vm::Environment environment;
    try {
        const auto execution = runner.run(module, entry, {}, environment, {*steps, 1, operand_depth});
        if (execution.stop == vm::ExecutionStop::Budget)
            return {budget_exhausted, {}, std::nullopt, execution.state.instructions};
        const auto value = vm::require<std::int64_t>(*execution.state.result);
        return {returned, {}, static_cast<Integer>(value), execution.state.instructions};
    } catch (const vm::VMError &error) {
        return {trapped, {{error.code, error.what(), vm_instruction_index(error.position.instruction)}},
                std::nullopt, std::nullopt};
    }
}

} // namespace dynamo::detail
