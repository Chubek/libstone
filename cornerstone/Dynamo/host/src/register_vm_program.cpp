#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>

#include "json_integer.hpp"
#include "vm_program_json.hpp"
#include "vm_program_runtime.hpp"

#include <libvm/Dispatch.hpp>

#include <map>
#include <utility>

namespace dynamo {
namespace {

namespace vm = firestone::vm;
constexpr std::size_t max_registers = 1024;
constexpr std::size_t max_cells = 1024;
constexpr std::size_t max_functions = 32; // Including the entry.
constexpr std::size_t max_call_depth = 64;
constexpr std::size_t verify_budget = 32768;
constexpr auto memory_symbol = "$dynamo.memory";

std::optional<vm::Opcode> opcode(std::string_view semantics) {
    using enum vm::Opcode;
    if (semantics == "i64.const") return Constant;
    if (semantics == "i64.add.checked") return Add;
    if (semantics == "i64.sub.checked") return Sub;
    if (semantics == "eq") return Eq;
    if (semantics == "jump") return Jump;
    if (semantics == "branch") return Branch;
    if (semantics == "i64.return") return Return;
    if (semantics == "i64.cell.load") return GetField;
    if (semantics == "i64.cell.store") return SetField;
    if (semantics == "i64.call") return Call;
    return std::nullopt;
}

std::size_t read_index(const Json::Value &value, std::string_view json, const std::string &where) {
    const auto number = detail::require_json_integer(
        value, json, where, "expected a nonnegative index");
    if (!std::in_range<std::size_t>(number) ||
        static_cast<std::size_t>(number) == vm::no_index)
        detail::reject_input(detail::input_code::out_of_range, where + ": expected a nonnegative index");
    return static_cast<std::size_t>(number);
}

std::vector<std::size_t> read_indices(const Json::Value &value, std::string_view json,
                                      const std::string &where) {
    if (!value.isArray() || value.size() > detail::input_limit::arity)
        detail::reject_input(detail::input_code::malformed_arity,
                             where + ": expected an array of at most two indices");
    std::vector<std::size_t> indices;
    indices.reserve(value.size());
    for (const auto &index : value)
        indices.push_back(read_index(index, json, where));
    return indices;
}

std::vector<RegisterVmOperation> read_instructions(const Json::Value &instructions, std::string_view json) {
    if (!instructions.isArray() || instructions.size() > detail::max_vm_instructions)
        detail::reject_input(detail::input_code::too_large,
                             "expected at most 4096 register VM instructions");
    std::vector<RegisterVmOperation> result;
    result.reserve(instructions.size());
    for (const auto &item : instructions) {
        const auto where = "register VM instruction " + std::to_string(result.size());
        if (!item.isObject() || !detail::vm_name(item["op"]))
            detail::reject_input(detail::input_code::invalid_name,
                                 where + ": expected an object with an op name");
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
                inst.immediate = detail::require_json_integer(item[field], json, where + ".imm");
            } else if (field == "cell") {
                inst.cell = read_index(item[field], json, where + ".cell");
            } else if (field == "callee") {
                if (!detail::vm_name(item[field]))
                    detail::reject_input(detail::input_code::invalid_name,
                                         where + ".callee: expected a nonempty name without NUL");
                inst.callee = item[field].asString();
            } else if (field != "op") {
                detail::reject_input(detail::input_code::unknown_field,
                                     where + ": unexpected field " + field);
            }
        }
        result.push_back(std::move(inst));
    }
    return result;
}

struct SourceMap {
    std::vector<std::size_t> offsets, indices;
};

VmProgramDiagnostic diagnostic(const vm::Module &module, const std::vector<SourceMap> &maps,
                                std::string code, std::string message,
                                std::size_t function, std::size_t instruction) {
    VmProgramDiagnostic result{std::move(code), std::move(message), std::nullopt, std::nullopt};
    if (function < module.size()) {
        if (function != 0) result.function = module.function(function).name;
        if (instruction != vm::no_index)
            result.instruction = maps.at(function).indices.at(instruction);
    }
    return result;
}

RegisterVmResult check_module(const vm::Module &module, const RegisterVmProgram &program,
                              const std::vector<SourceMap> &maps, std::optional<std::size_t> budget) {
    RegisterVmResult result;
    for (const auto &failure : module.verify(verify_budget))
        result.diagnostics.push_back(diagnostic(module, maps, failure.code, failure.message,
                                                 failure.node, failure.instruction));
    if (!result.diagnostics.empty()) return result;
    if (!budget) return {VmProgramStatus::verified, {}, std::nullopt, std::nullopt};

    // A fresh typed Firestone object owns all cells. Its handle is only ever
    // materialized in a hidden register that source instructions cannot name.
    vm::Environment environment;
    if (!program.memory.empty()) {
        vm::MetaObject schema;
        schema.name = "dynamo.i64.cells";
        std::map<std::string, vm::Value> fields;
        for (std::size_t cell = 0; cell < program.memory.size(); ++cell) {
            const auto name = std::to_string(cell);
            schema.fields.emplace(name, vm::ValueKind::Integer);
            fields.emplace(name, program.memory[cell]);
        }
        const auto object = environment.create_object(std::move(schema), std::move(fields));
        environment.set_global(memory_symbol, object);
    }
    const vm::ExecutionLimits limits{*budget, program.call_depth, 0};
    try {
        vm::ExecutionState state;
        state.frames.push(vm::make_frame(module, 0, {}), limits.call_depth);
        std::size_t executed = 0;
        while (!state.complete() && executed < *budget) {
            const auto &frame = state.frames.top();
            const auto &map = maps.at(frame.function);
            const auto source = map.indices.at(frame.pc);
            const auto count = map.offsets[source + 1] - map.offsets[source];
            // Only memory accesses expand; each complete source instruction,
            // including calls and returns in every activation, costs one step.
            for (std::size_t part = 0; part < count; ++part)
                vm::step(module, environment, state, limits);
            ++executed;
        }
        if (!state.complete())
            return {VmProgramStatus::budget_exhausted, {}, std::nullopt, executed};
        return {VmProgramStatus::returned, {}, vm::require<std::int64_t>(*state.result), executed};
    } catch (const vm::VMError &error) {
        return {VmProgramStatus::trapped,
                {diagnostic(module, maps, error.code, error.what(),
                            error.position.function, error.position.instruction)},
                std::nullopt, std::nullopt};
    }
}

} // namespace

RegisterVmProgram parse_register_vm_program(std::string_view json) {
    const auto root = detail::read_vm_program(json, "dynamo.register-program.v1",
                                             {"memory", "functions", "call_depth"});
    RegisterVmProgram program{root["ir"].asString(), read_instructions(root["instructions"], json)};
    if (root.isMember("memory")) {
        const auto &memory = root["memory"];
        if (!memory.isArray() || memory.size() > max_cells)
            detail::reject_input(detail::input_code::too_large,
                                 "register VM memory must be an array of at most 1024 initialized i64 cells");
        for (const auto &value : memory) {
            const auto integer = detail::require_json_integer(
                value, json, "register VM memory",
                "register VM memory requires signed 64-bit JSON integers");
            program.memory.push_back(integer);
        }
    }
    if (root.isMember("call_depth")) {
        program.call_depth = read_index(root["call_depth"], json, "call_depth");
        if (program.call_depth == 0 || program.call_depth > max_call_depth)
            detail::reject_input(detail::input_code::out_of_range,
                                 "register VM call_depth must be in [1, 64]");
    }
    if (root.isMember("functions")) {
        const auto &functions = root["functions"];
        if (!functions.isArray() || functions.size() >= max_functions)
            detail::reject_input(detail::input_code::too_large,
                                 "register VM supports at most 31 additional functions");
        std::size_t total = program.instructions.size();
        for (const auto &function : functions) {
            if (!function.isObject() || function.size() != 2 || !detail::vm_name(function["name"]) ||
                !function.isMember("instructions"))
                detail::reject_input(detail::input_code::unknown_field,
                                     "register VM function requires only name and instructions");
            auto instructions = read_instructions(function["instructions"], json);
            total += instructions.size();
            if (total > detail::max_vm_instructions)
                detail::reject_input(detail::input_code::too_large,
                                     "register VM exceeds the cumulative limit of 4096 instructions");
            program.functions.push_back({function["name"].asString(), std::move(instructions)});
        }
    }
    return program;
}

RegisterVmResult check_register_vm_program(const Model &model, const RegisterVmProgram &program,
                                          std::optional<std::size_t> step_budget) {
    using enum vm::Opcode;
    const auto *profile = model.register_vm_profile();
    if (!profile || model.name() != program.ir)
        return detail::invalid_vm_program<std::int64_t>("vm.model", "program IR must match a register_vm model");
    auto invalid = [](std::string code, std::string message) {
        return detail::invalid_vm_program<std::int64_t>(std::move(code), std::move(message));
    };
    if (profile->register_count > max_registers || program.memory.size() > max_cells ||
        program.functions.size() >= max_functions || !program.call_depth || program.call_depth > max_call_depth)
        return invalid("vm.limit", "register VM supports 1024 registers, 1024 cells, 32 functions and call_depth in [1, 64]");

    std::map<std::string_view, std::optional<vm::Opcode>> declarations;
    for (const auto &name : profile->operations) declarations.emplace(name, std::nullopt);
    for (const auto &[name, semantics] : profile->semantics) declarations.at(name) = opcode(semantics);

    vm::Module module;
    std::vector<const std::vector<RegisterVmOperation> *> bodies{&program.instructions};
    std::map<std::string, std::size_t> callees{{program.ir, 0}};
    std::size_t total = program.instructions.size();
    for (const auto &function : program.functions) {
        if (function.name.empty() || function.name.find('\0') != std::string::npos ||
            !callees.emplace(function.name, bodies.size()).second)
            return invalid("vm.function", "function names must be nonempty, without NUL and unique including the entry IR name");
        // Subtract before adding to keep the C++ API's resource check overflow-safe.
        if (function.instructions.size() > detail::max_vm_instructions ||
            total > detail::max_vm_instructions - function.instructions.size())
            return invalid("vm.limit", "register VM exceeds the cumulative limit of 4096 instructions");
        total += function.instructions.size();
        bodies.push_back(&function.instructions);
    }
    if (total > detail::max_vm_instructions)
        return invalid("vm.limit", "register VM exceeds the cumulative limit of 4096 instructions");
    std::vector<SourceMap> maps(bodies.size());
    for (std::size_t f = 0; f < bodies.size(); ++f) {
        vm::Function function;
        function.name = f == 0 ? program.ir : program.functions[f - 1].name;
        function.model = vm::VMModel::Register;
        function.register_count = profile->register_count + 1; // Hidden object handle.
        function.signature.result = vm::ValueKind::Integer;
        const auto &body = *bodies[f];
        auto &map = maps[f];
        for (std::size_t index = 0; index < body.size(); ++index) {
            const auto &inst = body[index];
            auto reject = [&](std::string code, std::string message) {
                auto result = detail::invalid_vm_program<std::int64_t>(std::move(code), std::move(message), index);
                if (f != 0) result.diagnostics.front().function = function.name;
                return result;
            };
            const auto found = declarations.find(inst.op);
            if (found == declarations.end()) return reject("vm.opcode", "instruction is not declared: " + inst.op);
            if (!found->second) return reject("vm.semantics", "instruction has no supported semantics: " + inst.op);
            const auto bound = *found->second;
            const bool memory = bound == GetField || bound == SetField;
            const bool call = bound == Call;
            const auto arity = bound == Return || bound == SetField ? 1 :
                               bound == GetField || call ? 0 : vm::opcode_info(bound).inputs;
            if (inst.arguments.size() != static_cast<std::size_t>(arity))
                return reject("vm.arity", "unexpected number of source registers");
            const bool constant = bound == Constant;
            if (constant != inst.immediate.has_value())
                return reject("vm.immediate", constant ? "const requires imm" : "unexpected imm");
            if (memory != inst.cell.has_value())
                return reject("vm.cell", memory ? "memory access requires cell" : "unexpected cell");
            if (memory && *inst.cell >= program.memory.size())
                return reject("vm.cell", "cell is outside the explicitly initialized memory");
            if (call != inst.callee.has_value())
                return reject("vm.call", call ? "call requires callee" : "unexpected callee");
            if (call && !callees.contains(*inst.callee))
                return reject("vm.call", "unknown internal callee: " + *inst.callee);
            const std::size_t target_count = bound == Branch ? 2 : bound == Jump ? 1 : 0;
            if (inst.targets.size() != target_count)
                return reject("vm.target", "unexpected number of control targets");
            if (inst.destination && *inst.destination >= profile->register_count)
                return reject("vm.register", "unknown destination register");
            for (auto reg : inst.arguments)
                if (reg >= profile->register_count) return reject("vm.register", "unknown operand register");
            for (auto target : inst.targets)
                if (target >= body.size()) return reject("vm.target", "target is outside the function");

            map.offsets.push_back(function.code.size());
            if (memory) {
                vm::Instruction handle;
                handle.opcode = GetGlobal;
                handle.destination = profile->register_count;
                handle.symbol = memory_symbol;
                function.code.emit(std::move(handle));
            }
            vm::Instruction lowered;
            lowered.opcode = bound;
            lowered.destination = inst.destination.value_or(vm::no_index);
            lowered.operands = inst.arguments;
            if (memory) {
                lowered.operands.insert(lowered.operands.begin(), profile->register_count);
                lowered.symbol = std::to_string(*inst.cell);
            }
            if (constant) lowered.index = module.constants.add(*inst.immediate);
            if (call) lowered.index = callees.at(*inst.callee);
            if (bound == Return) lowered.argument_count = 1;
            if (target_count != 0) lowered.target = inst.targets[0];
            if (target_count == 2) lowered.alternate = inst.targets[1];
            function.code.emit(std::move(lowered));
            map.indices.resize(function.code.size(), index);
        }
        map.offsets.push_back(function.code.size());
        for (std::size_t pc = 0; pc < function.code.size(); ++pc) {
            auto &inst = function.code.at(pc);
            if (inst.target != vm::no_index) inst.target = map.offsets[inst.target];
            if (inst.alternate != vm::no_index) inst.alternate = map.offsets[inst.alternate];
        }
        module.add_function(std::move(function));
    }
    return check_module(module, program, maps, step_budget);
}

} // namespace dynamo
