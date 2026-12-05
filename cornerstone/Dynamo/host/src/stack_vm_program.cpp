#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include "json_integer.hpp"
#include "vm_program_json.hpp"
#include "vm_program_runtime.hpp"

#include <libvm/Dispatch.hpp>

#include <map>
#include <stdexcept>
#include <string>
#include <utility>

namespace dynamo {
namespace {

namespace vm = firestone::vm;
constexpr std::size_t max_cells = 1024;
constexpr std::size_t max_functions = 32; // Including the entry.
constexpr std::size_t max_call_depth = 64;
// Each source instruction expands to at most three Firestone instructions.
constexpr std::size_t verify_budget = 32768;
constexpr auto memory_symbol = "$dynamo.stack-memory";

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
    if (semantics == "i32.cell.load") return GetField;
    if (semantics == "i32.cell.store") return SetField;
    if (semantics == "i32.call") return Call;
    return std::nullopt;
}

// The source-level stack effect of a binding. Firestone's opcode table cannot
// describe the three operations whose lowering hides an object handle or whose
// operand count is signature-dependent.
struct Effect {
    std::size_t pop, push;
};

Effect source_effect(vm::Opcode bound) {
    using enum vm::Opcode;
    if (bound == Return) return {1, 0};
    if (bound == GetField) return {0, 1};
    if (bound == SetField) return {1, 0};
    if (bound == Call) return {0, 1};
    const auto &info = vm::opcode_info(bound);
    return {static_cast<std::size_t>(info.inputs), static_cast<std::size_t>(info.outputs)};
}

StackVmResult invalid(std::string code, std::string message,
                      std::optional<std::size_t> index = std::nullopt,
                      std::optional<std::string> function = std::nullopt) {
    auto result = detail::invalid_vm_program<std::int32_t>(std::move(code), std::move(message), index);
    result.diagnostics.front().function = std::move(function);
    return result;
}

std::size_t read_index(const Json::Value &value, std::string_view json, const std::string &where) {
    const auto number = detail::require_json_integer(
        value, json, where, "expected a nonnegative index");
    if (!std::in_range<std::size_t>(number) ||
        static_cast<std::size_t>(number) == vm::no_index)
        detail::reject_input(detail::input_code::out_of_range, where + ": expected a nonnegative index");
    return static_cast<std::size_t>(number);
}

std::vector<StackVmOperation> read_instructions(const Json::Value &instructions, std::string_view json) {
    if (!instructions.isArray() || instructions.size() > detail::max_vm_instructions)
        detail::reject_input(detail::input_code::too_large,
                             "expected at most 4096 stack VM instructions");
    std::vector<StackVmOperation> result;
    result.reserve(instructions.size());
    for (const auto &item : instructions) {
        const auto where = "stack VM instruction " + std::to_string(result.size());
        if (!item.isObject() || !detail::vm_name(item["op"]))
            detail::reject_input(detail::input_code::invalid_name,
                                 where + ": expected an object with an op name");
        StackVmOperation operation{item["op"].asString(), std::nullopt, {}, std::nullopt, std::nullopt};
        for (const auto &field : item.getMemberNames()) {
            if (field == "imm") {
                const auto immediate = detail::require_json_integer(
                    item[field], json, where, "imm must be a signed 32-bit integer");
                if (!std::in_range<std::int32_t>(immediate))
                    detail::reject_input(detail::input_code::invalid_width,
                                         where + ": imm must be a signed 32-bit integer");
                operation.immediate = static_cast<std::int32_t>(immediate);
            } else if (field == "targets") {
                const auto &targets = item[field];
                if (!targets.isArray() || targets.empty() || targets.size() > 2)
                    detail::reject_input(detail::input_code::malformed_arity,
                                         where + ": targets must contain one or two indices");
                for (const auto &target : targets) {
                    const auto index = detail::require_json_integer(
                        target, json, where, "target must be a signed 32-bit integer");
                    if (index < 0 || index >= static_cast<std::int64_t>(detail::max_vm_instructions))
                        detail::reject_input(detail::input_code::out_of_range,
                                             where + ": target must be an integer in [0, 4095]");
                    operation.targets.push_back(static_cast<std::size_t>(index));
                }
            } else if (field == "cell") {
                operation.cell = read_index(item[field], json, where + ".cell");
            } else if (field == "callee") {
                if (!detail::vm_name(item[field]))
                    detail::reject_input(detail::input_code::invalid_name,
                                         where + ".callee: expected a nonempty name without NUL");
                operation.callee = item[field].asString();
            } else if (field != "op") {
                detail::reject_input(detail::input_code::unknown_field,
                                     where + ": unexpected field " + field);
            }
        }
        result.push_back(std::move(operation));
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

StackVmResult check_module(const vm::Module &module, const StackVmProgram &program,
                           const std::vector<SourceMap> &maps, std::optional<std::size_t> budget) {
    StackVmResult result;
    for (const auto &failure : module.verify(verify_budget))
        result.diagnostics.push_back(diagnostic(module, maps, failure.code, failure.message,
                                                 failure.node, failure.instruction));
    if (!result.diagnostics.empty()) return result;
    if (!budget) return {VmProgramStatus::verified, {}, std::nullopt, std::nullopt};

    // A fresh typed Firestone object owns every cell. Its handle is pushed by
    // a hidden GetGlobal immediately before a field access and is never named
    // by a source instruction.
    vm::Environment environment;
    if (!program.memory.empty()) {
        vm::MetaObject schema;
        schema.name = "dynamo.i32.cells";
        std::map<std::string, vm::Value> fields;
        for (std::size_t cell = 0; cell < program.memory.size(); ++cell) {
            const auto name = std::to_string(cell);
            schema.fields.emplace(name, vm::ValueKind::Integer);
            fields.emplace(name, program.memory[cell]);
        }
        const auto object = environment.create_object(std::move(schema), std::move(fields));
        environment.set_global(memory_symbol, object);
    }
    const vm::ExecutionLimits limits{*budget, program.call_depth, detail::max_vm_instructions + 1};
    try {
        vm::ExecutionState state;
        state.frames.push(vm::make_frame(module, 0, {}), limits.call_depth);
        std::size_t executed = 0;
        while (!state.complete() && executed < *budget) {
            const auto &frame = state.frames.top();
            const auto &map = maps.at(frame.function);
            const auto source = map.indices.at(frame.pc);
            const auto count = map.offsets[source + 1] - map.offsets[source];
            // Only memory accesses and branches expand into several Firestone
            // instructions; each complete source instruction, including calls
            // and returns in every activation, costs one step.
            for (std::size_t part = 0; part < count; ++part)
                vm::step(module, environment, state, limits);
            ++executed;
        }
        if (!state.complete())
            return {VmProgramStatus::budget_exhausted, {}, std::nullopt, executed};
        const auto value = vm::require<std::int64_t>(*state.result);
        return {VmProgramStatus::returned, {}, static_cast<std::int32_t>(value), executed};
    } catch (const vm::VMError &error) {
        return {VmProgramStatus::trapped,
                {diagnostic(module, maps, error.code, error.what(),
                            error.position.function, error.position.instruction)},
                std::nullopt, std::nullopt};
    }
}

} // namespace

StackVmProgram parse_stack_vm_program(std::string_view json) {
    const auto root = detail::read_vm_program(json, "dynamo.stack-program.v1",
                                             {"memory", "functions", "call_depth"});
    StackVmProgram program{root["ir"].asString(), read_instructions(root["instructions"], json)};
    if (root.isMember("memory")) {
        const auto &memory = root["memory"];
        if (!memory.isArray() || memory.size() > max_cells)
            detail::reject_input(detail::input_code::too_large,
                                 "stack VM memory must be an array of at most 1024 initialized i32 cells");
        for (const auto &value : memory) {
            const auto integer = detail::require_json_integer(
                value, json, "stack VM memory",
                "stack VM memory requires signed 32-bit JSON integers");
            if (!std::in_range<std::int32_t>(integer))
                detail::reject_input(detail::input_code::invalid_width,
                                     "stack VM memory requires signed 32-bit JSON integers");
            program.memory.push_back(static_cast<std::int32_t>(integer));
        }
    }
    if (root.isMember("call_depth")) {
        program.call_depth = read_index(root["call_depth"], json, "call_depth");
        if (program.call_depth == 0 || program.call_depth > max_call_depth)
            detail::reject_input(detail::input_code::out_of_range,
                                 "stack VM call_depth must be in [1, 64]");
    }
    if (root.isMember("functions")) {
        const auto &functions = root["functions"];
        if (!functions.isArray() || functions.size() >= max_functions)
            detail::reject_input(detail::input_code::too_large,
                                 "stack VM supports at most 31 additional functions");
        std::size_t total = program.instructions.size();
        for (const auto &function : functions) {
            if (!function.isObject() || function.size() != 2 || !detail::vm_name(function["name"]) ||
                !function.isMember("instructions"))
                detail::reject_input(detail::input_code::unknown_field,
                                     "stack VM function requires only name and instructions");
            auto instructions = read_instructions(function["instructions"], json);
            total += instructions.size();
            if (total > detail::max_vm_instructions)
                detail::reject_input(detail::input_code::too_large,
                                     "stack VM exceeds the cumulative limit of 4096 instructions");
            program.functions.push_back({function["name"].asString(), std::move(instructions)});
        }
    }
    return program;
}

StackVmResult check_stack_vm_program(const Model &model, const StackVmProgram &program,
                                    std::optional<std::size_t> step_budget) {
    using enum vm::Opcode;
    const auto *profile = model.stack_vm_profile();
    if (!profile || model.name() != program.ir)
        return invalid("vm.model", "program IR must match a stack_vm model");
    if (program.instructions.size() > detail::max_vm_instructions || program.memory.size() > max_cells ||
        program.functions.size() >= max_functions || !program.call_depth || program.call_depth > max_call_depth)
        return invalid("vm.limit", "stack VM supports 4096 instructions, 1024 cells, 32 functions and call_depth in [1, 64]");

    struct Declaration {
        std::optional<vm::Opcode> bound;
        const StackVmInstruction *source;
    };
    std::map<std::string_view, Declaration> declarations;
    for (const auto &instruction : profile->instructions)
        declarations.emplace(instruction.name,
                             Declaration{instruction.semantics ? opcode(*instruction.semantics)
                                                              : std::nullopt,
                                         &instruction});

    vm::Module module;
    std::vector<const std::vector<StackVmOperation> *> bodies{&program.instructions};
    std::map<std::string, std::size_t> callees{{program.ir, 0}};
    std::size_t total = program.instructions.size();
    for (const auto &function : program.functions) {
        if (function.name.empty() || function.name.find('\0') != std::string::npos ||
            !callees.emplace(function.name, bodies.size()).second)
            return invalid("vm.function", "function names must be nonempty, without NUL and unique including the entry IR name");
        if (function.instructions.size() > detail::max_vm_instructions ||
            total > detail::max_vm_instructions - function.instructions.size())
            return invalid("vm.limit", "stack VM exceeds the cumulative limit of 4096 instructions");
        total += function.instructions.size();
        bodies.push_back(&function.instructions);
    }
    std::vector<SourceMap> maps(bodies.size());
    for (std::size_t f = 0; f < bodies.size(); ++f) {
        vm::Function function;
        function.name = f == 0 ? program.ir : program.functions[f - 1].name;
        function.model = vm::VMModel::Stack;
        function.signature.result = vm::ValueKind::Integer;
        const auto &body = *bodies[f];
        auto &map = maps[f];
        for (std::size_t index = 0; index < body.size(); ++index) {
            const auto &operation = body[index];
            const auto reject = [&](std::string code, std::string message) {
                return invalid(std::move(code), std::move(message), index,
                               f == 0 ? std::nullopt : std::optional{function.name});
            };
            const auto declaration = declarations.find(operation.op);
            if (declaration == declarations.end())
                return reject("vm.opcode", "instruction is not declared: " + operation.op);
            const auto &declared = declaration->second;
            if (!declared.bound)
                return reject("vm.semantics", "instruction has no supported semantics: " + operation.op);
            const auto bound = *declared.bound;
            const auto effect = source_effect(bound);
            const bool memory = bound == GetField || bound == SetField;
            const bool call = bound == Call;
            const bool returning = bound == Return;
            const bool branching = bound == Branch;
            const bool constant = bound == Constant;
            const std::size_t target_count = branching ? 2 : bound == Jump ? 1 : 0;
            // The declared effect is checked against the source contract, not
            // against the expanded Firestone group.
            if (declared.source->pop != effect.pop || declared.source->push != effect.push)
                return reject("vm.stack.effect", "declared stack effect disagrees with the bound semantics");
            if (constant != operation.immediate.has_value())
                return reject("vm.immediate", constant ? "const requires imm" : "unexpected imm");
            if (memory != operation.cell.has_value())
                return reject("vm.cell", memory ? "memory access requires cell" : "unexpected cell");
            if (memory && *operation.cell >= program.memory.size())
                return reject("vm.cell", "cell is outside the explicitly initialized memory");
            if (call != operation.callee.has_value())
                return reject("vm.call", call ? "call requires callee" : "unexpected callee");
            if (call && !callees.contains(*operation.callee))
                return reject("vm.call", "unknown internal callee: " + *operation.callee);
            if (operation.targets.size() != target_count)
                return reject("vm.target", "unexpected number of control targets");
            for (auto target : operation.targets)
                if (target >= body.size())
                    return reject("vm.target", "target is outside the function");

            map.offsets.push_back(function.code.size());
            if (branching) {
                vm::Instruction zero;
                zero.opcode = Constant;
                zero.bits = 32;
                zero.index = module.constants.add(std::int32_t{0});
                function.code.emit(std::move(zero));
                vm::Instruction comparison;
                comparison.opcode = *declared.source->semantics == "i32.branchz" ? Eq : Ne;
                comparison.bits = 32;
                function.code.emit(std::move(comparison));
            }
            if (memory) {
                vm::Instruction handle;
                handle.opcode = GetGlobal;
                handle.bits = 32;
                handle.symbol = memory_symbol;
                function.code.emit(std::move(handle));
                if (bound == SetField) {
                    // SetField expects [object, value]; the value is already on
                    // the source stack, so put the hidden handle beneath it.
                    vm::Instruction exchange;
                    exchange.opcode = Swap;
                    exchange.bits = 32;
                    function.code.emit(std::move(exchange));
                }
            }
            vm::Instruction lowered;
            lowered.opcode = bound;
            lowered.bits = 32;
            if (constant)
                lowered.index = module.constants.add(*operation.immediate);
            if (returning)
                lowered.argument_count = 1;
            if (call) {
                lowered.index = callees.at(*operation.callee);
                lowered.argument_count = 0;
            }
            if (memory)
                lowered.symbol = std::to_string(*operation.cell);
            if (target_count != 0)
                lowered.target = operation.targets[0];
            if (branching)
                lowered.alternate = operation.targets[1];
            function.code.emit(std::move(lowered));
            map.indices.resize(function.code.size(), index);
        }
        map.offsets.push_back(function.code.size());
        for (std::size_t pc = 0; pc < function.code.size(); ++pc) {
            auto &instruction = function.code.at(pc);
            if (instruction.target != vm::no_index)
                instruction.target = map.offsets[instruction.target];
            if (instruction.alternate != vm::no_index)
                instruction.alternate = map.offsets[instruction.alternate];
        }
        module.add_function(std::move(function));
    }
    return check_module(module, program, maps, step_budget);
}

} // namespace dynamo
