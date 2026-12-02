#include <dynamo/ssa.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;
using namespace dynamo;

Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

void check(bool condition, std::string_view description) {
    if (!condition)
        throw std::runtime_error(std::string(description));
}

bool same_operand(const SsaOperand &a, const SsaOperand &b) {
    return a.value == b.value && a.type == b.type;
}

bool same_instruction(const SsaInstruction &a, const SsaInstruction &b) {
    return a.op == b.op && a.result == b.result && a.type == b.type && a.targets == b.targets &&
           std::ranges::equal(a.args, b.args, same_operand) &&
           std::ranges::equal(a.incoming, b.incoming, [](const auto &x, const auto &y) {
               return x.block == y.block && same_operand(x.value, y.value);
           });
}

bool same_program(const SsaProgram &a, const SsaProgram &b) {
    return a.ir == b.ir && a.entry == b.entry &&
           std::ranges::equal(a.parameters, b.parameters, [](const auto &x, const auto &y) {
               return x.id == y.id && x.type == y.type;
           }) &&
           std::ranges::equal(a.blocks, b.blocks, [](const auto &x, const auto &y) {
               return x.id == y.id && std::ranges::equal(x.instructions, y.instructions, same_instruction);
           });
}

void valid(const Model &model, const SsaProgram &program, std::string_view label) {
    const auto diagnostics = verify_ssa_program(model, program);
    if (!diagnostics.empty())
        throw std::runtime_error(std::string(label) + ": " + diagnostics.front().message);
}

void invalid(const Model &model, const SsaProgram &program, std::string_view label,
             std::optional<std::string_view> block = {}, std::optional<std::size_t> position = {},
             std::optional<std::string_view> code = {}) {
    const auto diagnostics = verify_ssa_program(model, program);
    check(!diagnostics.empty(), std::string(label) + ": expected verification failure");
    for (const auto &diagnostic : diagnostics)
        check(!diagnostic.code.empty() && !diagnostic.message.empty(),
              std::string(label) + ": incomplete diagnostic");
    check(std::ranges::any_of(diagnostics, [&](const auto &diagnostic) {
              return (!block || diagnostic.block == block) &&
                     (!position || diagnostic.instruction == position) &&
                     (!code || diagnostic.code == *code);
          }), std::string(label) + ": no matching diagnostic at the expected input location");
}

void reject_json(std::string_view label, std::string_view text) {
    try {
        (void)parse_ssa_program(text);
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error(std::string(label) + ": expected malformed JSON to be rejected");
}

std::string program_with(std::string_view instructions, std::string_view parameters = "[]") {
    return R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":)" +
           std::string(parameters) + R"(,"blocks":[{"id":"entry","instructions":[)" +
           std::string(instructions) + "]}]}";
}

void test_parser() {
    reject_json("malformed JSON", "{");
    reject_json("non-object root", "[]");
    reject_json("missing blocks", R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":[]})");
    reject_json("wrong protocol", R"({"protocol":"dynamo.ssa-program.v2","ir":"gssa","entry":"entry","parameters":[],"blocks":[]})");
    reject_json("unknown root key", R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":[],"blocks":[],"extra":0})");
    reject_json("unknown block key", R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":[],"blocks":[{"id":"entry","instructions":[],"extra":0}]})");
    reject_json("trailing document", program_with(R"({"op":"ret"})") + " {}");
    reject_json("non-array parameters", program_with(R"({"op":"ret"})", "{}"));
    reject_json("unknown parameter key", program_with(R"({"op":"ret"})", R"([{"id":"x","type":"i8","extra":0}])"));
    reject_json("empty parameter ID", program_with(R"({"op":"ret"})", R"([{"id":"","type":"i8"}])"));

    const struct { const char *label; const char *instruction; } bad_instructions[] = {
        {"unknown instruction key", R"({"op":"ret","extra":0})"},
        {"missing op", R"({"args":[]})"},
        {"non-string op", R"({"op":null})"},
        {"NUL in result", R"({"op":"const","result":"v\u0000x","type":"i8","args":[{"imm":1,"type":"i8"}]})"},
        {"non-array args", R"({"op":"ret","args":null})"},
        {"empty value reference", R"({"op":"ret","args":[""]})"},
        {"untyped literal", R"({"op":"ret","args":[42]})"},
        {"duplicate instruction key", R"({"op":"ret","op":"ret"})"},
        {"floating literal", R"({"op":"ret","args":[{"imm":1.0,"type":"i8"}]})"},
        {"leading zero", R"({"op":"ret","args":[{"imm":01,"type":"i8"}]})"},
        {"integer overflow", R"({"op":"ret","args":[{"imm":9223372036854775808,"type":"i64"}]})"},
        {"unknown immediate key", R"({"op":"ret","args":[{"imm":0,"type":"i8","extra":0}]})"},
        {"missing immediate type", R"({"op":"ret","args":[{"imm":0}]})"},
        {"non-string target", R"({"op":"jump","targets":[42]})"},
        {"unknown incoming key", R"({"op":"phi","incoming":[{"block":"entry","value":"v","extra":0}]})"},
        {"missing incoming value", R"({"op":"phi","incoming":[{"block":"entry"}]})"},
    };
    for (const auto &test : bad_instructions)
        reject_json(test.label, program_with(test.instruction));
}

constexpr auto diamond_json = R"json({
    "protocol":"dynamo.ssa-program.v1", "ir":"gssa", "entry":"entry",
    "parameters":[{"id":"cond","type":"i1"},{"id":"n","type":"i8"}],
    "blocks":[
        {"id":"entry","instructions":[{"op":"branch","args":["cond"],"targets":["left","right"]}]},
        {"id":"left","instructions":[
            {"op":"add","result":"l","type":"i8","args":["n",{"imm":-128,"type":"i8"}]},
            {"op":"jump","targets":["merge"]}
        ]},
        {"id":"right","instructions":[
            {"op":"const","result":"r","type":"i8","args":[{"imm":127,"type":"i8"}]},
            {"op":"jump","targets":["merge"]}
        ]},
        {"id":"merge","instructions":[
            {"op":"phi","result":"out","type":"i8","incoming":[{"block":"right","value":"r"},{"block":"left","value":"l"}]},
            {"op":"ret","args":["out"]}
        ]}
    ]
})json";

void test_diamond(const Model &model) {
    const auto diamond = parse_ssa_program(diamond_json);
    valid(model, diamond, "diamond with predecessor-specific phi values");
    check(same_program(diamond, parse_ssa_program(diamond_json)), "diamond parse changed between calls");
    check(diamond.blocks[0].instructions[0].targets == std::vector<std::string>{"left", "right"},
          "parser changed true/false branch order");
    check(diamond.blocks[3].instructions[0].incoming[0].block == "right",
          "parser changed incoming record order");
    check(same_operand(diamond.blocks[1].instructions[0].args[1], {std::int64_t{-128}, "i8"}),
          "parser lost the signed literal or its type");

    auto broken = diamond;
    broken.blocks[1].instructions[0].args[1] = {std::int64_t{-128}, "i16"};
    invalid(model, broken, "arithmetic operand type mismatch", "left", 0, "type");

    broken = diamond;
    broken.blocks[2].instructions[0].args[0].value = std::int64_t{128};
    invalid(model, broken, "immediate outside its signed width", "right", 0);

    broken = diamond;
    broken.blocks[2].instructions[0].result = "l";
    invalid(model, broken, "duplicate SSA definition", "right", 0);

    broken = diamond;
    broken.blocks[3].instructions[0].incoming.pop_back();
    invalid(model, broken, "phi missing a predecessor", "merge", 0, "phi");

    broken = diamond;
    broken.blocks[3].instructions[0].incoming[0].value.value = "l";
    invalid(model, broken, "phi operand does not dominate its incoming edge", "merge", 0, "dominance");

    broken = diamond;
    broken.blocks[3].instructions[1].args[0].value = "l";
    invalid(model, broken, "definition from one arm does not dominate the merge", "merge", 1, "dominance");

    broken = diamond;
    broken.blocks[3].instructions[1].args[0].value = "missing";
    invalid(model, broken, "undefined SSA operand", "merge", 1);

    broken = diamond;
    broken.blocks[0].instructions[0].args[0].value = "n";
    invalid(model, broken, "non-i1 branch condition", "entry", 0);

    broken = diamond;
    broken.blocks[0].instructions[0].args[0] = {std::int64_t{-1}, "i1"};
    invalid(model, broken, "i1 literal must be 0 or 1", "entry", 0);

    broken = diamond;
    broken.blocks[0].instructions[0].targets[1] = "left";
    invalid(model, broken, "duplicate branch target", "entry", 0);

    broken = diamond;
    broken.blocks[0].instructions[0].targets[1] = "missing";
    invalid(model, broken, "unknown branch target", "entry", 0);

    broken = diamond;
    broken.blocks[3].instructions.pop_back();
    invalid(model, broken, "unterminated block", "merge");

    broken = diamond;
    std::swap(broken.blocks[3].instructions[0], broken.blocks[3].instructions[1]);
    invalid(model, broken, "terminator followed by an instruction", "merge", 0);

    broken = diamond;
    broken.ir = "not-gssa";
    invalid(model, broken, "IR name does not match model");
}

void test_i64(const Model &model) {
    // Verification must not evaluate arithmetic, even at signed-width limits.
    const auto program = parse_ssa_program(program_with(R"json(
        {"op":"copy","result":"x","type":"i64","args":[{"imm":-9223372036854775808,"type":"i64"}]},
        {"op":"sub","result":"d","type":"i64","args":["x",{"imm":9223372036854775807,"type":"i64"}]},
        {"op":"mul","result":"y","type":"i64","args":["x","d"]},
        {"op":"ret","args":["y"]}
    )json"));
    valid(model, program, "i64 literals at both signed limits");
}

void test_loop(const Model &model) {
    // The phi's backedge operand is defined later in the input, in the latch.
    const auto loop = parse_ssa_program(R"json({
        "protocol":"dynamo.ssa-program.v1", "ir":"gssa", "entry":"entry", "parameters":[],
        "blocks":[
            {"id":"header","instructions":[
                {"op":"phi","result":"i","type":"i32","incoming":[
                    {"block":"entry","value":{"imm":0,"type":"i32"}}, {"block":"latch","value":"next"}
                ]},
                {"op":"eq","result":"done","type":"i1","args":["i",{"imm":10,"type":"i32"}]},
                {"op":"branch","args":["done"],"targets":["exit","latch"]}
            ]},
            {"id":"entry","instructions":[{"op":"jump","targets":["header"]}]},
            {"id":"latch","instructions":[
                {"op":"add","result":"next","type":"i32","args":["i",{"imm":1,"type":"i32"}]},
                {"op":"jump","targets":["header"]}
            ]},
            {"id":"exit","instructions":[{"op":"ret"}]}
        ]
    })json");
    valid(model, loop, "loop with forward-referenced phi backedge and non-first entry");
}

void test_entry_and_limits(const Model &model) {
    const auto entry_cycle = parse_ssa_program(program_with(R"({"op":"jump","targets":["entry"]})"));
    invalid(model, entry_cycle, "entry block cannot be a branch target", "entry", 0, "entry");

    auto oversized = parse_ssa_program(program_with(R"({"op":"ret"})"));
    oversized.blocks.resize(257);
    invalid(model, oversized, "block limit precedes graph construction", {}, {}, "limit");

    oversized = parse_ssa_program(program_with(R"({"op":"ret"})"));
    oversized.parameters.resize(4096);
    invalid(model, oversized, "combined parameter and instruction limit", {}, {}, "limit");
}

void run(const fs::path &example) {
    const auto facets = example / "facets";
    const auto model = build({"gssa", "graphical", read(facets / "ir.gssa.lua"), {}});
    const auto contracts = example / "contracts";
    const auto fixture = read(contracts / "ssa.diamond.json");
    const auto program = parse_ssa_program(fixture.text);
    check(same_program(program, parse_ssa_program("\n" + fixture.text + "\n")),
          "fixture parse changed with surrounding whitespace");
    valid(model, program, fixture.path);

    const auto bad_fixture = read(contracts / "ssa.invalid-dominance.json");
    invalid(model, parse_ssa_program(bad_fixture.text), bad_fixture.path, "join", 0, "dominance");

    const auto linear = build({"gssa", "linear", {"linear.lua", R"lua(
        return {name = 'gssa', kind = 'linear', operations = {{name = 'ret', operands = {}}}}
    )lua"}, {}});
    invalid(linear, program, "non-graphical model with matching IR name");

    test_parser();
    test_diamond(model);
    test_i64(model);
    test_loop(model);
    test_entry_and_limits(model);
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 02-graphical-ssa");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
