#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include "json_integer.hpp"
#include "vm_program_json.hpp"
#include "vm_program_runtime.hpp"

#include <libvm/StackVM.hpp>

#include <map>
#include <stdexcept>

namespace dynamo {
namespace {

namespace vm = firestone::vm;

std::optional<vm::Opcode> opcode(std::string_view semantics) {
    using enum vm::Opcode;
    if (semantics == "i32.const") return Constant;
    if (semantics == "i32.add.checked") return Add;
    if (semantics == "i32.sub.checked") return Sub;
    if (semantics == "i32.return") return Return;
    return std::nullopt;
}

StackVmResult invalid(std::string code, std::string message,
                      std::optional<std::size_t> index = std::nullopt) {
    return detail::invalid_vm_program<std::int32_t>(std::move(code), std::move(message), index);
}

} // namespace

StackVmProgram parse_stack_vm_program(std::string_view json) {
    const auto root = detail::read_vm_program(json, "dynamo.stack-program.v1");
    StackVmProgram program{root["ir"].asString(), {}};
    const auto &instructions = root["instructions"];
    program.instructions.reserve(instructions.size());
    for (const auto &inst : instructions) {
        const auto where = "stack VM instruction " + std::to_string(program.instructions.size());
        if (!inst.isObject() || !detail::vm_name(inst["op"]) || inst.size() != 1u + inst.isMember("imm"))
            throw std::invalid_argument(where + ": expected op and optional imm");
        StackVmOperation operation{inst["op"].asString(), std::nullopt};
        if (inst.isMember("imm")) {
            const auto immediate = detail::json_integer(inst["imm"], json);
            if (!immediate || !std::in_range<std::int32_t>(*immediate))
                throw std::invalid_argument(where + ": imm must be a signed 32-bit integer");
            operation.immediate = static_cast<std::int32_t>(*immediate);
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
        if (returning && index + 1 != program.instructions.size())
            return invalid("vm.return", "return must be the final instruction", index);

        const auto &effect = vm::opcode_info(*bound);
        const auto pops = returning ? 1 : effect.inputs;
        if (instruction.pop != static_cast<std::size_t>(pops) ||
            instruction.push != static_cast<std::size_t>(effect.outputs))
            return invalid("vm.stack.effect", "declared stack effect disagrees with " + *instruction.semantics, index);
        const bool constant = *bound == vm::Opcode::Constant;
        if (constant != operation.immediate.has_value())
            return invalid("vm.immediate", constant ? "const requires imm" : "unexpected imm", index);

        vm::Instruction lowered;
        lowered.opcode = *bound;
        lowered.bits = 32;
        if (constant)
            lowered.index = module.constants.add(*operation.immediate);
        if (returning)
            lowered.argument_count = 1;
        function.code.emit(std::move(lowered));
    }
    const auto entry = module.add_function(std::move(function));
    return detail::check_vm_module<std::int32_t>(module, entry, step_budget,
                                                detail::max_vm_instructions, vm::StackVM{},
                                                detail::max_vm_instructions);
}

} // namespace dynamo
