#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>

#include "json_integer.hpp"
#include "vm_program_json.hpp"
#include "vm_program_runtime.hpp"

#include <libvm/RegisterVM.hpp>

#include <map>
#include <utility>

namespace dynamo {
namespace {

namespace vm = firestone::vm;
constexpr std::size_t max_registers = 1024;
constexpr std::size_t verify_budget = 32768;

std::optional<vm::Opcode> opcode(std::string_view semantics) {
    using enum vm::Opcode;
    if (semantics == "i64.const") return Constant;
    if (semantics == "i64.add.checked") return Add;
    if (semantics == "i64.sub.checked") return Sub;
    if (semantics == "eq") return Eq;
    if (semantics == "jump") return Jump;
    if (semantics == "branch") return Branch;
    if (semantics == "i64.return") return Return;
    return std::nullopt;
}

std::size_t read_index(const Json::Value &value, std::string_view json, const std::string &where) {
    const auto number = detail::json_integer(value, json);
    if (!number || !std::in_range<std::size_t>(*number) ||
        static_cast<std::size_t>(*number) == vm::no_index)
        throw std::invalid_argument(where + ": expected a nonnegative index");
    return static_cast<std::size_t>(*number);
}

std::vector<std::size_t> read_indices(const Json::Value &value, std::string_view json,
                                      const std::string &where) {
    if (!value.isArray() || value.size() > 2)
        throw std::invalid_argument(where + ": expected an array of at most two indices");
    std::vector<std::size_t> indices;
    for (const auto &index : value)
        indices.push_back(read_index(index, json, where));
    return indices;
}

} // namespace

RegisterVmProgram parse_register_vm_program(std::string_view json) {
    const auto root = detail::read_vm_program(json, "dynamo.register-program.v1");
    const auto &instructions = root["instructions"];
    RegisterVmProgram program{root["ir"].asString(), {}};
    program.instructions.reserve(instructions.size());
    for (const auto &item : instructions) {
        const auto where = "register VM instruction " + std::to_string(program.instructions.size());
        if (!item.isObject() || !detail::vm_name(item["op"]))
            throw std::invalid_argument(where + ": expected an object with an op name");
        RegisterVmOperation inst;
        inst.op = item["op"].asString();
        for (const auto &field : item.getMemberNames()) {
            if (field == "dst") {
                inst.destination = read_index(item[field], json, where + ".dst");
            } else if (field == "args") {
                inst.arguments = read_indices(item[field], json, where + ".args");
            } else if (field == "targets") {
                inst.targets = read_indices(item[field], json, where + ".targets");
            } else if (field == "imm") {
                inst.immediate = detail::json_integer(item[field], json);
                if (!inst.immediate)
                    throw std::invalid_argument(where + ".imm: expected a signed 64-bit JSON integer");
            } else if (field != "op") {
                throw std::invalid_argument(where + ": unexpected field " + field);
            }
        }
        program.instructions.push_back(std::move(inst));
    }
    return program;
}

RegisterVmResult check_register_vm_program(const Model &model, const RegisterVmProgram &program,
                                          std::optional<std::size_t> step_budget) {
    using enum vm::Opcode;
    const auto *profile = model.register_vm_profile();
    if (!profile || model.name() != program.ir)
        return detail::invalid_vm_program<std::int64_t>("vm.model",
                                                         "program IR must match a register_vm model");
    if (profile->register_count > max_registers || program.instructions.size() > detail::max_vm_instructions)
        return detail::invalid_vm_program<std::int64_t>("vm.limit",
                                                         "register VM programs support at most 1024 registers and 4096 instructions");

    std::map<std::string_view, std::optional<vm::Opcode>> declarations;
    for (const auto &name : profile->operations)
        declarations.emplace(name, std::nullopt);
    for (const auto &[name, semantics] : profile->semantics)
        declarations.at(name) = opcode(semantics);

    vm::Module module;
    vm::Function function;
    function.name = program.ir;
    function.model = vm::VMModel::Register;
    function.register_count = profile->register_count;
    function.signature.result = vm::ValueKind::Integer;
    for (std::size_t index = 0; index < program.instructions.size(); ++index) {
        const auto &inst = program.instructions[index];
        auto invalid = [index](std::string code, std::string message) {
            return detail::invalid_vm_program<std::int64_t>(std::move(code), std::move(message), index);
        };
        const auto found = declarations.find(inst.op);
        if (found == declarations.end())
            return invalid("vm.opcode", "instruction is not declared: " + inst.op);
        if (!found->second)
            return invalid("vm.semantics", "instruction has no supported semantics: " + inst.op);
        const auto bound = *found->second;
        const auto arity = bound == Return ? 1 : vm::opcode_info(bound).inputs;
        if (inst.arguments.size() != static_cast<std::size_t>(arity))
            return invalid("vm.arity", "unexpected number of source registers");
        const bool constant = bound == Constant;
        if (constant != inst.immediate.has_value())
            return invalid("vm.immediate", constant ? "const requires imm" : "unexpected imm");
        const std::size_t target_count = bound == Branch ? 2 : bound == Jump ? 1 : 0;
        if (inst.targets.size() != target_count)
            return invalid("vm.target", "unexpected number of control targets");
        // Check before converting optionals to Firestone's absent-field sentinel.
        if (inst.destination && *inst.destination >= profile->register_count)
            return invalid("vm.register", "unknown destination register");
        for (auto target : inst.targets) {
            if (target >= program.instructions.size())
                return invalid("vm.target", "target is outside the program");
        }

        vm::Instruction lowered;
        lowered.opcode = bound;
        lowered.destination = inst.destination.value_or(vm::no_index);
        lowered.operands = inst.arguments;
        if (constant)
            lowered.index = module.constants.add(*inst.immediate);
        if (bound == Return)
            lowered.argument_count = 1;
        if (target_count != 0)
            lowered.target = inst.targets[0];
        if (target_count == 2)
            lowered.alternate = inst.targets[1];
        function.code.emit(std::move(lowered));
    }
    const auto entry = module.add_function(std::move(function));
    return detail::check_vm_module<std::int64_t>(module, entry, step_budget, 0,
                                                vm::RegisterVM{}, verify_budget);
}

} // namespace dynamo
