#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dynamo;
namespace fs = std::filesystem;

void check(bool condition, const char *description) {
    if (!condition) throw std::runtime_error(description);
}

Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot read " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), {}}};
}

Model variant(const Source &control, std::string_view from, std::string_view to) {
    auto text = control.text;
    const auto offset = text.find(from);
    check(offset != std::string::npos, "fixture does not match mutation");
    text.replace(offset, from.size(), to);
    return build({"stackcell", "stack_vm", {"variant.stackcell.lua", std::move(text)}, {}});
}

void expect(const Model &model, const StackVmProgram &program, VmProgramStatus status,
            std::string_view code, std::optional<std::size_t> index = {},
            std::optional<std::string> function = {}, std::size_t budget = 100) {
    const auto result = check_stack_vm_program(model, program, budget);
    check(result.status == status && !result.value && !result.steps,
          "failure released value/steps or returned the wrong status");
    for (const auto &d : result.diagnostics)
        if (d.code == code && d.instruction == index && d.function == function) return;
    throw std::runtime_error("missing positioned diagnostic: " + std::string(code));
}

void returned(const Model &model, const StackVmProgram &program, std::int32_t value, std::size_t steps) {
    const auto result = check_stack_vm_program(model, program, steps);
    check(result.status == VmProgramStatus::returned && result.value == value && result.steps == steps &&
          result.diagnostics.empty(), "wrong result or source instruction count");
}

void parse_reject(std::string_view json) {
    try { parse_stack_vm_program(json); }
    catch (const std::invalid_argument &) { return; }
    throw std::runtime_error("malformed stack extension accepted");
}

void run(const fs::path &example) {
    const auto control = read(example / "facets/ir.stackcell.lua");
    const auto model = build({"stackcell", "stack_vm", control, {}});
    const auto *profile = model.stack_vm_profile();
    check(profile && profile->instructions.size() == 13, "expected the extended stack profile");
    const auto source = parse_stack_vm_program(read(example / "contracts/stack-program.json").text);
    check(source.memory == std::vector<std::int32_t>{40} && source.functions.size() == 2 &&
          source.call_depth == 3, "extension fields were not parsed");
    check(check_stack_vm_program(model, source).status == VmProgramStatus::verified,
          "memory/call fixture failed structural verification");
    returned(model, source, 82, 16);
    returned(model, source, 82, 16); // Every invocation owns fresh memory.
    for (std::size_t steps = 0; steps < 16; ++steps) {
        const auto result = check_stack_vm_program(model, source, steps);
        check(result.status == VmProgramStatus::budget_exhausted && result.steps == steps && !result.value &&
              result.diagnostics.empty(), "budget must cover all activations and expanded groups");
    }

    auto program = source;
    program.call_depth = 1;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 2);
    program.call_depth = 2;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 5, "increment");
    program = source;
    program.functions[0].instructions[0].cell = 1;
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0, "increment");
    program = source;
    program.memory.clear();
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 3);
    program = source;
    program.instructions[0].cell = 0;
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0);
    program = source;
    program.instructions[2].callee.reset();
    expect(model, program, VmProgramStatus::invalid, "vm.call", 2);
    program = source;
    program.instructions[1].callee = "read";
    expect(model, program, VmProgramStatus::invalid, "vm.call", 1);
    program = source;
    program.instructions[2].callee = "missing";
    expect(model, program, VmProgramStatus::invalid, "vm.call", 2);
    program = source;
    program.functions[1].instructions = {{"cload", {}, {}, 0, {}},
                                        {"ipop", {}, {}, {}, {}},
                                        {"ireturn", {}, {}, {}, {}}};
    expect(model, program, VmProgramStatus::invalid, "vm.stack.underflow", 2, "read");
    program = source;
    program.functions[1].instructions.pop_back();
    expect(model, program, VmProgramStatus::invalid, "vm.target", 0, "read");
    program = source;
    program.functions[1].instructions.clear();
    expect(model, program, VmProgramStatus::invalid, "vm.code", {}, "read");
    program = source;
    program.functions[1].name = "increment";
    expect(model, program, VmProgramStatus::invalid, "vm.function");
    program.functions[1].name = "stackcell";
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
    program.memory[0] = std::numeric_limits<std::int32_t>::max();
    expect(model, program, VmProgramStatus::trapped, "vm.overflow", 2, "increment");

    // Unused functions are verified, and calls cannot jump into another body.
    program = source;
    program.instructions = {{"iconst", 7, {}, {}, {}}, {"ireturn", {}, {}, {}, {}}};
    program.functions[1].instructions[0].cell = 999;
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0, "read");
    program = source;
    program.functions[1].instructions[0] = {"ijump", {}, {2}, {}, {}};
    expect(model, program, VmProgramStatus::invalid, "vm.target", 0, "read");

    // The hidden object handle never leaks into the source stack. A store
    // leaves only the declared one fewer operand; a load leaves one more.
    const auto cells = parse_stack_vm_program(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell",
      "memory":[-2147483648,2147483647],"instructions":[
      {"op":"cload","cell":0},{"op":"ireturn"}]})");
    returned(model, cells, std::numeric_limits<std::int32_t>::min(), 2);
    program = cells;
    program.instructions[0].cell = 1;
    returned(model, program, std::numeric_limits<std::int32_t>::max(), 2);
    program.instructions[0].cell = std::numeric_limits<std::size_t>::max();
    expect(model, program, VmProgramStatus::invalid, "vm.cell", 0);
    program = parse_stack_vm_program(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell",
      "memory":[0],"instructions":[
      {"op":"iconst","imm":9},{"op":"cstore","cell":0},{"op":"cload","cell":0},{"op":"ireturn"}]})");
    returned(model, program, 9, 4);

    // Recursion terminates through shared cells. Branches, jumps and memory
    // groups each cost one source step even inside nested activations.
    program = parse_stack_vm_program(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell",
      "memory":[2],"call_depth":4,
      "instructions":[{"op":"icall","callee":"recur"},{"op":"ireturn"}],
      "functions":[{"name":"recur","instructions":[
        {"op":"cload","cell":0},{"op":"ibranchz","targets":[10,2]},
        {"op":"cload","cell":0},{"op":"iconst","imm":1},{"op":"isub"},
        {"op":"idup"},{"op":"cstore","cell":0},{"op":"ipop"},
        {"op":"icall","callee":"recur"},{"op":"ijump","targets":[11]},
        {"op":"iconst","imm":0},{"op":"ireturn"}]}]})");
    returned(model, program, 0, 28);
    program.call_depth = 3;
    expect(model, program, VmProgramStatus::trapped, "vm.call.limit", 8, "recur", 28);

    // Declarations without a supported binding, or with an inconsistent source
    // effect, are rejected before lowering.
    const auto unbound = variant(control, "semantics = \"i32.cell.load\"", "");
    expect(unbound, source, VmProgramStatus::invalid, "vm.semantics", 3);
    const auto wrong_effect = variant(control, "effect = { pop = 0, push = 1 },\n          semantics = \"i32.cell.load\"",
                                      "effect = { pop = 1, push = 1 },\n          semantics = \"i32.cell.load\"");
    expect(wrong_effect, source, VmProgramStatus::invalid, "vm.stack.effect", 3);

    parse_reject(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell","memory":[2147483648],"instructions":[]})");
    parse_reject(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell","call_depth":65,"instructions":[]})");
    parse_reject(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell","functions":[{"name":"f","instructions":[],"extra":1}],"instructions":[]})");
    parse_reject(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell","instructions":[{"op":"cload","cell":-1}]})");
    parse_reject(R"({"protocol":"dynamo.stack-program.v1","ir":"stackcell","instructions":[{"op":"icall","callee":7}]})");
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 08-stack-memory-calls");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
