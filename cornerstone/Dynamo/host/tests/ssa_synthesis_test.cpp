#include <dynamo/ssa_synthesis.hpp>

#include <iostream>

namespace {

using namespace dynamo;
using Status = SsaSynthesisStatus;
using sem::Op;

unsigned checks = 0;

void check(bool condition, std::string_view what) {
    ++checks;
    if (!condition) throw std::runtime_error(std::string(what));
}

void rejects(auto &&parse, std::string_view text, std::string_view what) {
    bool refused = false;
    try { (void)parse(text); }
    catch (const std::exception &) { refused = true; }
    check(refused, what);
}

SsaOperand ref(std::string id) { return {std::move(id), {}}; }
SsaOperand imm(std::int64_t value) { return {value, "i64"}; }
SsaInstruction op(std::string name, std::string id, std::vector<SsaOperand> args) {
    return {std::move(name), std::move(id), "i64", std::move(args), {}, {}};
}

Model model() {
    return build({"gssa", "graphical", {"gssa.lua", R"(
        {!dynamo_ir#graphical:(gssa)}
        local descriptor = { name = "gssa", kind = "graphical" }
        return descriptor
    )"}, {}});
}

SsaProgram source() {
    return {"gssa", "entry", {{"x", "i64"}}, {{"entry", {
        op("mul", "triple", {ref("x"), imm(3)}),
        op("sub", "out", {ref("triple"), ref("x")}),
        {"ret", {}, {}, {ref("out")}, {}, {}}
    }}}};
}

constexpr auto add_proposal = R"({
    "protocol":"dynamo.ssa-synthesis-proposal/v1",
    "instructions":[{"op":"add","result":"out","type":"i64","args":["x","x"]}]
})";

constexpr auto latency_cost = R"({
    "protocol":"dynamo.ssa-synthesis-cost/v1",
    "target":"offline-latency-example",
    "objective":"latency",
    "operations":{
        "const":{"size":1,"latency":1,"throughput":1,"register_pressure":1},
        "copy":{"size":1,"latency":1,"throughput":1,"register_pressure":1},
        "add":{"size":1,"latency":6,"throughput":1,"register_pressure":1},
        "sub":{"size":1,"latency":1,"throughput":1,"register_pressure":1},
        "mul":{"size":1,"latency":4,"throughput":1,"register_pressure":1}
    }
})";

void refuse(const SsaSynthesisResult &result, Status status, std::string_view what) {
    check(result.status == status && !result.candidate && result.certificates.empty(), what);
}

void test_search(const Model &m) {
    const auto src = source();
    const SsaSynthesisSite site{"entry", 0, 2};
    const auto slice = extract_ssa_synthesis_slice(m, src, site);
    check(slice.inputs.size() == 1 && slice.inputs[0].id == "x" && slice.inputs[0].type == "i64" &&
              slice.outputs.size() == 1 && slice.outputs[0].id == "out" && slice.terms[0].width == 64,
          "extract typed inputs and observable output");

    SsaSynthesisOptions options;
    options.grammar = {Op::Add};
    options.budget.max_depth = 1;
    SsaSynthesisCache cache;
    const auto result = synthesize_ssa_slice(m, src, site, options, {}, &cache);
    check(result.status == Status::applied && result.candidate &&
              result.candidate->blocks[0].instructions.size() == 2 &&
              result.candidate->blocks[0].instructions[0].op == "add" &&
              result.source_cost[0] == 2 && result.candidate_cost[0] == 1 &&
              result.certificates.size() == 1 && result.work_units <= options.budget.max_steps,
          "bounded enumeration discovers a non-reflexive modular strength reduction");

    const auto repeat = synthesize_ssa_slice(m, src, site, options);
    check(repeat.certificates == result.certificates && repeat.work_units == result.work_units,
          "uncached search is deterministic");
    const auto rechecked = synthesize_ssa_slice(m, src, site, options, {}, &cache);
    check(rechecked.cache_hit && rechecked.certificates == result.certificates &&
              rechecked.work_units > 0 && rechecked.work_units < result.work_units,
          "cache hit goes through the same proof gate");
    check(!synthesize_ssa_slice(model(), src, site, options, {}, &cache).cache_hit,
          "a different immutable model is a cold cache");
    cache.proposal.instructions[0].args[1] = imm(1);
    const auto recovered = synthesize_ssa_slice(m, src, site, options, {}, &cache);
    check(!recovered.cache_hit && recovered.certificates == result.certificates,
          "mutated cache entry is rechecked and replaced");
    auto changed = src;
    changed.blocks[0].instructions[0].args[1] = imm(4);
    auto stale = synthesize_ssa_slice(m, changed, site, options, {}, &cache);
    check(!stale.cache_hit && !stale.candidate, "changed source cannot reuse a proposal");
    const auto cost = parse_ssa_synthesis_cost(latency_cost);
    check(!synthesize_ssa_slice(m, src, site, options, cost, &cache).cache_hit,
          "changed target and objective cannot reuse an old result");
    options.budget.max_steps = 1;
    refuse(synthesize_ssa_slice(m, src, site, options, {}, &cache), Status::budget_exhausted,
           "short budget is exhaustion, with no candidate");
    options.budget.max_steps = 1000000;
    options.grammar = {};
    refuse(synthesize_ssa_slice(m, src, site, options), Status::no_candidate,
           "bounded grammar completed without a candidate");
}

void test_proposals(const Model &m) {
    const auto src = source();
    const SsaSynthesisSite site{"entry", 0, 2};
    const auto proposal = parse_ssa_synthesis_proposal(add_proposal);
    const auto accepted = check_ssa_synthesis(m, src, site, proposal);
    check(accepted.status == Status::applied, "offline proposal is profitable and proved");
    const auto replayed = check_ssa_synthesis(m, src, site, proposal, {}, &accepted.certificates);
    check(replayed.candidate && replayed.certificates == accepted.certificates,
          "offline replay reconstructs the exact obligation for the proposal");
    auto altered = accepted.certificates;
    altered.front().append(" ");
    refuse(check_ssa_synthesis(m, src, site, proposal, {}, &altered), Status::proof_refused,
           "altered replay evidence is refused");
    refuse(check_ssa_synthesis(m, src, site, proposal, parse_ssa_synthesis_cost(latency_cost)),
           Status::unprofitable, "equivalent but more expensive proposal is refused");

    auto bad = proposal;
    bad.instructions[0].args[1] = imm(1);
    refuse(check_ssa_synthesis(m, src, site, bad), Status::proof_refused,
           "incorrect but cheap proposal is refused");
    bad = proposal;
    bad.instructions[0].args[1] = ref("out");
    refuse(check_ssa_synthesis(m, src, site, bad), Status::invalid,
           "replacement cannot use its own result");
    bad = proposal;
    bad.instructions[0].args[1] = ref("unknown");
    refuse(check_ssa_synthesis(m, src, site, bad), Status::invalid,
           "replacement cannot synthesize a fresh live-in");
    bad = proposal;
    bad.instructions[0].type = "i8";
    refuse(check_ssa_synthesis(m, src, site, bad), Status::invalid,
           "replacement cannot change the type of a live-out");
    refuse(check_ssa_synthesis(m, src, {"entry", 1, 3}, proposal), Status::invalid,
           "window cannot cross the return barrier");
}

void test_phi_live_outs(const Model &m) {
    auto src = source();
    src.parameters.push_back({"cond", "i1"});
    const auto arithmetic = src.blocks[0].instructions;
    src.blocks[0].instructions = {{"branch", {}, {}, {ref("cond")}, {"left", "right"}, {}}};
    src.blocks.push_back({"left", {arithmetic[0], arithmetic[1],
        op("add", "also", {ref("x"), imm(0)}),
        {"jump", {}, {}, {}, {"join"}, {}}}});
    src.blocks.push_back({"right", {op("copy", "other", {ref("x")}),
        {"jump", {}, {}, {}, {"join"}, {}}}});
    src.blocks.push_back({"join", {
        {"phi", "first", "i64", {}, {}, {{"left", ref("out")}, {"right", ref("other")}}},
        {"phi", "second", "i64", {}, {}, {{"left", ref("also")}, {"right", ref("other")}}},
        op("add", "sum", {ref("first"), ref("second")}),
        {"ret", {}, {}, {ref("sum")}, {}, {}}
    }});
    const SsaSynthesisSite site{"left", 0, 3};
    const auto slice = extract_ssa_synthesis_slice(m, src, site);
    check(slice.inputs.size() == 1 && slice.outputs.size() == 2 &&
              slice.outputs[0].id == "out" && slice.outputs[1].id == "also",
          "phi-edge uses are observable roots; branch adds no proof assumptions");
    SsaSynthesisProposal proposal{{op("add", "out", {ref("x"), ref("x")}),
                                   op("copy", "also", {ref("x")})}};
    const auto checked = check_ssa_synthesis(m, src, site, proposal);
    check(checked.candidate && checked.certificates.size() == 2 &&
              checked.candidate->blocks[3].instructions[1].incoming[0].block == "left",
          "multi-output reinsertion preserves successor phi edges");
    SsaSynthesisOptions options;
    options.grammar = {Op::Add};
    options.budget.max_depth = 1;
    const auto discovered = synthesize_ssa_slice(m, src, site, options);
    check(discovered.candidate && discovered.certificates.size() == 2 &&
              discovered.source_cost[0] == 3 && discovered.candidate_cost[0] == 2,
          "bounded search can improve one output and preserve another");
    proposal.instructions[1].args[0] = ref("out");
    refuse(check_ssa_synthesis(m, src, site, proposal), Status::proof_refused,
           "one wrong output withholds the entire program");
    proposal.instructions[1].args[0] = ref("other");
    refuse(check_ssa_synthesis(m, src, site, proposal), Status::invalid,
           "non-dominating definition cannot be introduced through a replacement");
    proposal.instructions.pop_back();
    refuse(check_ssa_synthesis(m, src, site, proposal), Status::invalid,
           "omitting a phi-edge live-out is refused");
}

void test_contracts() {
    auto parse = parse_ssa_synthesis_proposal;
    rejects(parse, std::string(32769, ' '), "reject oversized provider response");
    rejects(parse, std::string(255, '['), "reject deeply nested provider response");
    rejects(parse, R"({"protocol":"dynamo.ssa-synthesis-proposal/v1","instructions":[],"instructions":[]})",
            "reject duplicate provider fields");
    rejects(parse, R"({"protocol":"dynamo.ssa-synthesis-proposal/v1","instructions":[],"proof":true})",
            "reject unauthorized provider fields");
    rejects(parse, R"({"protocol":"dynamo.ssa-synthesis-proposal/v1",
        "instructions":[{"op":"add","result":"out","type":"i8","args":["x",128]}]})",
            "reject a lossy immediate");
    rejects(parse, R"({"protocol":"dynamo.ssa-synthesis-proposal/v1",
        "instructions":[{"op":"load","result":"out","type":"i8","args":["x"]}]})",
            "reject unsupported effects");
    rejects(parse_ssa_synthesis_cost, R"({"protocol":"dynamo.ssa-synthesis-cost/v1",
        "target":"offline","objective":"latency","operations":{}})",
            "reject missing costs rather than treating them as zero");
}

} // namespace

int main() {
    try {
        const auto m = model();
        test_search(m);
        test_proposals(m);
        test_phi_live_outs(m);
        test_contracts();
        std::cout << checks << " SSA synthesis checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "SSA synthesis check " << checks << ": " << error.what() << '\n';
        return 1;
    }
}
