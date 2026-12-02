#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;

dynamo::Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

void check(bool condition, const char *description) {
    if (!condition)
        throw std::runtime_error(description);
}

dynamo::Project variant(dynamo::Project project, std::string_view from, std::string_view to) {
    auto &source = project.control;
    source.path = "variant.stackvm.lua";
    const auto offset = source.text.find(from);
    check(offset != std::string::npos, "fixture does not match mutation");
    source.text.replace(offset, from.size(), to);
    return project;
}

void reject(const dynamo::Project &fixture, std::string_view from, std::string_view to,
            std::string_view message) {
    try {
        dynamo::build(variant(fixture, from, to));
    } catch (const std::runtime_error &error) {
        const std::string_view diagnostic(error.what());
        check(diagnostic.starts_with("variant.stackvm.lua:") && diagnostic.find(message) != std::string_view::npos,
              error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + std::string(to));
}

void run(const fs::path &example) {
    const auto facets = example / "facets";
    const dynamo::Project fixture{"stackvm", "stack_vm", read(facets / "ir.stackvm.lua"),
                                 {{"analysis", read(facets / "analysis.stackvm.lua")}}};
    const auto model = dynamo::build(fixture);
    const auto *profile = model.stack_vm_profile();
    check(profile && model.operation_count() == 0 && !model.graphical_profile(),
          "expected stack VM profile, not a linear or graphical profile");
    check(profile->value_type == "StackVM.Value", "missing CCAMR term name");
    check(profile->verification == "stack_depth_consistency", "incorrect verification declaration");
    check(profile->state == std::vector<std::pair<std::string, std::string>>{
          {"operand_stack", "Stack<Value>"}, {"call_stack", "Stack<Frame>"},
          {"ip", "uint<32>"}, {"memory", "Heap"}}, "incorrect state declarations or order");
    check(profile->instructions.size() == 4, "incorrect instruction count");
    using Encoding = std::vector<std::variant<std::uint8_t, std::string>>;
    const auto &iconst = profile->instructions[0];
    const auto &iadd = profile->instructions[1];
    const auto &isub = profile->instructions[2];
    check(iconst.name == "iconst" && iconst.encoding == Encoding{std::uint8_t{0x11}, std::string("leb128")} &&
               iconst.pop == 0 && iconst.push == 1 && iconst.semantics == "i32.const",
           "incorrect iconst declaration");
    check(iadd.name == "iadd" && iadd.encoding == Encoding{std::uint8_t{0x10}} &&
              iadd.pop == 2 && iadd.push == 1, "incorrect iadd declaration");
    check(isub.name == "isub" && isub.encoding == Encoding{std::uint8_t{0x12}} &&
              isub.pop == 2 && isub.push == 1, "incorrect isub declaration");
    check(model.find_facet("analysis", "analysis.stackvm"), "missing analysis facet declaration");
    check(profile->instructions.back().semantics == "i32.return", "missing return semantics");

    const auto program_text = read(example / "contracts/stack-program.json").text;
    const auto program = dynamo::parse_stack_vm_program(program_text);
    const auto literal = program_text.find("45");
    check(literal != std::string::npos, "expected stack program literal");
    for (const auto invalid_literal : {"045", "45.0", "2147483648"}) {
        auto invalid_json = program_text;
        invalid_json.replace(literal, 2, invalid_literal);
        try {
            dynamo::parse_stack_vm_program(invalid_json);
            throw std::runtime_error("invalid stack literal accepted");
        } catch (const std::invalid_argument &) {
        }
    }
    auto renamed = dynamo::build(variant(fixture, "name = \"isub\"", "name = 'difference'"));
    auto alias_program = program;
    alias_program.instructions[2].op = "difference";
    using enum dynamo::StackVmStatus;
    const auto ran = dynamo::check_stack_vm_program(renamed, alias_program, 4);
    check(ran.status == returned && ran.value == 42, "declared alias did not bind to Firestone sub");
    const auto legacy = dynamo::build(variant(fixture, ",\n          semantics = \"i32.const\"", ""));
    const auto unbound = dynamo::check_stack_vm_program(legacy, program);
    check(unbound.status == invalid && unbound.diagnostics.front().code == "vm.semantics",
          "a declaration without semantics was executed");
    const auto mismatch = dynamo::build(variant(fixture, "pop = 0", "pop = 1"));
    const auto bad_effect = dynamo::check_stack_vm_program(mismatch, program);
    check(bad_effect.status == invalid && bad_effect.diagnostics.front().code == "vm.stack.effect",
          "inconsistent stack effect accepted");

    const auto boundary = dynamo::build(variant(fixture, "0x11, \"leb128\"", "0, 'marker', 255"));
    const auto *boundary_profile = boundary.stack_vm_profile();
    check(boundary_profile && !boundary_profile->instructions.empty() &&
              boundary_profile->instructions[0].encoding ==
                  Encoding{std::uint8_t{0}, std::string("marker"), std::uint8_t{255}},
          "expected inclusive byte boundaries and opaque marker in declaration order");

    reject(fixture, "value = Value,", "value = compute_type(),", "invalid type for 'value'");
    reject(fixture, "value = Value,", "unexpected = Value,", "unknown field 'unexpected'");
    reject(fixture, "call_stack =", "operand_stack =", "duplicate field 'operand_stack'");
    reject(fixture, "call_stack =", "stack =", "unknown field 'stack'");
    reject(fixture, "call_stack = \"Stack<Frame>\",", "", "missing required field 'call_stack'");
    reject(fixture, "call_stack =", "[compute_key()] =", "'state' requires literal named fields");
    reject(fixture, "name = \"iadd\"", "name = 'iconst'", "duplicate instruction 'iconst'");
    reject(fixture, "{ name = \"iconst\"", "first = { name = 'iconst'", "'instructions' requires an array");
    reject(fixture, "encoding = { 0x11", "encoding = { opcode = 0x11", "'encoding' requires an array");
    reject(fixture, "0x11", "256", "encoding byte must be in [0, 255]");
    reject(fixture, "0x11", "-1", "encoding byte must be in [0, 255]");
    reject(fixture, "0x11", "17.0", "invalid type for 'encoding entry'");
    reject(fixture, "pop = 0", "pop = -1", "'pop' must be a nonnegative integer");
    reject(fixture, "push = 1", "push = 1.5", "invalid type for 'push'");
    reject(fixture, "pop = 0, ", "", "missing required field 'pop'");
    reject(fixture, "push = 1", "push = 1, extra = 0", "unknown field 'extra'");

    const auto linear = dynamo::build({"tiny", "linear", {"linear.lua", R"lua(
        return { name = 'tiny', kind = 'linear', operations = { { name = 'ret', operands = {} } } }
    )lua"}, {}});
    check(!linear.stack_vm_profile(), "linear model exposed a stack VM profile");
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 03-stack-vm");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
