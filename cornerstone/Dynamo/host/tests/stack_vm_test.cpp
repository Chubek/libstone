#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <tuple>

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

void check_control_flow(const dynamo::Model &model, const fs::path &example) {
    using enum dynamo::StackVmStatus;
    using Op = dynamo::StackVmOperation;
    const auto push = [](std::int32_t value) { return Op{"iconst", value, {}}; };
    const Op ret{"ireturn", {}, {}};
    const Op dup{"idup", {}, {}};
    auto expect_invalid = [&](const std::vector<Op> &instructions, std::string_view code, std::size_t index) {
        const auto result = dynamo::check_stack_vm_program(model, {"stackvm", instructions}, 20);
        check(result.status == invalid && !result.value && !result.steps, "invalid CFG executed");
        for (const auto &diagnostic : result.diagnostics)
            if (diagnostic.code == code && diagnostic.instruction == index)
                return;
        throw std::runtime_error("missing CFG diagnostic " + std::string(code));
    };
    for (const auto &name : {"ibranchz", "ibranchnz"}) {
        for (const auto condition : {0, 1, -1, std::numeric_limits<std::int32_t>::min()}) {
            const dynamo::StackVmProgram branch{"stackvm", {
                push(condition), {name, {}, {2, 4}}, push(11), ret, push(22), ret}};
            const bool first = std::string_view(name) == "ibranchz" ? condition == 0 : condition != 0;
            const auto result = dynamo::check_stack_vm_program(model, branch, 4);
            check(result.status == returned && result.value == (first ? 11 : 22) && result.steps == 4,
                  "conditional target order, signed test, early return or source budget is incorrect");
            for (std::size_t budget = 0; budget < 4; ++budget) {
                const auto limited = dynamo::check_stack_vm_program(model, branch, budget);
                check(limited.status == budget_exhausted && limited.steps == budget && !limited.value,
                      "conditional expansion changed source instruction budget");
            }
        }
    }
    for (const auto &[name, value, steps] :
         std::vector<std::tuple<std::string, std::int32_t, std::size_t>>{
             {"branch", 42, 10}, {"loop", 0, 19}}) {
        auto program = dynamo::parse_stack_vm_program(read(example / "contracts" /
                                                     ("stack-program." + name + ".json")).text);
        const auto verified = dynamo::check_stack_vm_program(model, program);
        check(verified.status == dynamo::StackVmStatus::verified && !verified.value && !verified.steps,
              "control flow fixture failed verification");
        const auto result = dynamo::check_stack_vm_program(model, program, steps);
        check(result.status == returned && result.value == value && result.steps == steps,
              "branch or terminating loop fixture failed");
        const auto limited = dynamo::check_stack_vm_program(model, program, steps - 1);
        check(limited.status == budget_exhausted && !limited.value && limited.steps == steps - 1,
              "budget immediately before return was not exhausted");
        if (name == "branch") {
            program.instructions[0].immediate = -1;
            const auto other = dynamo::check_stack_vm_program(model, program, 10);
            check(other.status == returned && other.value == 240 && other.steps == 9,
                  "other arm or swap/pop order failed");
        } else {
            program.instructions[2].op = "ibranchnz";
            program.instructions[2].targets = {3, 6};
            const auto nonzero = dynamo::check_stack_vm_program(model, program, steps);
            check(nonzero.status == returned && nonzero.value == value && nonzero.steps == steps,
                  "nonzero countdown loop failed");
        }
    }
    const auto infinite = dynamo::parse_stack_vm_program(
        read(example / "contracts/stack-program.infinite.json").text);
    check(dynamo::check_stack_vm_program(model, infinite).status == verified,
          "loop without return must be structurally valid");
    const auto limited = dynamo::check_stack_vm_program(model, infinite, 12);
    check(limited.status == budget_exhausted && limited.steps == 12 && !limited.value,
          "self jump must consume source budget without returning");

    const dynamo::StackVmProgram branching_infinite{"stackvm", {
        push(-1), dup, {"ibranchnz", {}, {1, 3}}, ret}};
    for (const std::size_t budget : {2, 3, 12, 13}) {
        const auto exhausted = dynamo::check_stack_vm_program(model, branching_infinite, budget);
        check(exhausted.status == budget_exhausted && exhausted.steps == budget && !exhausted.value,
              "conditional loop did not honor source budgets at operation boundaries");
    }

    expect_invalid({push(1), {"ibranchz", {}, {2, 4}}, push(9), {"ijump", {}, {5}},
                    {"ijump", {}, {5}}, push(42), ret}, "vm.stack.join", 5);
    expect_invalid({push(1), dup, {"ijump", {}, {1}}}, "vm.stack.join", 1);
    expect_invalid({{"ijump", {}, {1}}}, "vm.target", 0);
    expect_invalid({push(0), {"ibranchz", {}, {2, 3}}, ret}, "vm.target", 1);
    expect_invalid({{"ijump", {}, {}}}, "vm.target", 0);
    expect_invalid({push(0), {"ibranchz", {}, {0}}}, "vm.target", 1);
    expect_invalid({push(0), {"ibranchnz", {}, {0, 1, 2}}}, "vm.target", 1);
    expect_invalid({{"ijump", {}, {0, 0}}}, "vm.target", 0);
    expect_invalid({{"iconst", 1, {0}}, ret}, "vm.target", 0);
    expect_invalid({push(0), {"ijump", 1, {0}}}, "vm.immediate", 1);
    expect_invalid({push(1)}, "vm.target", 0);
    // Non-final return is now legal; this remains invalid because its tail falls off.
    expect_invalid({push(1), ret, push(2)}, "vm.target", 2);
    expect_invalid({push(1), push(2), ret}, "vm.stack.return", 2);
    expect_invalid({dup, ret}, "vm.stack.underflow", 0);
    expect_invalid({push(1), {"iswap", {}, {}}, ret}, "vm.stack.underflow", 1);
    expect_invalid({{"ipop", {}, {}}, ret}, "vm.stack.underflow", 0);
    expect_invalid({{"ibranchz", {}, {1, 1}}, push(1), ret}, "vm.stack.underflow", 0);
    expect_invalid({push(1), {"ipop", {}, {}}, ret}, "vm.stack.underflow", 2);
    check(dynamo::check_stack_vm_program(model, {"stackvm", {}}).status == invalid,
          "empty code was accepted");

    const dynamo::StackVmProgram unreachable{"stackvm", {
        push(42), ret, {"ipop", {}, {}}, {"ijump", {}, {2}}}};
    const auto ignored = dynamo::check_stack_vm_program(model, unreachable, 2);
    check(ignored.status == returned && ignored.value == 42 && ignored.steps == 2,
          "unreachable underflow should be ignored");
    expect_invalid({push(42), ret, {"missing", {}, {}}}, "vm.opcode", 2);
    expect_invalid({push(42), ret, {"ijump", {}, {3}}}, "vm.target", 2);

    const dynamo::StackVmProgram overflow{"stackvm", {push(0), {"ibranchz", {}, {2, 2}},
        push(std::numeric_limits<std::int32_t>::max()), push(1), {"iadd", {}, {}}, ret}};
    check(dynamo::check_stack_vm_program(model, overflow).status == verified,
          "structural verification executed arithmetic");
    const auto overflow_result = dynamo::check_stack_vm_program(model, overflow, 6);
    check(overflow_result.status == dynamo::StackVmStatus::trapped && !overflow_result.value && !overflow_result.steps &&
              overflow_result.diagnostics.front().code == "vm.overflow" && overflow_result.diagnostics.front().instruction == 4,
          "overflow after a lowered branch lost its trap or source location");
    const auto before_trap = dynamo::check_stack_vm_program(model, overflow, 4);
    check(before_trap.status == budget_exhausted && before_trap.steps == 4 && !before_trap.value,
          "budget exhaustion must take precedence before an unexecuted trap");
    const auto subtraction = dynamo::check_stack_vm_program(model, {"stackvm", {
        push(std::numeric_limits<std::int32_t>::min()), push(1), {"isub", {}, {}}, ret}}, 4);
    check(subtraction.status == dynamo::StackVmStatus::trapped &&
              subtraction.diagnostics.front().code == "vm.overflow", "i32 subtraction did not trap");

    dynamo::StackVmProgram boundary{"stackvm", std::vector<Op>(4096, {"ijump", {}, {4095}})};
    check(dynamo::check_stack_vm_program(model, boundary).status == verified,
          "4096 instructions or target 4095 was rejected");
    boundary.instructions.push_back({"ijump", {}, {0}});
    const auto too_big = dynamo::check_stack_vm_program(model, boundary);
    check(too_big.status == invalid && too_big.diagnostics.front().code == "vm.limit",
          "4096 instruction limit was not retained");
    boundary.instructions.clear();
    for (std::size_t i = 0; i < 2048; ++i) {
        boundary.instructions.push_back(push(0));
        const auto next = (2 * i + 2) % 4096;
        boundary.instructions.push_back({"ibranchz", {}, {next, next}});
    }
    check(dynamo::check_stack_vm_program(model, boundary).status == verified,
          "valid maximum-sized branch program exceeded lowering verifier budget");

    const auto json_prefix = R"({"protocol":"dynamo.stack-program.v1","ir":"stackvm","instructions":[)";
    for (const auto malformed : {
        R"({"op":"ijump","targets":[]})", R"({"op":"ijump","targets":[-1]})",
        R"({"op":"ijump","targets":[1.0]})", R"({"op":"ijump","targets":[1e0]})",
        R"({"op":"ijump","targets":[4096]})", R"({"op":"ijump","targets":[true]})",
        R"({"op":"ijump","targets":["0"]})", R"({"op":"ijump","targets":null})",
        R"({"op":"ijump","targets":[0,0,0]})", R"({"op":"ijump","targets":0})",
        R"({"op":"ijump","targets":[18446744073709551615]})",
        R"({"op":"ijump","targets":[0],"extra":0})"}) {
        try {
            dynamo::parse_stack_vm_program(std::string(json_prefix) + malformed + "]}");
            throw std::runtime_error("malformed targets accepted");
        } catch (const std::invalid_argument &) {
        }
    }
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
    check(profile->instructions.size() == 10, "incorrect instruction count");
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

    check_control_flow(model, example);

    for (const auto &[name, semantics, pop, push] :
         std::vector<std::tuple<std::string, std::string, std::size_t, std::size_t>>{
             {"idup", "i32.dup", 1, 2}, {"iswap", "i32.swap", 2, 2},
             {"ipop", "i32.pop", 1, 0}, {"ijump", "i32.jump", 0, 0},
             {"ibranchz", "i32.branchz", 1, 0}, {"ibranchnz", "i32.branchnz", 1, 0}}) {
        bool found = false;
        for (const auto &instruction : profile->instructions)
            if (instruction.name == name) {
                check(instruction.semantics == semantics && instruction.pop == pop && instruction.push == push,
                      "incorrect control flow or stack operation declaration");
                found = true;
            }
        check(found, "missing required stack/control instruction");
        const auto altered = dynamo::build(variant(fixture, "semantics = \"" + semantics + "\"",
                                                   "semantics = 'i32.const'"));
        const auto mismatched = dynamo::check_stack_vm_program(altered, {"stackvm", {{name, {}, {}}}});
        check(mismatched.status == dynamo::StackVmStatus::invalid &&
                  mismatched.diagnostics.front().code == "vm.stack.effect",
              "stack/control declaration effect was not checked");
    }
    auto aliased_loop = dynamo::parse_stack_vm_program(read(example / "contracts/stack-program.loop.json").text);
    aliased_loop.instructions[2].op = "test_zero";
    const auto renamed_branch = dynamo::build(variant(fixture, "name = \"ibranchz\"", "name = 'test_zero'"));
    const auto aliased_result = dynamo::check_stack_vm_program(renamed_branch, aliased_loop, 19);
    check(aliased_result.status == dynamo::StackVmStatus::returned && aliased_result.value == 0 &&
              aliased_result.steps == 19, "branch binding depended on the declared name");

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
