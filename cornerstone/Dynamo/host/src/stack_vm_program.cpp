#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include "json_integer.hpp"
#include "vm_program_json.hpp"
#include "vm_program_runtime.hpp"

#include <libvm/Dispatch.hpp>

#include <map>
#include <stdexcept>

namespace dynamo {
namespace {

namespace vm = firestone::vm;
// Each source instruction expands to at most three Firestone instructions.
constexpr std::size_t verify_budget = 3 * detail::max_vm_instructions;

std::optional<vm::Opcode> opcode(std::string_view semantics) {
    using enum vm::Opcode;
    if (semantics == "i32.const") return Constant;
    if (semantics == "i32.add.checked") return Add;
    if (semantics == "i32.sub.checked") return Sub;
    if (semantics == "i32.dup") return Dup;
    if (semantics == "i32.swap") return Swap;
    if (semantics == "i32.pop") return Pop;
    if (semantics == "i32.jump") return Jump;
    if (semantics == "i32.branchz" || semantics == "i32.branchnz") return Branch;
    if (semantics == "i32.return") return Return;
    return std::nullopt;
}

StackVmResult invalid(std::string code, std::string message,
                      std::optional<std::size_t> index = std::nullopt) {
    return detail::invalid_vm_program<std::int32_t>(std::move(code), std::move(message), index);
}

// A budget unit is a source operation, even when it expands to multiple Pebble
// operations. This adapter schedules groups; Firestone owns every VM step.
struct SourceInstructionRunner {
    const std::vector<std::size_t> &offsets;
    const std::vector<std::size_t> &source_indices;

    vm::ExecutionResult run(const vm::Module &module, vm::Index entry,
                            const std::vector<vm::Value> &arguments,
                            vm::Environment &environment, const vm::ExecutionLimits &limits) const {
        vm::ExecutionState state;
        state.frames.push(vm::make_frame(module, entry, arguments), limits.call_depth);
        std::size_t executed = 0;
        while (!state.complete() && executed < limits.instructions) {
            const auto source = source_indices.at(state.frames.top().pc);
            const auto count = offsets[source + 1] - offsets[source];
            for (std::size_t part = 0; part < count; ++part)
                vm::step(module, environment, state, limits);
            ++executed;
        }
        state.instructions = executed;
        const auto stop = state.complete() ? vm::ExecutionStop::Returned : vm::ExecutionStop::Budget;
        return {stop, std::move(state)};
    }
};

} // namespace

StackVmProgram parse_stack_vm_program(std::string_view json) {
    const auto root = detail::read_vm_program(json, "dynamo.stack-program.v1");
    StackVmProgram program{root["ir"].asString(), {}};
    const auto &instructions = root["instructions"];
    program.instructions.reserve(instructions.size());
    for (const auto &inst : instructions) {
        const auto where = "stack VM instruction " + std::to_string(program.instructions.size());
        if (!inst.isObject() || !detail::vm_name(inst["op"]) ||
            inst.size() != 1u + inst.isMember("imm") + inst.isMember("targets"))
            throw std::invalid_argument(where + ": expected op, optional imm and optional targets");
        StackVmOperation operation{inst["op"].asString(), std::nullopt, {}};
        if (inst.isMember("imm")) {
            const auto immediate = detail::json_integer(inst["imm"], json);
            if (!immediate || !std::in_range<std::int32_t>(*immediate))
                throw std::invalid_argument(where + ": imm must be a signed 32-bit integer");
            operation.immediate = static_cast<std::int32_t>(*immediate);
        }
        if (inst.isMember("targets")) {
            const auto &targets = inst["targets"];
            if (!targets.isArray() || targets.empty() || targets.size() > 2)
                throw std::invalid_argument(where + ": targets must contain one or two indices");
            for (const auto &target : targets) {
                const auto index = detail::json_integer(target, json);
                if (!index || *index < 0 || *index >= detail::max_vm_instructions)
                    throw std::invalid_argument(where + ": target must be an integer in [0, 4095]");
                operation.targets.push_back(static_cast<std::size_t>(*index));
            }
        }
        program.instructions.push_back(std::move(operation));
    }
    return program;
}

StackVmResult check_stack_vm_program(const Model &model, const StackVmProgram &program,
                                    std::optional<std::size_t> step_budget) {
    const auto *profile = model.stack_vm_profile();
    if (!profile || model.name() != program.ir)
        return invalid("vm.model", "program IR must match a stack_vm model");
    if (program.instructions.size() > detail::max_vm_instructions)
        return invalid("vm.limit", "stack VM program exceeds the limit of 4096 instructions");

    std::map<std::string_view, const StackVmInstruction *> declarations;
    for (const auto &instruction : profile->instructions)
        declarations.emplace(instruction.name, &instruction);

    vm::Module module;
    vm::Function function;
    function.name = program.ir;
    function.model = vm::VMModel::Stack;
    function.signature.result = vm::ValueKind::Integer;
    std::vector<std::size_t> offsets, source_indices;
    for (std::size_t index = 0; index < program.instructions.size(); ++index) {
        const auto &operation = program.instructions[index];
        const auto declaration = declarations.find(operation.op);
        if (declaration == declarations.end())
            return invalid("vm.opcode", "instruction is not declared: " + operation.op, index);
        const auto &instruction = *declaration->second;
        const auto bound = instruction.semantics ? opcode(*instruction.semantics) : std::nullopt;
        if (!bound)
            return invalid("vm.semantics", "instruction has no supported semantics: " + operation.op, index);
        const bool returning = *bound == vm::Opcode::Return;
        const bool branching = *bound == vm::Opcode::Branch;
        const auto &effect = vm::opcode_info(*bound);
        const auto pops = returning ? 1 : effect.inputs;
        if (instruction.pop != static_cast<std::size_t>(pops) ||
            instruction.push != static_cast<std::size_t>(effect.outputs))
            return invalid("vm.stack.effect", "declared stack effect disagrees with " + *instruction.semantics, index);
        const bool constant = *bound == vm::Opcode::Constant;
        if (constant != operation.immediate.has_value())
            return invalid("vm.immediate", constant ? "const requires imm" : "unexpected imm", index);
        const std::size_t target_count = branching ? 2 : *bound == vm::Opcode::Jump ? 1 : 0;
        if (operation.targets.size() != target_count)
            return invalid("vm.target", "unexpected number of control targets", index);
        for (auto target : operation.targets)
            if (target >= program.instructions.size())
                return invalid("vm.target", "target is outside the program", index);

        offsets.push_back(function.code.size());
        if (branching) {
            vm::Instruction zero;
            zero.opcode = vm::Opcode::Constant;
            zero.bits = 32;
            zero.index = module.constants.add(std::int32_t{0});
            function.code.emit(std::move(zero));
            vm::Instruction comparison;
            comparison.opcode = *instruction.semantics == "i32.branchz" ? vm::Opcode::Eq : vm::Opcode::Ne;
            comparison.bits = 32;
            function.code.emit(std::move(comparison));
        }
        vm::Instruction lowered;
        lowered.opcode = *bound;
        lowered.bits = 32;
        if (constant)
            lowered.index = module.constants.add(*operation.immediate);
        if (returning)
            lowered.argument_count = 1;
        if (target_count != 0)
            lowered.target = operation.targets[0];
        if (branching)
            lowered.alternate = operation.targets[1];
        function.code.emit(std::move(lowered));
        source_indices.resize(function.code.size(), index);
    }
    offsets.push_back(function.code.size());
    for (std::size_t pc = 0; pc < function.code.size(); ++pc) {
        auto &instruction = function.code.at(pc);
        if (instruction.target != vm::no_index)
            instruction.target = offsets[instruction.target];
        if (instruction.alternate != vm::no_index)
            instruction.alternate = offsets[instruction.alternate];
    }
    const auto entry = module.add_function(std::move(function));
    auto result = detail::check_vm_module<std::int32_t>(module, entry, step_budget,
                        detail::max_vm_instructions + 1,
                        SourceInstructionRunner{offsets, source_indices}, verify_budget);
    for (auto &diagnostic : result.diagnostics)
        if (diagnostic.instruction)
            diagnostic.instruction = source_indices.at(*diagnostic.instruction);
    return result;
}

} // namespace dynamo
