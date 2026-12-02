#include <dynamo/invariants.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace dynamo;

void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

template<class Action>
void rejects(Action action, std::string_view message) {
    try { action(); }
    catch (const std::invalid_argument &error) {
        check(std::string_view(error.what()).find(message) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + std::string(message));
}

std::string read(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    check(bool(input), "cannot read fixture");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

Model model(std::string_view extra = "") {
    return build({"gssa", "graphical", {"ir.lua",
        "return {name='gssa',kind='graphical',invariants={'single_assignment','dominance',"
        "'type_consistency','valid_control_flow'" + std::string(extra) + "}}"}, {}});
}

SsaProgram program(std::string_view instructions = R"({"op":"ret","args":["x"]})",
                   std::string_view parameters = R"([{"id":"x","type":"i32"}])") {
    return parse_ssa_program(R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry","parameters":)" +
        std::string(parameters) + R"(,"blocks":[{"id":"entry","instructions":[)" + std::string(instructions) + "]}]}");
}

InvariantsContract contract(std::string_view entries) {
    return parse_invariants_contract(R"({"protocol":"dynamo.invariants.v1","ir":"gssa","invariants":[)" +
                                     std::string(entries) + "]}");
}

void expect(const Model &m, const SsaProgram &p, std::string kind, InvariantStatus status,
            std::optional<std::int64_t> value = {}) {
    check(verify_ssa_program(m, p).empty(), "predicate test must use a verified program");
    const auto results = evaluate_invariants(m, p, {"gssa", {{"project_label", kind, value}}});
    check(results.size() == 1, "one result per entry");
    const auto &result = results.front();
    check(result.name == "project_label" && result.kind == kind && result.status == status &&
          !result.detail.empty(), "wrong result for " + kind + ": " + result.detail);
}

void predicates(const Model &m, const std::filesystem::path &example) {
    using enum InvariantStatus;
    const auto simple = program();
    expect(m, simple, "max_blocks", satisfied, 1);
    expect(m, simple, "max_blocks", violated, 0);
    expect(m, simple, "max_instructions", satisfied, 1);
    expect(m, simple, "max_instructions", violated, 0);
    expect(m, simple, "max_instructions", satisfied, INT64_MAX);
    expect(m, simple, "every_parameter_used", satisfied);
    expect(m, program(R"({"op":"ret"})"), "every_parameter_used", violated);
    expect(m, program(R"({"op":"ret"})", "[]"), "every_parameter_used", satisfied);
    expect(m, simple, "every_value_used", satisfied); // Unused parameters are exempt.
    expect(m, program(R"({"op":"ret"})"), "every_value_used", satisfied);
    expect(m, program(R"({"op":"const","result":"v","type":"i32","args":[{"imm":1,"type":"i32"}]},{"op":"ret","args":["v"]})"),
           "every_value_used", satisfied);
    expect(m, program(R"({"op":"const","result":"v","type":"i32","args":[{"imm":1,"type":"i32"}]},{"op":"ret","args":["x"]})"),
           "every_value_used", violated);
    const auto diamond = parse_ssa_program(read(example / "contracts/ssa.diamond.json"));
    expect(m, diamond, "every_value_used", satisfied); // The arm values are used only by phi.
    expect(m, diamond, "every_parameter_used", satisfied);
    expect(m, diamond, "max_instructions", satisfied, 7); // Includes phi and terminators.
    expect(m, diamond, "max_instructions", violated, 6);
    expect(m, diamond, "every_block_reachable", satisfied);
    expect(m, diamond, "single_return_block", satisfied);
    expect(m, diamond, "uniform_return_width", satisfied);
    expect(m, diamond, "acyclic_control_flow", satisfied);
    auto reordered = diamond;
    std::swap(reordered.blocks.front(), reordered.blocks.back());
    expect(m, reordered, "every_block_reachable", satisfied); // Entry ID, not array order.

    auto disconnected = program(R"({"op":"ret"})", "[]");
    disconnected.blocks.push_back({"orphan", {{"ret", {}, {}, {}, {}, {}}}});
    expect(m, disconnected, "every_block_reachable", violated);
    expect(m, disconnected, "single_return_block", violated);
    expect(m, disconnected, "uniform_return_width", satisfied); // All void returns.
    disconnected.blocks.back().instructions.back().args = {{std::int64_t{0}, "i8"}};
    expect(m, disconnected, "uniform_return_width", violated); // Void versus value.

    const auto returns = parse_ssa_program(R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry",
      "parameters":[{"id":"c","type":"i1"},{"id":"x","type":"i8"}],"blocks":[
      {"id":"entry","instructions":[{"op":"branch","args":["c"],"targets":["a","b"]}]},
      {"id":"a","instructions":[{"op":"ret","args":["x"]}]},
      {"id":"b","instructions":[{"op":"ret","args":[{"imm":0,"type":"i8"}]}]}]})");
    expect(m, returns, "uniform_return_width", satisfied); // Reference and immediate types.
    auto mixed = returns;
    mixed.blocks.back().instructions.back().args.front().type = "i16";
    expect(m, mixed, "uniform_return_width", violated);
    expect(m, returns, "single_return_block", violated);

    auto loop = parse_ssa_program(R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry",
      "parameters":[],"blocks":[
      {"id":"entry","instructions":[{"op":"jump","targets":["loop"]}]},
      {"id":"loop","instructions":[{"op":"jump","targets":["loop"]}]}]})");
    expect(m, loop, "acyclic_control_flow", violated);
    expect(m, loop, "every_block_reachable", satisfied);
    expect(m, loop, "single_return_block", violated); // Zero returns does not pass.
    expect(m, loop, "uniform_return_width", violated);
    auto hidden_cycle = disconnected;
    hidden_cycle.blocks.back().instructions.back() = {"jump", {}, {}, {}, {"orphan"}, {}};
    expect(m, hidden_cycle, "acyclic_control_flow", violated); // Include unreachable components.
    expect(m, simple, "invented", unknown);
    expect(m, simple, "phi_predecessors_exact", unknown); // Not in this catalogue.
    expect(m, simple, "invented", unknown, 3);

    auto phi_parameter = diamond;
    phi_parameter.parameters.push_back({"incoming_only", "i32"});
    for (auto &input : phi_parameter.blocks.back().instructions.front().incoming)
        input.value = {std::string("incoming_only"), {}};
    expect(m, phi_parameter, "every_parameter_used", satisfied);

    const auto fixture = parse_invariants_contract(read(example / "contracts/invariants.diamond.json"));
    const auto results = evaluate_invariants(m, diamond, fixture);
    check(results.size() == 8, "fixture exercises eight predicates");
    for (std::size_t i = 0; i < results.size(); ++i)
        check(results[i].name == fixture.invariants[i].name && results[i].status == satisfied,
              "fixture order/status");
}

void errors(const Model &m) {
    const auto p = program();
    check(evaluate_invariants(m, p, contract("")).empty(), "empty contract");
    rejects([&] { (void)evaluate_invariants(m, p, {"other", {}}); }, "IR");
    auto invalid = p;
    invalid.blocks.front().instructions.back().args.front().value = "undefined";
    rejects([&] { (void)evaluate_invariants(m, invalid, {"gssa", {{"budget", "max_blocks", 100}}}); }, "SSA verification failed");
    rejects([&] { (void)evaluate_invariants(m, invalid, {"gssa", {}}); }, "SSA verification failed");
    rejects([&] { (void)evaluate_invariants(m, p, {"gssa", {{"size", "max_blocks", -1}}}); }, "nonnegative");
    rejects([&] { (void)evaluate_invariants(m, p, {"gssa", {{"size", "max_blocks", {}}}}); }, "requires params.value");
    rejects([&] { (void)evaluate_invariants(m, p, {"gssa", {{"label", "every_value_used", 1}}}); }, "does not accept");
    const auto extended = model(",'project_budget'");
    rejects([&] { validate_invariants_contract(extended, {"gssa", {}}); }, "project_budget");
    check(evaluate_invariants(extended, p, {"gssa", {{"project_budget", "max_blocks", 1}}}).front().status ==
          InvariantStatus::satisfied, "project label maps to kind");
    check(evaluate_invariants(extended, p, {"gssa", {{"project_budget", "unsupported", {}}}}).front().status ==
          InvariantStatus::unknown, "profile declaration must not bless unsupported kind");
    const auto named_kind = model(",'max_blocks'");
    rejects([&] { validate_invariants_contract(named_kind, {"gssa", {{"other_label", "max_blocks", 1}}}); }, "declared invariant 'max_blocks'");
    const auto linear = build({"gssa", "linear", {"ir.lua", "return {name='gssa',kind='linear',operations={{name='ret',operands={}}}}"}, {}});
    rejects([&] { (void)evaluate_invariants(linear, p, {"gssa", {}}); }, "graphical");
}

void parser() {
    const std::string valid = R"({"protocol":"dynamo.invariants.v1","ir":"gssa","invariants":[]})";
    for (const auto &bad : {std::string("{"), std::string("[]"), valid + " {}", valid + std::string(1, '\0'),
                           std::string(R"({"protocol":"dynamo.invariants.v2","ir":"gssa","invariants":[]})"),
                           std::string(R"({"protocol":"dynamo.invariants.v1","ir":"gssa","invariants":[],"extra":0})"),
                           std::string(R"({"protocol":"dynamo.invariants.v1","ir":"gssa","ir":"gssa","invariants":[]})"),
                           std::string(R"({"protocol":"dynamo.invariants.v1","ir":"gssa"})"),
                           std::string(R"({"protocol":"dynamo.invariants.v1","ir":"gssa","invariants":{}})")})
        rejects([&] { (void)parse_invariants_contract(bad); }, "invariants:");
    for (const auto *bad : {
        R"({"name":"x","kind":"max_blocks"})",
        R"({"name":"x","kind":"max_blocks","params":{}})",
        R"({"name":"x","kind":"max_blocks","params":{"value":-1}})",
        R"({"name":"x","kind":"max_blocks","params":{"value":1.0}})",
        R"({"name":"x","kind":"max_blocks","params":{"value":01}})",
        R"({"name":"x","kind":"max_blocks","params":{"value":9223372036854775808}})",
        R"({"name":"x","kind":"max_blocks","params":{"value":true}})",
        R"({"name":"x","kind":"max_blocks","params":{"value":0,"extra":0}})",
        R"({"name":"x","kind":"every_value_used","params":{"value":0}})",
        R"({"name":"x","kind":"max_blocks","params":null})",
        R"({"name":"x","kind":"future","extra":0})",
        R"({"name":"x","kind":"future"},{"name":"x","kind":"future"})",
        R"({"name":"dominance","kind":"future"})",
        R"({"name":"","kind":"future"})",
        R"({"name":"x\u0000y","kind":"future"})",
        R"({"name":"x","kind":""})",
        R"({"name":"x"})"})
        rejects([&] { (void)contract(bad); }, "invariants:");
    check(contract(R"({"name":"x","kind":"every_value_used","params":{}})").invariants.size() == 1,
          "empty params accepted");
    check(contract(R"({"name":"x","kind":"max_blocks","params":{"value":0}})").invariants.front().value == 0,
          "zero is a valid bound");
}
} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected graphical example path");
        const auto m = model();
        parser();
        predicates(m, argv[1]);
        errors(m);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
