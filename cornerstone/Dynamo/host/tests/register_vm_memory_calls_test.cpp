#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>
#include <dynamo/register_vm_lift.hpp>
#include <dynamo/stack_vm.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace {
using namespace dynamo;
namespace fs = std::filesystem;

void check(bool condition, const char *description) {
    if (!condition) throw std::runtime_error(description);
}
Source read(const fs::path &path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot read " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), {}}};
}
void expect(const Model &model, const RegisterVmProgram &program, VmProgramStatus status,
            std::string_view code, std::optional<std::size_t> index = {},
            std::optional<std::string> function = {}, std::size_t budget = 100) {
    const auto result = check_register_vm_program(model, program, budget);
    check(result.status == status && !result.value && !result.steps, "failure released value/steps or wrong status");
    for (const auto &d : result.diagnostics)
        if (d.code == code && d.instruction == index && d.function == function) return;
    throw std::runtime_error("missing positioned diagnostic: " + std::string(code));
}
void returned(const Model &model, const RegisterVmProgram &program, std::int64_t value, std::size_t steps) {
    const auto result = check_register_vm_program(model, program, steps);
    check(result.status == VmProgramStatus::returned && result.value == value && result.steps == steps &&
          result.diagnostics.empty(), "wrong result or source instruction count");
}
void parse_reject(std::string_view json) {
    try { parse_register_vm_program(json); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("malformed extension accepted");
}

void run(const fs::path &example) {
    const auto model = build({"cellvm", "register_vm", read(example / "facets/ir.cellvm.lua"), {}});
    const auto source = parse_register_vm_program(read(example / "contracts/register-program.json").text);
    check(source.memory == std::vector<std::int64_t>{40} && source.functions.size() == 2 &&
          source.call_depth == 3, "extension fields were not parsed");
    check(check_register_vm_program(model, source).status == VmProgramStatus::verified,
          "memory/call fixture failed structural verification");
    returned(model, source, 82, 13);
    returned(model, source, 82, 13); // Every invocation owns fresh memory.
    for (std::size_t steps = 0; steps < 13; ++steps) {
        const auto result = check_register_vm_program(model, source, steps);
        check(result.status == VmProgramStatus::budget_exhausted && result.steps == steps && !result.value &&
              result.diagnostics.empty(), "budget must cover all activations and complete source accesses");
    }
    auto program = source;
    program.instructions[3].arguments = {0, 2};
    returned(model, program, 140, 13); // Callee r0 did not overwrite caller r0=99.
    program = source;
    program.call_depth = 1;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 1);
    program.call_depth = 2;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 4, "increment");
    program = source;
    program.functions[0].instructions[0].cell = 1;
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0, "increment");
    program = source;
    program.memory.clear();
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 2);
    program = source;
    program.instructions[0].cell = 0;
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0);
    program = source;
    program.instructions[1].callee.reset();
    expect(model, program, VmProgramStatus::invalid, "vm.call", 1);
    program = source;
    program.instructions[0].callee = "read";
    expect(model, program, VmProgramStatus::invalid, "vm.call", 0);
    program = source;
    program.instructions[1].callee = "native_or_missing";
    expect(model, program, VmProgramStatus::invalid, "vm.call", 1);
    program = source;
    program.instructions[1].arguments = {0};
    expect(model, program, VmProgramStatus::invalid, "vm.arity", 1);
    program = source;
    program.instructions[1].destination.reset();
    expect(model, program, VmProgramStatus::invalid, "vm.result", 1);
    program = source;
    program.functions[1].instructions[1].arguments = {};
    expect(model, program, VmProgramStatus::invalid, "vm.arity", 1, "read");
    program = source;
    program.functions[1].instructions[1].arguments = {7};
    expect(model, program, VmProgramStatus::invalid, "vm.uninitialized", 1, "read");
    program = source;
    program.functions[1].instructions.pop_back();
    expect(model, program, VmProgramStatus::invalid, "vm.target", 0, "read");
    program = source;
    program.functions[1].instructions.clear();
    expect(model, program, VmProgramStatus::invalid, "vm.code", {}, "read");
    program = source;
    program.functions[1].instructions[0].destination = 8;
    expect(model, program, VmProgramStatus::invalid, "vm.register", 0, "read");
    program = source;
    program.instructions[3].arguments[0] = 8;
    expect(model, program, VmProgramStatus::invalid, "vm.register", 3);
    program = source;
    program.functions[1].name = "increment";
    expect(model, program, VmProgramStatus::invalid, "vm.function");
    program.functions[1].name = "cellvm";
    expect(model, program, VmProgramStatus::invalid, "vm.function");
    program.functions[1].name = std::string("bad\0name", 8);
    expect(model, program, VmProgramStatus::invalid, "vm.function");
    program = source;
    program.call_depth = 0;
    expect(model, program, VmProgramStatus::invalid, "vm.limit");
    program.call_depth = 65;
    expect(model, program, VmProgramStatus::invalid, "vm.limit");
    program = source;
    program.memory.resize(1025);
    expect(model, program, VmProgramStatus::invalid, "vm.limit");
    program = source;
    program.functions.resize(32);
    expect(model, program, VmProgramStatus::invalid, "vm.limit");
    program = source;
    program.functions[0].instructions.resize(4096);
    expect(model, program, VmProgramStatus::invalid, "vm.limit");
    program = source;
    program.memory[0] = std::numeric_limits<std::int64_t>::max();
    expect(model, program, VmProgramStatus::trapped, "vm.overflow", 2, "increment");

    // Typed cells reject Boolean stores at the source instruction, while
    // structural verification alone does not assert runtime kind safety.
    program = parse_register_vm_program(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm",
      "memory":[0],"instructions":[{"op":"const","dst":0,"imm":1},
      {"op":"eq","dst":1,"args":[0,0]},{"op":"store","cell":0,"args":[1]},
      {"op":"ret","args":[0]}]})");
    check(check_register_vm_program(model, program).status == VmProgramStatus::verified, "runtime type should not be proved");
    expect(model, program, VmProgramStatus::trapped, "vm.type", 2);
    program.instructions[2] = {"ret", {}, {1}, {}, {}};
    program.instructions.resize(3);
    expect(model, program, VmProgramStatus::trapped, "vm.type", 2);

    // Both ends of the fixed cell array and signed initialization range.
    program = parse_register_vm_program(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm",
      "memory":[-9223372036854775808,9223372036854775807],
      "instructions":[{"op":"load","dst":0,"cell":0},{"op":"ret","args":[0]}]})");
    returned(model, program, std::numeric_limits<std::int64_t>::min(), 2);
    program.memory.resize(1024, 17);
    program.instructions[0].cell = 1023;
    returned(model, program, 17, 2);
    program.instructions[0].cell = std::numeric_limits<std::size_t>::max();
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0);

    // Recursion terminates through shared cells; jumps remain relative to each
    // source function despite memory operations expanding in the backend.
    program = parse_register_vm_program(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm",
      "memory":[2],"call_depth":4,
      "instructions":[{"op":"call","dst":0,"callee":"recur"},{"op":"ret","args":[0]}],
      "functions":[{"name":"recur","instructions":[
        {"op":"load","dst":0,"cell":0},{"op":"const","dst":1,"imm":0},
        {"op":"eq","dst":2,"args":[0,1]},{"op":"branch","args":[2],"targets":[9,4]},
        {"op":"const","dst":1,"imm":1},{"op":"sub","dst":0,"args":[0,1]},
        {"op":"store","cell":0,"args":[0]},{"op":"call","dst":0,"callee":"recur"},
        {"op":"ret","args":[0]},{"op":"ret","args":[0]}]}]})");
    returned(model, program, 0, 25);
    program.call_depth = 3;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 7, "recur");
    program = parse_register_vm_program(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm",
      "call_depth":64,"instructions":[{"op":"call","dst":0,"callee":"cellvm"},{"op":"ret","args":[0]}]})");
    const auto limited = check_register_vm_program(model, program, 63);
    check(limited.status == VmProgramStatus::budget_exhausted && limited.steps == 63 && !limited.value,
          "recursive calls escaped global budget");
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 0, {}, 64);

    // The full 32-function allowance includes entry; forward call chains at
    // the exact depth boundary must succeed, and one fewer activation traps.
    program = {"cellvm", {{"call", 0, {}, {}, {}, {}, "f0"}, {"ret", {}, {0}, {}, {}}}};
    program.call_depth = 32;
    for (std::size_t f = 0; f < 31; ++f) {
        RegisterVmFunction function{"f" + std::to_string(f), {{"ret", {}, {0}, {}, {}}}};
        RegisterVmOperation first;
        first.destination = 0;
        if (f == 30) { first.op = "const"; first.immediate = 42; }
        else { first.op = "call"; first.callee = "f" + std::to_string(f + 1); }
        function.instructions.insert(function.instructions.begin(), std::move(first));
        program.functions.push_back(std::move(function));
    }
    returned(model, program, 42, 64);
    program.call_depth = 31;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 0, "f29");

    program = {"cellvm", std::vector<RegisterVmOperation>(4095, {"const", 0, {}, 7, {}})};
    program.instructions.push_back({"ret", {}, {0}, {}, {}});
    returned(model, program, 7, 4096);
    program.instructions.push_back({"ret", {}, {0}, {}, {}});
    expect(model, program, VmProgramStatus::invalid, "vm.limit");

    // Unused functions are verified too; cross-function branches are refused.
    program = source;
    program.instructions = {{"const", 0, {}, 0, {}}, {"ret", {}, {0}, {}, {}}};
    program.functions[1].instructions[0].cell = 999;
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0, "read");
    program = source;
    program.functions[1].instructions[0] = {"jump", {}, {}, {}, {2}};
    expect(model, program, VmProgramStatus::invalid, "vm.target", 0, "read");

    const auto ssa = build({"cellvm", "graphical", {"ssa.lua", "return {name='cellvm',kind='graphical'}"}, {}});
    for (const auto &candidate : {source, program}) {
        const auto result = lift_register_vm_program(model, candidate, ssa);
        check(!result.program && !result.checked_return, "memory/calls were lifted to SSA");
    }
    auto lift = lift_register_vm_program(model, source, ssa);
    check(lift.status == RegisterVmLiftStatus::refused && lift.diagnostics[0].code == "lift.unsupported" &&
          lift.diagnostics[0].instruction == 1, "call lift must be refused at the source offset");
    program = parse_register_vm_program(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm",
      "memory":[9],"instructions":[
        {"op":"load","cell":0,"dst":0},
        {"op":"const","imm":9,"dst":1},
        {"op":"eq","args":[0,1],"dst":2},
        {"op":"branch","args":[2],"targets":[4,6]},
        {"op":"store","cell":0,"args":[1]},
        {"op":"jump","targets":[6]},
        {"op":"load","cell":0,"dst":3},
        {"op":"ret","args":[3]}]})");
    // Both arms are reachable in the CFG. Only one writes the private cell.
    program.instructions[1].immediate = 11;
    lift = lift_register_vm_program(model, program, ssa);
    check(lift.status == RegisterVmLiftStatus::lifted && lift.checked_return == 9 &&
          lift.program->blocks.back().instructions[0].op == "phi",
          "unmodified private cell must flow through the join");
    program.instructions[2].arguments = {0, 0};
    lift = lift_register_vm_program(model, program, ssa);
    check(lift.status == RegisterVmLiftStatus::lifted && lift.checked_return == 11,
          "written private cell must flow through the join");
    program = parse_register_vm_program(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm",
      "instructions":[{"op":"call","dst":0,"callee":"cellvm"},{"op":"ret","args":[0]}]})");
    lift = lift_register_vm_program(model, program, ssa);
    check(lift.status == RegisterVmLiftStatus::refused && lift.diagnostics[0].code == "lift.unsupported",
          "entry self-call without memory/functions must be refused by lifter");

    for (const auto extension : {R"("memory":null)", R"("memory":[null])", R"("memory":[true])",
          R"("memory":[1.0])", R"("memory":[9223372036854775808])", R"("functions":{})",
          R"("functions":[{"name":"f","instructions":[],"extra":0}])",
          R"("call_depth":0)", R"("call_depth":65)", R"("call_depth":1.0)", R"("extra":0)"})
        parse_reject(std::string(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm","instructions":[],)") + extension + "}");
    for (const auto instruction : {R"({"op":"load","cell":-1})", R"({"op":"load","cell":0.0})",
          R"({"op":"call","callee":""})", R"({"op":"call","callee":"x\u0000y"})",
          R"({"op":"call","callee":1})", R"({"op":"call","host_pointer":0})"})
        parse_reject(std::string(R"({"protocol":"dynamo.register-program.v1","ir":"cellvm","instructions":[)") + instruction + "]}");
    // The stack dialect now has its own cell extension (example 08). A
    // register-specific field is still rejected by its parser.
    const auto stack_cells = parse_stack_vm_program(
        R"({"protocol":"dynamo.stack-program.v1","ir":"stackvm","instructions":[],"memory":[]})");
    check(stack_cells.memory.empty(), "stack cell array was not parsed");
    try {
        parse_stack_vm_program(R"({"protocol":"dynamo.stack-program.v1","ir":"stackvm","instructions":[{"op":"iconst","imm":1,"dst":0}]})");
        throw std::runtime_error("register-specific field accepted by stack parser");
    } catch (const std::invalid_argument &) {
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected memory/call example path");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
