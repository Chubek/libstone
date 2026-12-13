#include <dynamo/ssa_rewrite.hpp>

#include <algorithm>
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

const SsaProgram &proved(const Model &model, const SsaRewriteResult &result) {
    check(result.status == SsaRewriteStatus::proved && result.candidate &&
              result.comparison.proof && result.comparison.proof->verdict == "proved",
          "changed candidate requires a proved return-value comparison");
    check(result.comparison.source_diagnostics.empty() &&
              result.comparison.candidate_diagnostics.empty() &&
              verify_ssa_program(model, *result.candidate).empty(),
          "proved endpoints must pass structural verification");
    return *result.candidate;
}

void unchanged(const SsaRewriteResult &result, const std::vector<SsaRewriteStep> &steps) {
    check(result.status == SsaRewriteStatus::unchanged && result.steps == steps,
          "inapplicable passes must report zero changes");
    check(!result.candidate && !result.comparison.proof && result.removed == 0,
          "unchanged pipeline releases neither a candidate nor a proof");
}

void invalid(const SsaRewriteResult &result, std::string_view code) {
    check(result.status == SsaRewriteStatus::invalid && !result.candidate &&
              !result.comparison.proof && result.steps.empty() && result.removed == 0,
          "invalid input must be rejected before any pass runs");
    check(std::any_of(result.comparison.source_diagnostics.begin(),
                      result.comparison.source_diagnostics.end(),
                      [code](const SsaDiagnostic &d) { return d.code == code; }),
          "invalid source must retain its diagnostic");
}

void test_catalogue_fixture(const Model &model, const fs::path &contracts) {
    const auto source = parse_ssa_program(read(contracts / "ssa.catalogue.json").text);
    const auto result = apply(model, source,
                             {"const-prop", "algebraic", "cse", "copy-prop", "rooted-dce"});
    const auto &candidate = proved(model, result);
    check(result.steps == std::vector<SsaRewriteStep>({{"const-prop", 2}, {"algebraic", 2},
              {"cse", 1}, {"copy-prop", 3}, {"rooted-dce", 2}}) && result.removed == 6,
          "new passes compose and count their own changes");
    const auto &instructions = candidate.blocks.at(0).instructions;
    check(instructions.size() == 3 && instructions[0].op == "add" &&
              std::get<std::string>(instructions[0].args[0].value) == "x" &&
              std::get<std::string>(instructions[1].args[0].value) == "first" &&
              std::get<std::string>(instructions[1].args[1].value) == "first" &&
              instructions[2].op == "ret",
          "CSE redirects both uses to the earlier expression");
    unchanged(apply(model, candidate, {"const-prop", "algebraic", "cse"}),
              {{"const-prop", 0}, {"algebraic", 0}, {"cse", 0}});

    // DCE cannot drop constants before propagation makes them unused.
    const auto ordered = apply(model, source, {"rooted-dce", "const-prop", "algebraic"});
    const auto &partial = proved(model, ordered);
    check(ordered.steps == std::vector<SsaRewriteStep>({{"rooted-dce", 0},
              {"const-prop", 2}, {"algebraic", 2}}) && ordered.removed == 0 &&
              partial.blocks[0].instructions.size() == source.blocks[0].instructions.size(),
          "passes run in the requested order without an implicit cleanup");
}

void test_constant_operands(const Model &model) {
    const SsaProgram source{
        "gssa", "entry", {},
        {{"entry", {
            {"const", "k", "i8", {immediate(-128, "i8")}, {}, {}},
            {"copy", "alias", "i8", {value("k")}, {}, {}},
            {"add", "sum", "i8", {value("k"), value("k")}, {}, {}},
            {"eq", "same", "i1", {value("k"), value("k")}, {}, {}},
            {"const", "condition", "i1", {immediate(1, "i1")}, {}, {}},
            {"branch", {}, {}, {value("condition")}, {"left", "right"}, {}}}},
         {"left", {{"ret", {}, {}, {value("sum")}, {}, {}}}},
         {"right", {{"ret", {}, {}, {value("alias")}, {}, {}}}}},
    };
    const auto result = apply(model, source, {"const-prop"});
    const auto &candidate = proved(model, result);
    const auto &instructions = candidate.blocks[0].instructions;
    check(result.steps == std::vector<SsaRewriteStep>{{"const-prop", 4}} && result.removed == 0,
          "constant propagation counts instructions, not individual operand uses");
    check(std::get<std::int64_t>(instructions[1].args[0].value) == -128 &&
              instructions[1].args[0].type == "i8" &&
              std::get<std::int64_t>(instructions[2].args[1].value) == -128 &&
              std::get<std::int64_t>(instructions[3].args[0].value) == -128 &&
              std::get<std::int64_t>(instructions[5].args[0].value) == 1 &&
              instructions[5].args[0].type == "i1",
          "copies, arithmetic, equality and branch conditions accept typed literals");
    auto returned = source;
    returned.blocks.resize(1);
    returned.blocks[0].instructions.resize(1);
    returned.blocks[0].instructions.push_back({"ret", {}, {}, {value("k")}, {}, {}});
    const auto ret_result = apply(model, returned, {"const-prop", "rooted-dce"});
    const auto &ret = proved(model, ret_result).blocks[0].instructions;
    check(ret.size() == 1 && ret[0].op == "ret" && ret[0].args[0].type == "i8" &&
              std::get<std::int64_t>(ret[0].args[0].value) == -128 && ret_result.removed == 1,
          "propagating a return literal lets DCE drop the definition");
}

void test_algebraic_rules(const Model &model) {
    for (const std::string type : {"i1", "i8", "i16", "i32", "i64"}) {
        for (const auto op : {"add", "sub", "mul"}) {
            const auto neutral = op == std::string_view("mul") ? 1 : 0;
            const SsaProgram source{
                "gssa", "entry", {{"x", type}},
                {{"entry", {{op, "result", type, {value("x"), immediate(neutral, type)}, {}, {}},
                            {"ret", {}, {}, {value("result")}, {}, {}}}}},
            };
            const auto result = apply(model, source, {"algebraic"});
            const auto &inst = proved(model, result).blocks[0].instructions[0];
            check(inst.op == "copy" && inst.result == "result" && inst.type == type &&
                      inst.args.size() == 1 && std::get<std::string>(inst.args[0].value) == "x",
                  "typed modular identity becomes a copy without changing the result ID");
        }
        const SsaProgram zero{
            "gssa", "entry", {{"x", type}},
            {{"entry", {{"mul", "result", type, {value("x"), immediate(0, type)}, {}, {}},
                        {"ret", {}, {}, {value("result")}, {}, {}}}}},
        };
        const auto result = apply(model, zero, {"algebraic"});
        const auto &inst = proved(model, result).blocks[0].instructions[0];
        check(inst.op == "const" && inst.args[0].type == type &&
                  std::get<std::int64_t>(inst.args[0].value) == 0,
              "multiplication by zero becomes a typed zero at every width");
        for (const auto &operand : {value("x"), immediate(1, type)}) {
            auto equal = zero;
            equal.blocks[0].instructions[0] = {"eq", "result", "i1", {operand, operand}, {}, {}};
            const auto eq_result = apply(model, equal, {"algebraic"});
            const auto &eq = proved(model, eq_result).blocks[0].instructions[0];
            check(eq.op == "const" && eq.type == "i1" && eq.args[0].type == "i1" &&
                      std::get<std::int64_t>(eq.args[0].value) == 1,
                  "reflexive equality of references and immediates produces i1 one");
        }
    }
    const SsaProgram source{
        "gssa", "entry", {{"x", "i8"}, {"y", "i8"}},
        {{"entry", {
            {"add", "a", "i8", {value("x"), immediate(1, "i8")}, {}, {}},
            {"sub", "s", "i8", {immediate(0, "i8"), value("x")}, {}, {}},
            {"mul", "m", "i8", {value("x"), immediate(2, "i8")}, {}, {}},
            {"eq", "e", "i1", {value("x"), value("y")}, {}, {}},
            {"ret", {}, {}, {value("a")}, {}, {}}}}},
    };
    unchanged(apply(model, source, {"algebraic"}), {{"algebraic", 0}});
}

void test_cse_operations(const Model &model) {
    for (const auto op : {"const", "copy", "add", "sub", "mul", "eq"}) {
        std::vector<SsaOperand> operands{value("x"), immediate(2, "i8")};
        const std::string type = op == std::string_view("eq") ? "i1" : "i8";
        if (op == std::string_view("const"))
            operands = {immediate(2, "i8")};
        else if (op == std::string_view("copy"))
            operands = {value("x")};
        const SsaProgram source{
            "gssa", "entry", {{"x", "i8"}},
            {{"entry", {{op, "first", type, operands, {}, {}},
                        {op, "second", type, operands, {}, {}},
                        {op, "third", type, operands, {}, {}},
                        {"ret", {}, {}, {value("third")}, {}, {}}}}},
        };
        const auto result = apply(model, source, {"cse"});
        const auto &instructions = proved(model, result).blocks[0].instructions;
        check(result.steps == std::vector<SsaRewriteStep>{{"cse", 2}} && result.removed == 2 &&
                  instructions.size() == 2 && instructions[0].result == "first" &&
                  std::get<std::string>(instructions[1].args[0].value) == "first",
              "each pure expression kind reuses the earliest identical result");
    }
    const SsaProgram distinct{
        "gssa", "entry", {{"x", "i8"}, {"y", "i8"}},
        {{"entry", {
            {"add", "a", "i8", {value("x"), value("y")}, {}, {}},
            {"add", "b", "i8", {value("y"), value("x")}, {}, {}},
            {"sub", "c", "i8", {value("x"), value("y")}, {}, {}},
            {"add", "d", "i8", {value("x"), immediate(2, "i8")}, {}, {}},
            {"add", "e", "i8", {value("x"), immediate(3, "i8")}, {}, {}},
            {"const", "k8", "i8", {immediate(2, "i8")}, {}, {}},
            {"const", "k16", "i16", {immediate(2, "i16")}, {}, {}},
            {"copy", "alias", "i8", {value("x")}, {}, {}},
            {"add", "f", "i8", {value("alias"), value("y")}, {}, {}},
            {"ret", {}, {}, {value("a")}, {}, {}}}}},
    };
    unchanged(apply(model, distinct, {"cse"}), {{"cse", 0}});
}

void test_block_boundaries(const Model &model) {
    // Matching expressions on sibling branches cannot dominate one another.
    auto source = parse_ssa_program(R"({
        "protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry",
        "parameters":[{"id":"condition","type":"i1"},{"id":"x","type":"i8"}],
        "blocks":[
            {"id":"entry","instructions":[
                {"op":"const","result":"k","type":"i8","args":[{"imm":2,"type":"i8"}]},
                {"op":"branch","args":["condition"],"targets":["left","right"]}]},
            {"id":"left","instructions":[
                {"op":"add","result":"l","type":"i8","args":["x","k"]},
                {"op":"jump","targets":["join"]}]},
            {"id":"right","instructions":[
                {"op":"add","result":"r","type":"i8","args":["x","k"]},
                {"op":"jump","targets":["join"]}]},
            {"id":"join","instructions":[
                {"op":"phi","result":"merged","type":"i8","incoming":[
                    {"block":"left","value":"l"},{"block":"right","value":"r"}]},
                {"op":"ret","args":["merged"]}]}
        ]})");
    unchanged(apply(model, source, {"const-prop", "cse"}), {{"const-prop", 0}, {"cse", 0}});

    // A block-local duplicate may have valid uses on successor phi edges.
    source.blocks[1].instructions.insert(source.blocks[1].instructions.begin() + 1,
        {"add", "duplicate", "i8", {value("x"), value("k")}, {}, {}});
    source.blocks[3].instructions[0].incoming[0].value = value("duplicate");
    const auto result = apply(model, source, {"cse"});
    const auto &candidate = proved(model, result);
    check(result.removed == 1 && candidate.blocks[1].instructions.size() == 2 &&
              std::get<std::string>(candidate.blocks[3].instructions[0].incoming[0].value.value) == "l",
          "CSE rewrites successor phi edge uses without matching across blocks");

    // Moving a use from its incoming edge to the join is invalid dominance.
    source.blocks[3].instructions[1].args = {value("duplicate")};
    for (const auto pass : {"const-prop", "algebraic", "cse"})
        invalid(apply(model, source, {pass}), "dominance");

    const SsaProgram edge_constant{
        "gssa", "entry", {},
        {{"entry", {{"const", "k", "i8", {immediate(7, "i8")}, {}, {}},
                    {"jump", {}, {}, {}, {"exit"}, {}}}},
         {"exit", {{"phi", "merged", "i8", {}, {}, {{"entry", value("k")}}},
                   {"ret", {}, {}, {value("merged")}, {}, {}}}}},
    };
    unchanged(apply(model, edge_constant, {"const-prop"}), {{"const-prop", 0}});
}

void test_invalid_types_and_order(const Model &model) {
    SsaProgram source{
        "gssa", "entry", {{"x", "i8"}},
        {{"entry", {{"add", "sum", "i8", {value("x"), immediate(0, "i16")}, {}, {}},
                    {"ret", {}, {}, {value("sum")}, {}, {}}}}},
    };
    for (const auto pass : {"const-prop", "algebraic", "cse"})
        invalid(apply(model, source, {pass}), "type");
    source.blocks[0].instructions[0] = {"eq", "sum", "i8", {value("x"), value("x")}, {}, {}};
    invalid(apply(model, source, {"algebraic"}), "type");
    source.blocks[0].instructions = {
        {"add", "sum", "i8", {value("x"), value("k")}, {}, {}},
        {"const", "k", "i8", {immediate(0, "i8")}, {}, {}},
        {"ret", {}, {}, {value("sum")}, {}, {}}};
    invalid(apply(model, source, {"const-prop", "algebraic", "cse"}), "dominance");
}

void test_final_proof_unknown(const Model &model) {
    // Two i8 parameters make the small-domain solver enumerate 2^16 inputs.
    // This live chain fits the SSA bounds but exceeds the fixed proof work
    // budget. The algebraic identity is sound; an incomplete proof still
    // cannot release the candidate or count any of its removals.
    SsaProgram source{
        "gssa", "entry", {{"x", "i8"}, {"y", "i8"}},
        {{"entry", {{"const", "dead", "i8", {immediate(9, "i8")}, {}, {}},
                    {"add", "v0", "i8", {value("x"), value("y")}, {}, {}}}}},
    };
    auto &instructions = source.blocks[0].instructions;
    for (unsigned i = 1; i <= 50; ++i)
        instructions.push_back({"add", "v" + std::to_string(i), "i8",
            {value("v" + std::to_string(i - 1)), immediate(1, "i8")}, {}, {}});
    instructions.push_back({"add", "result", "i8", {value("v50"), immediate(0, "i8")}, {}, {}});
    instructions.push_back({"ret", {}, {}, {value("result")}, {}, {}});
    const auto result = apply(model, source,
        {"const-prop", "algebraic", "cse", "copy-prop", "rooted-dce"});
    check(result.status == SsaRewriteStatus::rejected && result.comparison.proof &&
              result.comparison.proof->verdict == "unknown" &&
              result.comparison.proof->engine == "headstone/SMTLIB2",
          "the final proof can exhaust its budget on a valid changed program");
    check(result.comparison.source_diagnostics.empty() &&
              result.comparison.candidate_diagnostics.empty() &&
              result.steps == std::vector<SsaRewriteStep>({{"const-prop", 0}, {"algebraic", 1},
                  {"cse", 0}, {"copy-prop", 1}, {"rooted-dce", 1}}),
          "all passes run and final structural verification succeeds before proof exhaustion");
    check(!result.candidate && result.removed == 0,
          "an unknown final proof must withhold the candidate and removal count");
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

void test_folding_through_copies(const Model &model) {
    const SsaProgram program{
        "gssa", "entry", {{"x", "i8"}},
        {{"entry", {
            {"const", "base", "i8", {immediate(127, "i8")}, {}, {}},
            {"copy", "first", "i8", {value("base")}, {}, {}},
            {"copy", "second", "i8", {value("first")}, {}, {}},
            {"copy", "one", "i8", {immediate(1, "i8")}, {}, {}},
            {"add", "wrapped", "i8", {value("second"), value("one")}, {}, {}},
            {"copy", "again", "i8", {value("wrapped")}, {}, {}},
            {"eq", "same", "i1", {value("again"), immediate(-128, "i8")}, {}, {}},
            {"copy", "unknown", "i8", {value("x")}, {}, {}},
            {"add", "dynamic", "i8", {value("unknown"), value("one")}, {}, {}},
            {"ret", {}, {}, {value("same")}, {}, {}}}}},
    };
    const auto result = apply(model, program, {"const-fold"});
    const auto &instructions = proved(model, result).blocks[0].instructions;
    check(result.steps == std::vector<SsaRewriteStep>{{"const-fold", 2}},
          "fold arithmetic and equality through copies without counting the copies");
    check(instructions[4].op == "const" &&
              std::get<std::int64_t>(instructions[4].args[0].value) == -128 &&
              instructions[6].op == "const" &&
              std::get<std::int64_t>(instructions[6].args[0].value) == 1 &&
              instructions[8].op == "add",
          "copy chains preserve wrapped constants while unknown copies stay dynamic");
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
    check(names.size() == 8 && names[0] == "rooted-dce" && names[1] == "const-fold" &&
              names[2] == "copy-prop" && names[3] == "const-prop" &&
              names[4] == "algebraic" && names[5] == "cse" && names[6] == "loop-algebraic" &&
              names[7] == "branch-constants",
          "pass catalogue is stable");
    for (const auto name : names)
        check(is_ssa_rewrite_pass(name), "all catalogued passes are accepted");
    check(is_ssa_rewrite_pass("copy-prop") && !is_ssa_rewrite_pass("copy_prop"),
          "pass names are matched exactly");
}

void run(const fs::path &example) {
    const auto model = build({"gssa", "graphical", read(example / "facets" / "ir.gssa.lua"), {}});
    const auto contracts = example / "contracts";
    test_pass_catalogue();
    test_catalogue_fixture(model, contracts);
    test_constant_operands(model);
    test_algebraic_rules(model);
    test_cse_operations(model);
    test_block_boundaries(model);
    test_invalid_types_and_order(model);
    test_final_proof_unknown(model);
    test_optimize_fixture(model, contracts);
    test_dead_code_fixture(model, contracts);
    test_folding_wraps(model);
    test_folding_through_copies(model);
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
