#include <dynamo/ssa_compare.hpp>
#include <dynamo/ssa_evaluate.hpp>

#include <array>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

using namespace dynamo;

void check(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

SsaProgram program(std::string_view instructions, std::string_view parameters = "[]") {
    return parse_ssa_program(R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":)" +
                             std::string(parameters) + R"(,"blocks":[{"id":"entry","instructions":[)" +
                             std::string(instructions) + "]}]}");
}

const ProofResult &expect(const SsaComparison &result, std::string_view verdict,
                          std::string_view engine) {
    check(result.source_diagnostics.empty(), "unexpected source diagnostics");
    check(result.candidate_diagnostics.empty(), "unexpected candidate diagnostics");
    check(result.proof.has_value(), "valid SSA comparison has no proof result");
    const auto &proof = *result.proof;
    check(proof.verdict == verdict, "expected " + std::string(verdict) + ", got " +
                                    proof.verdict + ": " + proof.detail);
    check(proof.engine == engine, "unexpected engine: " + proof.engine + ": " + proof.detail);
    check(proof.detail.find("\"reason\"") != std::string::npos, "missing JSON reason");
    if (!engine.empty())
        check(proof.discharge.find("bounded QF_BV") != std::string::npos, "missing bounded QF_BV discharge");
    return proof;
}

constexpr auto solver = "headstone/SMTLIB2";

void test_positional_inputs(const Model &model) {
    // Neither raw SSA names nor equal names on opposite sides determine the
    // match: names differ at each position and are exchanged between sides.
    const auto source = program(R"json(
        {"op":"add","result":"value","type":"i8","args":["arg1",{"imm":0,"type":"i8"}]},
        {"op":"ret","args":["value"]}
    )json", R"json([{"id":"arg1","type":"i8"},{"id":"x ) (check-sat)","type":"i8"}])json");
    auto candidate = program(R"json(
        {"op":"copy","result":"value","type":"i8","args":["x ) (check-sat)"]},
        {"op":"ret","args":["value"]}
    )json", R"json([{"id":"x ) (check-sat)","type":"i8"},{"id":"arg1","type":"i8"}])json");
    expect(compare_ssa_programs(model, source, candidate), "proved", solver);

    candidate.blocks[0].instructions[0].args[0].value = std::string("arg1");
    const auto result = compare_ssa_programs(model, source, candidate);
    const auto &proof = expect(result, "disproved", solver);
    check(proof.detail.find("counterexample") != std::string::npos, "missing counterexample reason");
}

void test_wrapping_arithmetic(const Model &model) {
    const auto source = program(R"json(
        {"op":"const","result":"max","type":"i8","args":[{"imm":127,"type":"i8"}]},
        {"op":"add","result":"a","type":"i8","args":["max",{"imm":3,"type":"i8"}]},
        {"op":"sub","result":"b","type":"i8","args":["a",{"imm":1,"type":"i8"}]},
        {"op":"mul","result":"c","type":"i8","args":["b",{"imm":3,"type":"i8"}]},
        {"op":"eq","result":"d","type":"i1","args":["c",{"imm":-125,"type":"i8"}]},
        {"op":"ret","args":["d"]}
    )json");
    const auto candidate = program(R"({"op":"ret","args":[{"imm":1,"type":"i1"}]})");
    expect(compare_ssa_programs(model, source, candidate), "proved", solver);
}

void test_branch_phi(const Model &model) {
    constexpr auto parameters = R"([{"id":"condition","type":"i1"},{"id":"x","type":"i8"}])";
    auto source = program(R"json({"op":"branch","args":["condition"],"targets":["join ) (check-sat)","inc"]})json",
                          parameters);
    // The entry is always reached, but its edge to the join is only taken
    // conditionally. Put that edge first so a block-based selector would
    // always pick x. List the join before its predecessor and entry.
    source.blocks.insert(source.blocks.begin(), {"join ) (check-sat)", {
        {"phi", "merged", "i8", {}, {}, {{"entry", {std::string("x"), {}}},
                                        {"inc", {std::string("next"), {}}}}},
        {"ret", {}, {}, {{std::string("merged"), {}}}, {}, {}}
    }});
    source.blocks.push_back({"inc", {
        {"add", "next", "i8", {{std::string("x"), {}}, {std::int64_t{1}, "i8"}}, {}, {}},
        {"jump", {}, {}, {}, {"join ) (check-sat)"}, {}}
    }});

    auto candidate = source;
    candidate.blocks[0].instructions = {{"ret", {}, {}, {{std::string("x"), {}}}, {}, {}}};
    candidate.blocks[2].instructions.back() = {"ret", {}, {}, {{std::string("next"), {}}}, {}, {}};
    expect(compare_ssa_programs(model, source, candidate), "proved", solver);

    // Cross-check the symbolic proof with the concrete evaluator on the whole
    // i1 × i8 domain, including wraparound on the increment arm.
    for (std::uint64_t condition = 0; condition < 2; ++condition) {
        for (std::uint64_t x = 0; x < 256; ++x) {
            const std::array input{condition, x};
            const auto expected = condition ? x : (x + 1) & std::uint64_t{255};
            for (const auto *endpoint : {&source, &candidate}) {
                const auto run = evaluate_ssa_program(model, *endpoint, input, 8);
                check(run.status == SsaEvaluationStatus::returned && run.result &&
                          run.result->width == 8 && run.result->bits == expected,
                      "concrete evaluation disagrees with branch/phi fixture");
            }
        }
    }

    // Exercise both polarities of an incoming conditional edge to the phi.
    auto &targets = candidate.blocks[1].instructions.back().targets;
    std::swap(targets[0], targets[1]);
    expect(compare_ssa_programs(model, source, candidate), "disproved", solver);
    auto &source_targets = source.blocks[1].instructions.back().targets;
    std::swap(source_targets[0], source_targets[1]);
    expect(compare_ssa_programs(model, source, candidate), "proved", solver);

    candidate.blocks[0].instructions.back().args[0] = {std::int64_t{0}, "i16"};
    expect(compare_ssa_programs(model, source, candidate), "unknown", "");
    candidate.blocks[0].instructions.back().args.clear();
    expect(compare_ssa_programs(model, source, candidate), "unknown", "");
}

void test_reconverging_paths(const Model &model) {
    // The join is reached via either arm of split, but never when c is true.
    // This checks the OR at the join and the reach guard on split's edges.
    const auto source = parse_ssa_program(R"({
        "protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry",
        "parameters":[{"id":"c","type":"i1"},{"id":"d","type":"i1"}],
        "blocks":[
            {"id":"entry","instructions":[{"op":"branch","args":["c"],"targets":["yes","split"]}]},
            {"id":"split","instructions":[{"op":"branch","args":["d"],"targets":["left","right"]}]},
            {"id":"left","instructions":[{"op":"jump","targets":["join"]}]},
            {"id":"right","instructions":[{"op":"jump","targets":["join"]}]},
            {"id":"join","instructions":[{"op":"ret","args":[{"imm":0,"type":"i1"}]}]},
            {"id":"yes","instructions":[{"op":"ret","args":[{"imm":1,"type":"i1"}]}]}
        ]
    })");
    const auto candidate = program(R"({"op":"ret","args":["c"]})",
                                   R"([{"id":"c","type":"i1"},{"id":"d","type":"i1"}])");
    expect(compare_ssa_programs(model, source, candidate), "proved", solver);
}

void test_unsupported(const Model &model) {
    const auto source = program(R"({"op":"ret","args":[{"imm":0,"type":"i8"}]})",
                                R"([{"id":"x","type":"i1"},{"id":"y","type":"i8"}])");
    auto candidate = source;
    std::swap(candidate.parameters[0], candidate.parameters[1]);
    expect(compare_ssa_programs(model, source, candidate), "unknown", "");

    candidate = source;
    candidate.blocks[0].instructions[0].args[0].type = "i16";
    expect(compare_ssa_programs(model, source, candidate), "unknown", "");

    candidate = source;
    candidate.blocks[0].instructions[0].args.clear();
    expect(compare_ssa_programs(model, source, candidate), "unknown", "");

    candidate = source;
    const auto terminal = candidate.blocks[0].instructions.back();
    candidate.blocks[0].instructions[0] = {"jump", {}, {}, {}, {"exit"}, {}};
    candidate.blocks.push_back({"exit", {terminal}});
    expect(compare_ssa_programs(model, candidate, source), "proved", solver);

    candidate.blocks.push_back({"disconnected", {terminal}});
    auto comparison = compare_ssa_programs(model, source, candidate);
    const auto &disconnected = expect(comparison, "unknown", "");
    check(disconnected.detail.find("reachable") != std::string::npos, "missing reachability reason");
    candidate.blocks.pop_back();

    candidate.blocks[0].instructions[0].targets = {"loop"};
    candidate.blocks.push_back({"loop", {{"branch", {}, {}, {{std::string("x"), {}}}, {"loop", "exit"}, {}}}});
    comparison = compare_ssa_programs(model, source, candidate);
    const auto &cyclic = expect(comparison, "unknown", "");
    check(cyclic.detail.find("cycles") != std::string::npos, "missing cycle reason");
}

void test_graph_limits(const Model &model) {
    const auto source = program(R"({"op":"ret","args":[{"imm":0,"type":"i8"}]})");
    auto candidate = source;
    for (unsigned i = 1; i < 16; ++i) {
        const auto id = "block" + std::to_string(i);
        candidate.blocks.back().instructions.back() = {"jump", {}, {}, {}, {id}, {}};
        candidate.blocks.push_back({id, source.blocks[0].instructions});
    }
    for (unsigned i = 0; i < 48; ++i) {
        auto &instructions = candidate.blocks[i % 16].instructions;
        instructions.insert(instructions.begin(), {"const", "v" + std::to_string(i), "i8",
                                                   {{std::int64_t{0}, "i8"}}, {}, {}});
    }
    expect(compare_ssa_programs(model, source, candidate), "proved", solver);

    auto extended = candidate;
    auto &instructions = extended.blocks[0].instructions;
    instructions.insert(instructions.begin(), {"const", "v48", "i8", {{std::int64_t{0}, "i8"}}, {}, {}});
    const auto too_many_instructions = compare_ssa_programs(model, source, extended);
    check(expect(too_many_instructions, "unknown", "").detail.find("64 instructions") != std::string::npos,
          "missing total instruction limit reason");

    candidate.blocks.back().instructions.back() = {"jump", {}, {}, {}, {"extra"}, {}};
    candidate.blocks.push_back({"extra", source.blocks[0].instructions});
    const auto too_many_blocks = compare_ssa_programs(model, source, candidate);
    check(expect(too_many_blocks, "unknown", "").detail.find("16 blocks") != std::string::npos,
          "missing block limit reason");
}

void test_solver_limit(const Model &model) {
    // Reassociating a product of three symbolic 64-bit inputs exceeds the current
    // proof adapter's work budget despite both programs fitting the subset.
    constexpr auto parameters = R"([{"id":"a","type":"i64"},{"id":"b","type":"i64"},{"id":"c","type":"i64"}])";
    const auto source = program(R"(
        {"op":"mul","result":"ab","type":"i64","args":["a","b"]},
        {"op":"mul","result":"abc","type":"i64","args":["ab","c"]},
        {"op":"ret","args":["abc"]}
    )", parameters);
    const auto candidate = program(R"(
        {"op":"mul","result":"bc","type":"i64","args":["b","c"]},
        {"op":"mul","result":"abc","type":"i64","args":["a","bc"]},
        {"op":"ret","args":["abc"]}
    )", parameters);
    expect(compare_ssa_programs(model, source, candidate), "unknown", solver);
}

void test_repeated_uses(const Model &model) {
    constexpr auto parameters = R"([{"id":"x","type":"i8"}])";
    auto source = program(R"({"op":"ret","args":["x"]})", parameters);
    auto &instructions = source.blocks.front().instructions;
    instructions.clear();
    std::string value = "x";
    for (unsigned i = 0; i < 50; ++i) {
        std::string next = "v" + std::to_string(i);
        instructions.push_back({"add", next, "i8", {{value, {}}, {value, {}}}, {}, {}});
        value = std::move(next);
    }
    instructions.push_back({"ret", {}, {}, {{value, {}}}, {}, {}});
    const auto zero = program(R"({"op":"ret","args":[{"imm":0,"type":"i8"}]})", parameters);
    // Expanding each SSA use textually here would require 2^50 copies of x
    // before solver limits could apply. A bounded answer is required; the
    // doubling chain wraps to zero, so a disproof would be incorrect.
    const auto comparison = compare_ssa_programs(model, source, zero);
    const auto expected = comparison.proof && comparison.proof->verdict == "proved" ? "proved" : "unknown";
    expect(comparison, expected, solver);
}

void test_invalid(const Model &model) {
    const auto valid = program(R"({"op":"ret","args":[{"imm":0,"type":"i8"}]})");
    const auto invalid = program(R"({"op":"ret","args":["missing"]})");
    const auto source = compare_ssa_programs(model, invalid, valid);
    check(!source.proof && source.source_diagnostics.size() == 1 && source.candidate_diagnostics.empty(),
          "invalid source should have only source diagnostics and no proof");
    const auto &diagnostic = source.source_diagnostics.front();
    check(diagnostic.code == "undefined" && diagnostic.block == "entry" && diagnostic.instruction == 0,
          "source diagnostic lost the SSA code or location");

    const auto candidate = compare_ssa_programs(model, valid, invalid);
    check(!candidate.proof && candidate.source_diagnostics.empty() && candidate.candidate_diagnostics.size() == 1,
          "invalid candidate should have only candidate diagnostics and no proof");

    const auto both = compare_ssa_programs(model, invalid, invalid);
    check(!both.proof && both.source_diagnostics.size() == 1 && both.candidate_diagnostics.size() == 1,
          "both invalid programs should be verified before skipping proof");
}

} // namespace

int main() {
    try {
        const auto model = build({"gssa", "graphical", {"control.lua", R"lua(
            return { name = "gssa", kind = "graphical" }
        )lua"}, {}});
        test_positional_inputs(model);
        test_wrapping_arithmetic(model);
        test_branch_phi(model);
        test_reconverging_paths(model);
        test_unsupported(model);
        test_graph_limits(model);
        test_solver_limit(model);
        test_repeated_uses(model);
        test_invalid(model);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
