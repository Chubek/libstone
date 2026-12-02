#include <dynamo/ssa_rewrite.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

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

SsaOperand value(std::string id) { return {std::move(id), {}}; }

SsaOperand immediate(std::int64_t number, std::string type) {
    return {number, std::move(type)};
}

SsaRewriteResult apply(const Model &model, const SsaProgram &source,
                      std::initializer_list<std::string> names) {
    const std::vector<std::string> order(names);
    return rewrite_ssa_pipeline(model, source, order);
}

void test_optimize_fixture(const Model &model, const fs::path &contracts) {
    const auto program = parse_ssa_program(read(contracts / "ssa.optimize.json").text);
    const auto result = apply(model, program, {"const-fold", "copy-prop", "rooted-dce"});
    check(result.status == SsaRewriteStatus::proved, "pipeline proves its candidate");
    check(result.rule == "const-fold,copy-prop,rooted-dce", "pipeline records its order");
    check(result.removed == 3, "pipeline counts the instructions it dropped");
    check(result.steps == std::vector<SsaRewriteStep>({{"const-fold", 1}, {"copy-prop", 1},
                                                       {"rooted-dce", 2}}),
          "each pass reports its own change count");
    check(result.candidate.has_value(), "proved pipeline releases a candidate");
    const auto &instructions = result.candidate->blocks.at(0).instructions;
    check(instructions.size() == 3, "candidate keeps only live instructions");
    check(instructions[0].op == "const" && std::holds_alternative<std::int64_t>(
              instructions[0].args.at(0).value) &&
              std::get<std::int64_t>(instructions[0].args.at(0).value) == 5,
          "constant arithmetic folds to a literal");
    check(instructions[1].op == "add", "non-constant arithmetic is kept");
    check(instructions[2].op == "ret" &&
              std::get<std::string>(instructions[2].args.at(0).value) == "sum",
          "copy propagation rewrites the return operand");
    check(verify_ssa_program(model, *result.candidate).empty(), "candidate verifies");
}

void test_dead_code_fixture(const Model &model, const fs::path &contracts) {
    const auto program = parse_ssa_program(read(contracts / "ssa.dead-code.json").text);
    const auto result = rewrite_ssa_rooted_dce(model, program);
    check(result.status == SsaRewriteStatus::proved, "rooted-dce still proves its candidate");
    check(result.rule == "rooted-dce" && result.steps.size() == 1,
          "rooted-dce remains a one-pass pipeline");
    check(result.removed == 2, "rooted-dce counts removed definitions");
}

void test_folding_wraps(const Model &model) {
    const SsaProgram program{
        "gssa", "entry", {},
        {{"entry",
          {{"const", "a", "i8", {immediate(127, "i8")}, {}, {}},
           {"add", "b", "i8", {value("a"), immediate(1, "i8")}, {}, {}},
           {"ret", {}, {}, {value("b")}, {}, {}}}}},
    };
    const auto result = apply(model, program, {"const-fold"});
    check(result.status == SsaRewriteStatus::proved, "wrapping fold is proved equivalent");
    const auto &folded = result.candidate->blocks.at(0).instructions.at(1);
    check(folded.op == "const" && std::get<std::int64_t>(folded.args.at(0).value) == -128,
          "i8 addition wraps and is stored as a signed literal");
}

void test_copy_across_phi(const Model &model) {
    const SsaProgram program{
        "gssa", "entry", {{"condition", "i1"}},
        {
            {"entry", {{"branch", {}, {}, {value("condition")}, {"left", "right"}, {}}}},
            {"left",
             {{"const", "left_value", "i32", {immediate(10, "i32")}, {}, {}},
              {"copy", "alias", "i32", {value("left_value")}, {}, {}},
              {"jump", {}, {}, {}, {"join"}, {}}}},
            {"right",
             {{"const", "right_value", "i32", {immediate(20, "i32")}, {}, {}},
              {"jump", {}, {}, {}, {"join"}, {}}}},
            {"join",
             {{"phi", "merged", "i32", {}, {}, {{"left", value("alias")},
                                                {"right", value("right_value")}}},
              {"ret", {}, {}, {value("merged")}, {}, {}}}},
        },
    };
    const auto result = apply(model, program, {"copy-prop", "rooted-dce"});
    check(result.status == SsaRewriteStatus::proved, "copy propagation across a phi is proved");
    check(result.steps.at(0) == SsaRewriteStep{"copy-prop", 1}, "one copy is propagated");
    const auto &phi = result.candidate->blocks.at(3).instructions.at(0);
    check(std::get<std::string>(phi.incoming.at(0).value.value) == "left_value",
          "the phi reads the copied value on its incoming edge");
}

void test_unchanged_and_unknown(const Model &model) {
    const SsaProgram program{
        "gssa", "entry", {{"x", "i8"}},
        {{"entry", {{"ret", {}, {}, {value("x")}, {}, {}}}}},
    };
    const auto result = apply(model, program, {"const-fold", "copy-prop", "rooted-dce"});
    check(result.status == SsaRewriteStatus::unchanged, "a no-op pipeline is unchanged");
    check(!result.candidate && !result.comparison.proof && result.removed == 0,
          "unchanged output carries no candidate or proof");
    check(result.steps.size() == 3, "unchanged output still reports every pass");

    bool rejected = false;
    try {
        apply(model, program, {"rooted-dce", "not-a-pass"});
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected, "an unknown pass is an argument error");
}

void test_pass_catalogue() {
    const auto names = ssa_rewrite_pass_names();
    check(names.size() == 3 && names[0] == "rooted-dce" && names[1] == "const-fold" &&
              names[2] == "copy-prop",
          "pass catalogue is stable");
    check(is_ssa_rewrite_pass("copy-prop") && !is_ssa_rewrite_pass("copy_prop"),
          "pass names are matched exactly");
}

void run(const fs::path &example) {
    const auto model = build({"gssa", "graphical", read(example / "facets" / "ir.gssa.lua"), {}});
    const auto contracts = example / "contracts";
    test_pass_catalogue();
    test_optimize_fixture(model, contracts);
    test_dead_code_fixture(model, contracts);
    test_folding_wraps(model);
    test_copy_across_phi(model);
    test_unchanged_and_unknown(model);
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
