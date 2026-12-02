#include <dynamo/ssa_evaluate.hpp>

#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

using namespace dynamo;
using enum SsaEvaluationStatus;

void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

void expect_value(const SsaEvaluation &run, std::size_t steps, unsigned width, std::uint64_t bits) {
    if (!run.diagnostics.empty()) throw std::runtime_error(run.diagnostics.front().message);
    check(run.status == returned && run.result && run.steps == steps, "expected a value return at the given step");
    check(run.result->width == width && run.result->bits == bits, "unexpected return width or bits");
}

void expect_exhausted(const SsaEvaluation &run, std::size_t steps) {
    check(run.status == budget_exhausted && run.steps == steps && !run.result && run.diagnostics.empty(),
          "expected budget exhaustion without a result or diagnostics");
}

SsaProgram program(std::string_view instructions, std::string_view parameters = "[]") {
    return parse_ssa_program(R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":)" +
                             std::string(parameters) + R"(,"blocks":[{"id":"entry","instructions":[)" +
                             std::string(instructions) + "]}]}");
}

void test_wrapping(const Model &model) {
    const auto narrow = program(R"json(
        {"op":"const","result":"one","type":"i8","args":[{"imm":1,"type":"i8"}]},
        {"op":"copy","result":"v","type":"i8","args":["input"]},
        {"op":"add","result":"zero","type":"i8","args":["v","one"]},
        {"op":"sub","result":"neg","type":"i8","args":["zero",{"imm":2,"type":"i8"}]},
        {"op":"mul","result":"prod","type":"i8","args":["neg",{"imm":3,"type":"i8"}]},
        {"op":"eq","result":"ok","type":"i1","args":["prod",{"imm":-6,"type":"i8"}]},
        {"op":"ret","args":["ok"]}
    )json", R"([{"id":"input","type":"i8"}])");
    const std::uint64_t high[] = {255}, low[] = {0};
    expect_value(evaluate_ssa_program(model, narrow, high, 7), 7, 1, 1);
    expect_value(evaluate_ssa_program(model, narrow, low, 7), 7, 1, 0);

    const auto wide = program(R"json(
        {"op":"mul","result":"doubled","type":"i64","args":["input",{"imm":2,"type":"i64"}]},
        {"op":"add","result":"sum","type":"i64","args":["doubled",{"imm":2,"type":"i64"}]},
        {"op":"sub","result":"half","type":"i64","args":["sum",{"imm":-9223372036854775808,"type":"i64"}]},
        {"op":"ret","args":["half"]}
    )json", R"([{"id":"input","type":"i64"}])");
    const std::uint64_t all_bits[] = {std::numeric_limits<std::uint64_t>::max()};
    expect_value(evaluate_ssa_program(model, wide, all_bits, 4), 4, 64, std::uint64_t{1} << 63);
}

void test_branch(const Model &model) {
    const auto diamond = parse_ssa_program(R"json({
        "protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry",
        "parameters":[{"id":"y","type":"i16"},{"id":"cond","type":"i1"},{"id":"x","type":"i16"}],
        "blocks":[
            {"id":"join","instructions":[
                {"op":"phi","result":"v","type":"i16","incoming":[
                    {"block":"no","value":"y"},{"block":"yes","value":"local"}
                ]},
                {"op":"ret","args":["v"]}
            ]},
            {"id":"entry","instructions":[{"op":"branch","args":["cond"],"targets":["yes","no"]}]},
            {"id":"yes","instructions":[
                {"op":"copy","result":"local","type":"i16","args":["x"]},
                {"op":"jump","targets":["join"]}
            ]},
            {"id":"no","instructions":[{"op":"jump","targets":["join"]}]}
        ]
    })json");
    const std::uint64_t yes[] = {51, 1, 65535}, no[] = {51, 0, 65535};
    expect_value(evaluate_ssa_program(model, diamond, yes, 5), 5, 16, 65535);
    expect_value(evaluate_ssa_program(model, diamond, no, 5), 4, 16, 51);
}

void test_loop(const Model &model) {
    const auto loop = parse_ssa_program(R"json({
        "protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":[],
        "blocks":[
            {"id":"entry","instructions":[{"op":"jump","targets":["header"]}]},
            {"id":"header","instructions":[
                {"op":"phi","result":"a","type":"i32","incoming":[
                    {"block":"entry","value":{"imm":7,"type":"i32"}},{"block":"latch","value":"b"}
                ]},
                {"op":"phi","result":"b","type":"i32","incoming":[
                    {"block":"entry","value":{"imm":9,"type":"i32"}},{"block":"latch","value":"a"}
                ]},
                {"op":"phi","result":"i","type":"i32","incoming":[
                    {"block":"entry","value":{"imm":0,"type":"i32"}},{"block":"latch","value":"next"}
                ]},
                {"op":"eq","result":"done","type":"i1","args":["i",{"imm":1,"type":"i32"}]},
                {"op":"branch","args":["done"],"targets":["exit","latch"]}
            ]},
            {"id":"latch","instructions":[
                {"op":"add","result":"next","type":"i32","args":["i",{"imm":1,"type":"i32"}]},
                {"op":"jump","targets":["header"]}
            ]},
            {"id":"exit","instructions":[{"op":"ret","args":["b"]}]}
        ]
    })json");
    expect_exhausted(evaluate_ssa_program(model, loop, {}, 2), 2); // Partway through the phis.
    expect_exhausted(evaluate_ssa_program(model, loop, {}, 13), 13); // Before ret.
    expect_value(evaluate_ssa_program(model, loop, {}, 14), 14, 32, 7); // Simultaneous swap, not 9.

    const auto infinite = parse_ssa_program(R"json({
        "protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":[],
        "blocks":[
            {"id":"entry","instructions":[{"op":"jump","targets":["spin"]}]},
            {"id":"spin","instructions":[{"op":"jump","targets":["spin"]}]}
        ]
    })json");
    expect_exhausted(evaluate_ssa_program(model, infinite, {}, std::numeric_limits<std::size_t>::max()),
                     ssa_evaluation_step_cap);
}

void test_validation(const Model &model) {
    const auto void_program = program(R"({"op":"ret"})");
    expect_exhausted(evaluate_ssa_program(model, void_program, {}, 0), 0);
    const auto void_run = evaluate_ssa_program(model, void_program, {}, 1);
    check(void_run.status == returned && !void_run.result && void_run.steps == 1 && void_run.diagnostics.empty(),
          "expected a void return");

    const auto valid = program(R"({"op":"ret","args":["x"]})", R"([{"id":"x","type":"i1"}])");
    const auto invalid = program(R"({"op":"ret","args":["missing"]})", R"([{"id":"x","type":"i1"}])");
    const auto failed = evaluate_ssa_program(model, invalid, {}, 0);
    check(failed.status == invalid_program && failed.steps == 0 && !failed.result && !failed.diagnostics.empty(),
          "program verification must precede input and budget checks");
    const auto &diagnostic = failed.diagnostics.front();
    check(diagnostic.code == "undefined" && diagnostic.block == "entry" && diagnostic.instruction == 0,
          "SSA verification diagnostic lost its code or location");

    const auto expect_input_error = [](const SsaEvaluation &run, std::string_view code) {
        check(run.status == invalid_inputs && run.steps == 0 && !run.result && run.diagnostics.size() == 1 &&
              run.diagnostics.front().code == code && !run.diagnostics.front().message.empty(),
              "expected an input validation diagnostic before execution");
    };
    const std::uint64_t extra[] = {0, 1}, too_wide[] = {2};
    expect_input_error(evaluate_ssa_program(model, valid, {}, 1), "input-count");
    expect_input_error(evaluate_ssa_program(model, valid, extra, 1), "input-count");
    expect_input_error(evaluate_ssa_program(model, valid, too_wide, 1), "input-bits");
}

} // namespace

int main() {
    try {
        const auto model = build({"gssa", "graphical", {"gssa.lua", "return {name = 'gssa', kind = 'graphical'}"}, {}});
        test_wrapping(model);
        test_branch(model);
        test_loop(model);
        test_validation(model);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
