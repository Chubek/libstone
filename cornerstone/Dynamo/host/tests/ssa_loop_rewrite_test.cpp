#include <dynamo/ssa_evaluate.hpp>
#include <dynamo/ssa_rewrite.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace dynamo;
namespace fs = std::filesystem;

void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

Source read(const fs::path &path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), {}}};
}

SsaOperand ref(std::string id) { return {std::move(id), {}}; }
SsaOperand imm(std::int64_t number, std::string type = "i8") { return {number, std::move(type)}; }

SsaRewriteResult apply(const Model &model, const SsaProgram &source,
                       std::initializer_list<std::string> passes = {"loop-algebraic"}) {
    return rewrite_ssa_pipeline(model, source, std::vector<std::string>(passes));
}

const SsaProgram &certified(const Model &model, const SsaRewriteResult &result, std::size_t changed) {
    check(result.status == SsaRewriteStatus::certified && result.candidate &&
          result.certificate && result.certificate->rule == "loop-algebraic.v1" &&
          result.certificate->checked == changed && !result.comparison.proof && result.removed == 0,
          "release requires a structural certificate separate from an SMT verdict");
    check(result.comparison.source_diagnostics.empty() && result.comparison.candidate_diagnostics.empty() &&
          verify_ssa_program(model, *result.candidate).empty(), "certified endpoints must verify");
    return *result.candidate;
}

void refused(const SsaRewriteResult &result) {
    check(result.status == SsaRewriteStatus::rejected && !result.candidate && !result.certificate &&
          result.removed == 0 && result.comparison.proof && result.comparison.proof->verdict == "unknown",
          "unsupported pipeline must not release on unknown");
}

void test_fixture_and_execution(const Model &model, const SsaProgram &source) {
    const auto result = apply(model, source, {"loop-algebraic", "loop-algebraic"});
    const auto &candidate = certified(model, result, 4);
    check(result.steps == std::vector<SsaRewriteStep>{{"loop-algebraic", 4}, {"loop-algebraic", 0}},
          "repeating the pass is idempotent and reports both steps");
    check(candidate.blocks[0].instructions[0].op == "add" &&
          candidate.blocks[2].instructions[0].op == "copy" &&
          candidate.blocks[2].instructions[1].op == "sub", "only cyclic identities change");
    const auto noop = apply(model, candidate);
    check(noop.status == SsaRewriteStatus::unchanged && !noop.certificate && !noop.candidate &&
          !noop.comparison.proof && noop.steps == std::vector<SsaRewriteStep>{{"loop-algebraic", 0}},
          "an optimized loop is unchanged without a certificate");

    // Regression examples only. The structural checker, not these executions,
    // is the release condition and proof for arbitrary iteration counts.
    for (const std::uint64_t input : {0, 1, 3, 127, 128, 255}) {
        const std::array inputs{input};
        for (const std::size_t budget : {0, 5, 40, 3000}) {
            const auto before = evaluate_ssa_program(model, source, inputs, budget);
            const auto after = evaluate_ssa_program(model, candidate, inputs, budget);
            check(before.status == after.status && before.steps == after.steps &&
                  before.result.has_value() == after.result.has_value(), "loop regression preserves steps/status");
            if (before.result)
                check(before.result->bits == after.result->bits && before.result->width == after.result->width,
                      "loop regression preserves return bits");
        }
    }
    refused(apply(model, source, {"algebraic"}));
    refused(apply(model, source, {"rooted-dce"}));
    refused(apply(model, source, {"loop-algebraic", "copy-prop"}));
    refused(apply(model, source, {"algebraic", "loop-algebraic"}));
    const auto comparison = compare_ssa_programs(model, source, candidate);
    check(comparison.proof && comparison.proof->verdict == "unknown", "--against still refuses loops");
}

void test_checker_tampering(const Model &model, const SsaProgram &source) {
    const auto result = apply(model, source);
    const auto candidate = certified(model, result, 4);
    check(check_ssa_loop_algebraic(model, source, candidate).has_value(), "checker recomputes evidence");
    check(!check_ssa_loop_algebraic(model, source, source), "no changes supply no certificate");
    const auto reject = [&](auto mutate) {
        auto tampered = candidate;
        mutate(tampered);
        check(verify_ssa_program(model, tampered).empty(), "tampering fixture must still be valid SSA");
        check(!check_ssa_loop_algebraic(model, source, tampered), "valid SSA alone must not certify a change");
    };
    reject([](auto &p) { p.blocks[3].instructions[0].args[0] = imm(7); });
    reject([](auto &p) { p.blocks[1].instructions[0].incoming[0].value = imm(7); });
    reject([](auto &p) { std::reverse(p.blocks[1].instructions[2].targets.begin(),
                                    p.blocks[1].instructions[2].targets.end()); });
    reject([](auto &p) { p.blocks[0].instructions[0].op = "copy";
                        p.blocks[0].instructions[0].args.resize(1); });
    reject([](auto &p) { p.blocks[2].instructions[2].args[0] = ref("count"); });
    reject([](auto &p) { p.blocks[2].instructions[3].args[0] = imm(1); });
    reject([](auto &p) { p.blocks[2].instructions.erase(p.blocks[2].instructions.begin() + 4); });
    reject([](auto &p) { p.blocks[2].instructions.insert(p.blocks[2].instructions.end() - 1,
                                      {"const", "extra", "i8", {imm(0)}, {}, {}}); });
    reject([](auto &p) { std::swap(p.blocks[0], p.blocks[3]); });
    reject([](auto &p) { p.parameters.push_back({"extra", "i1"}); });
    auto parameter_source = source;
    parameter_source.parameters.push_back({"y", "i8"});
    auto parameter_candidate = *apply(model, parameter_source).candidate;
    std::swap(parameter_candidate.parameters[0], parameter_candidate.parameters[1]);
    check(verify_ssa_program(model, parameter_candidate).empty() &&
          !check_ssa_loop_algebraic(model, parameter_source, parameter_candidate),
          "positional parameters must stay identical");

    auto near_miss = source;
    near_miss.blocks[2].instructions[0].args[1] = imm(1); // add one is not an identity.
    check(!check_ssa_loop_algebraic(model, near_miss, candidate), "checker rejects an unsound copy");
    near_miss = source;
    near_miss.blocks[2].instructions[4].args[1] = ref("next");
    check(!check_ssa_loop_algebraic(model, near_miss, candidate), "eq of different references cannot become true");
    near_miss = candidate;
    near_miss.blocks[2].instructions[0].args[0] = ref("undefined");
    check(!check_ssa_loop_algebraic(model, source, near_miss), "invalid endpoint cannot certify");
}

void test_widths_and_phis(const Model &model, const SsaProgram &fixture) {
    for (const auto type : {"i1", "i8", "i16", "i32", "i64"}) {
        auto source = fixture;
        source.parameters[0].type = type;
        for (auto &block : source.blocks) for (auto &inst : block.instructions) {
            if (inst.type == "i8") inst.type = type;
            for (auto &arg : inst.args) if (arg.type == "i8") arg.type = type;
        }
        // Include subtract-zero, which isn't present in the worked fixture.
        source.blocks[2].instructions.insert(source.blocks[2].instructions.end() - 1,
            {"sub", "subzero", type, {ref("next"), imm(0, type)}, {}, {}});
        // Two phis read old values simultaneously; identities must not alter
        // either incoming edge or introduce sequential phi updates.
        source.blocks[1].instructions.insert(source.blocks[1].instructions.begin() + 1,
            {"phi", "swapped", type, {}, {}, {{"entry", imm(1, type)}, {"latch", ref("count")}}});
        source.blocks[1].instructions[0].incoming[1].value = ref("swapped");
        const auto result = apply(model, source);
        const auto &candidate = certified(model, result, 5);
        check(check_ssa_loop_algebraic(model, source, candidate)->checked == 5,
              "all widths and simultaneous backedge phis use the structural rule");
    }
}

void test_cfg_shapes(const Model &model) {
    const SsaProgram self_loop{"gssa", "entry", {{"x", "i8"}}, {
        {"entry", {{"jump", {}, {}, {}, {"spin"}, {}}}},
        {"spin", {{"add", "id", "i8", {ref("x"), imm(0)}, {}, {}},
                  {"jump", {}, {}, {}, {"spin"}, {}}}}}};
    const auto spin_result = apply(model, self_loop);
    const auto &spin_candidate = certified(model, spin_result, 1);
    const std::array<std::uint64_t, 1> inputs{255};
    for (const auto *program : {&self_loop, &spin_candidate}) {
        const auto evaluation = evaluate_ssa_program(model, *program, inputs, 101);
        check(evaluation.status == SsaEvaluationStatus::budget_exhausted && evaluation.steps == 101,
              "a loop without exits is certified without pretending to terminate");
    }

    // Both cyclic blocks have an entry edge from outside their SCC and an exit.
    SsaProgram irreducible{"gssa", "entry", {{"c", "i1"}, {"x", "i8"}}, {
        {"entry", {{"branch", {}, {}, {ref("c")}, {"left", "right"}, {}}}},
        {"left", {{"add", "l", "i8", {ref("x"), imm(0)}, {}, {}},
                  {"branch", {}, {}, {ref("c")}, {"right", "exit"}, {}}}},
        {"right", {{"mul", "r", "i8", {ref("x"), imm(1)}, {}, {}},
                   {"branch", {}, {}, {ref("c")}, {"left", "exit"}, {}}}},
        {"exit", {{"ret", {}, {}, {}, {}, {}}}}}};
    std::reverse(irreducible.blocks.begin(), irreducible.blocks.end());
    const auto irreducible_result = apply(model, irreducible);
    certified(model, irreducible_result, 2);

    const SsaProgram nested{"gssa", "entry", {{"c", "i1"}, {"x", "i8"}}, {
        {"entry", {{"jump", {}, {}, {}, {"outer"}, {}}}},
        {"outer", {{"sub", "o", "i8", {ref("x"), imm(0)}, {}, {}},
                   {"branch", {}, {}, {ref("c")}, {"inner", "exit"}, {}}}},
        {"inner", {{"mul", "i", "i8", {ref("x"), imm(0)}, {}, {}},
                   {"branch", {}, {}, {ref("c")}, {"inner", "latch"}, {}}}},
        {"latch", {{"jump", {}, {}, {}, {"outer"}, {}}}},
        {"exit", {{"ret", {}, {}, {ref("x")}, {}, {}}}}}};
    const auto nested_result = apply(model, nested);
    certified(model, nested_result, 2);
}

void test_restrictions_and_limits(const Model &model, SsaProgram source) {
    auto disconnected = source;
    disconnected.blocks.push_back({"disconnected", {{"ret", {}, {}, {}, {}, {}}}});
    refused(apply(model, disconnected));
    auto wrong_type = source;
    wrong_type.blocks[2].instructions[0].args[1].type = "i16";
    const auto invalid = apply(model, wrong_type);
    check(invalid.status == SsaRewriteStatus::invalid && !invalid.candidate && !invalid.certificate &&
          !invalid.comparison.source_diagnostics.empty(), "ill-typed loops fail before rewriting");
    auto malformed_phi = source;
    malformed_phi.blocks[1].instructions[0].incoming.pop_back();
    check(apply(model, malformed_phi).status == SsaRewriteStatus::invalid, "phi coverage is mandatory");

    auto block_limit = source;
    block_limit.blocks[0].instructions.back().targets = {"padding0"};
    block_limit.blocks[1].instructions[0].incoming[0].block = "padding251";
    for (unsigned i = 0; i < 252; ++i)
        block_limit.blocks.push_back({"padding" + std::to_string(i),
            {{"jump", {}, {}, {}, {i == 251 ? "header" : "padding" + std::to_string(i + 1)}, {}}}});
    const auto at_block_limit = apply(model, block_limit);
    certified(model, at_block_limit, 4);
    block_limit.blocks.push_back({"overflow", {{"ret", {}, {}, {}, {}, {}}}});
    const auto too_many_blocks = apply(model, block_limit);
    check(too_many_blocks.status == SsaRewriteStatus::invalid && !too_many_blocks.candidate &&
          !too_many_blocks.certificate, "loop rules must obey the block limit");

    // This structural rule is bounded by the SSA verifier, not the smaller
    // acyclic SMT limits. Test the exact combined-record boundary and overflow.
    auto &latch = source.blocks[2].instructions;
    std::size_t records = source.parameters.size();
    for (const auto &block : source.blocks) records += block.instructions.size();
    for (; records < 4096; ++records)
        latch.insert(latch.end() - 1, {"copy", "padding" + std::to_string(records), "i8", {ref("x")}, {}, {}});
    const auto result = apply(model, source);
    certified(model, result, 4);
    latch.insert(latch.end() - 1, {"copy", "overflow", "i8", {ref("x")}, {}, {}});
    const auto over_limit = apply(model, source);
    check(over_limit.status == SsaRewriteStatus::invalid && !over_limit.candidate && !over_limit.certificate,
          "structural certification must obey the SSA resource limit");

    const SsaProgram acyclic{"gssa", "entry", {{"x", "i8"}}, {
        {"entry", {{"add", "id", "i8", {ref("x"), imm(0)}, {}, {}},
                   {"ret", {}, {}, {ref("id")}, {}, {}}}}}};
    const auto noop = apply(model, acyclic);
    check(noop.status == SsaRewriteStatus::unchanged && !noop.candidate && !noop.certificate,
          "loop-only pass does not rewrite an acyclic program");
}

void test_branch_constants(const Model &model, const SsaProgram &source) {
    const auto result = apply(model, source, {"branch-constants"});
    check(result.status == SsaRewriteStatus::certified && result.candidate && result.certificate &&
          result.certificate->rule == "branch-constants.v1" && result.certificate->checked == 2,
          "the diamond join and loop header branches use a checked literal");
    const auto &candidate = *result.candidate;
    check(check_ssa_branch_constants(model, source, candidate).has_value(), "independent endpoint replay");
    check(apply(model, candidate, {"branch-constants"}).status == SsaRewriteStatus::unchanged,
          "reapplying the branch pass is a no-op");
    refused(rewrite_ssa_branch_constants(model, source, 1));
    refused(apply(model, source, {"branch-constants", "loop-algebraic"}));
    check(!check_ssa_branch_constants(model, source, candidate, 1),
          "an intermediate abstract state cannot authorize a candidate");
    for (const std::uint64_t choose : {0, 1}) {
        const std::array<std::uint64_t, 2> inputs{choose, 3};
        for (const std::size_t budget : {0, 10, 100}) {
            const auto before = evaluate_ssa_program(model, source, inputs, budget);
            const auto after = evaluate_ssa_program(model, candidate, inputs, budget);
            check(before.status == after.status && before.steps == after.steps,
                  "lockstep branch rewrite preserves steps and budget outcome");
            if (budget == 100)
                check(before.result && after.result && before.result->bits == 7 &&
                      after.result->bits == 7, "both branch paths take the loop and return 7");
        }
    }

    // The nearby source differs only on the backedge. The entry value still
    // looks constant; only the full fixed point can discover the conflict.
    auto nearby = source;
    nearby.blocks[6].instructions[1].args[0] = imm(0, "i1");
    const auto nearby_result = apply(model, nearby, {"branch-constants"});
    check(nearby_result.certificate && nearby_result.certificate->checked == 1,
          "only the join specializes after the changed backedge");
    auto false_candidate = candidate;
    false_candidate.blocks[6].instructions[1].args[0] = imm(0, "i1");
    check(verify_ssa_program(model, false_candidate).empty() &&
          !check_ssa_branch_constants(model, nearby, false_candidate),
          "well-typed specialization from the entry value alone is not certified");
    const std::array<std::uint64_t, 2> witness{1, 3};
    const auto before = evaluate_ssa_program(model, nearby, witness, 100);
    const auto after = evaluate_ssa_program(model, false_candidate, witness, 100);
    check(before.result && after.result && before.result->bits == 99 && after.result->bits == 7,
          "concrete counterexample: choose=1, n=3 returns 99 vs 7");
    std::cout << "branch-constants: 2 checked replacements; witness [1,3], steps "
              << before.steps << '/' << after.steps << ", returns 99/7; one sweep refused\n";

    auto conflated_targets = candidate;
    std::ranges::reverse(conflated_targets.blocks[4].instructions.back().targets);
    check(!check_ssa_branch_constants(model, source, conflated_targets),
          "the checker binds the branch target order");

    auto nonterminating = source;
    auto &next = nonterminating.blocks[6].instructions[0];
    next.op = "copy";
    next.args.pop_back(); // A nonzero count becomes a loop invariant too.
    const auto spin = apply(model, nonterminating, {"branch-constants"});
    check(spin.candidate && spin.certificate && spin.certificate->checked == 2,
          "the proof does not assume the loop terminates");
    for (const auto *program : std::array<const SsaProgram *, 2>{&nonterminating, &*spin.candidate}) {
        const auto run = evaluate_ssa_program(model, *program, witness, 100);
        check(run.status == SsaEvaluationStatus::budget_exhausted && run.steps == 100,
              "both divergent executions exhaust the same budget");
    }
}

void run(const fs::path &example) {
    const auto model = build({"gssa", "graphical", read(example / "facets/ir.gssa.lua"), {}});
    const auto source = parse_ssa_program(read(example / "contracts/ssa.loop-algebraic.json").text);
    test_fixture_and_execution(model, source);
    test_checker_tampering(model, source);
    test_widths_and_phis(model, source);
    test_cfg_shapes(model);
    test_restrictions_and_limits(model, source);
    test_branch_constants(model, parse_ssa_program(read(example / "contracts/ssa.branch-constants.json").text));
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected graphical SSA example path");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
