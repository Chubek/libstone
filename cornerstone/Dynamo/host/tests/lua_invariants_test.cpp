#include <dynamo/invariants.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace {
using namespace dynamo;

void check(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}

std::string read(const std::filesystem::path &path) {
    std::ifstream input(path);
    check(bool(input), "cannot read fixture");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

Invariant lua(std::string source, std::string name = "project_policy") {
    return {std::move(name), "lua_predicate", {}, std::move(source)};
}

void expect(const Model &m, const SsaProgram &p, const std::string &source, InvariantStatus status,
            std::string_view detail = {}, InvariantEvaluationOptions options = {true}) {
    const auto results = evaluate_invariants(m, p, {"gssa", {lua(source)}}, options);
    check(results.size() == 1, "expected one result");
    const auto &r = results.front();
    check(r.name == "project_policy" && r.kind == "lua_predicate" && r.status == status &&
          !r.detail.empty() && r.detail.find(detail) != std::string::npos, source + ": " + r.detail);
}

void predicates(const Model &m, const SsaProgram &p) {
    using enum InvariantStatus;
    for (const auto *source : {
        "return true", "return not false", "return not nil", "return not not 0",
        "return (true and false) or true; -- comment",
        "return #program.blocks == 4 and #program.parameters == 1",
        "return #program.parameters >= 1 and #program.blocks > 3 and #program.blocks < 5 and #program.blocks <= 4",
        "return program.ir == 'gssa' and program.entry == program.blocks[1].id",
        "return program['parameters'][1].id == 'condition' and program.parameters[1].type == 'i1'",
        "return #program.blocks[1].instructions == 1 and program.blocks[1].instructions[1].op == 'branch'",
        "return program.blocks[1].instructions[1].result == nil and program.blocks[1].instructions[1].type == nil",
        "return program.blocks[1].instructions[1].args[1].ref == 'condition'",
        "return program.blocks[1].instructions[1].args[1].imm == nil and program.blocks[1].instructions[1].args[1].type == nil",
        "return #program.blocks[1].instructions[1].targets == 2 and program.blocks[1].instructions[1].targets[2] == 'right'",
        "return program.blocks[2].instructions[1].result == 'left_value' and program.blocks[2].instructions[1].type == 'i32'",
        "return program.blocks[2].instructions[1].args[1].imm == 10 and program.blocks[2].instructions[1].args[1].type == 'i32'",
        "return program.blocks[2].instructions[1].args[1].ref == nil",
        "return #program.blocks[4].instructions[1].incoming == 2",
        "return program.blocks[4].instructions[1].incoming[1].block == 'left'",
        "return program.blocks[4].instructions[1].incoming[2].value.ref == 'right_value'",
        "return program.parameters[0] == nil and program.parameters[-1] == nil and program.parameters[2] == nil",
        "return #program.entry == 5 and program.parameters ~= program.blocks",
        "return program.blocks == program.blocks and 1 ~= true and nil ~= false",
        "return true or program.parameters[99].id == 'never evaluated'",
        "return not (false and program.parameters[99].id == 'never evaluated')"})
        expect(m, p, source, satisfied);
    for (const auto *source : {"return false", "return #program.blocks == 1", "return not program",
                              "return 1 == '1'", "return true == 1", "return nil == false"})
        expect(m, p, source, violated);
    for (const auto *source : {"return 0", "return nil", "return 'true'", "return program",
                              "return true and program.blocks"})
        expect(m, p, source, unknown, "must return a boolean");
    for (const auto *source : {"return #true == 0", "return #program == 0",
                              "return program.parameters[1].id < 3", "return program.parameters['id'] == nil",
                              "return program[1] == nil", "return program.blocks[99].id == nil",
                              "return program.not_a_field == nil", "return -true == 0",
                              "return -0x8000000000000000 == 0"})
        expect(m, p, source, unknown, "Lua predicate error");
    auto negative = parse_ssa_program(R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"entry",
      "parameters":[],"blocks":[{"id":"entry","instructions":[
      {"op":"const","result":"v","type":"i32","args":[{"imm":-7,"type":"i32"}]},
      {"op":"ret","args":["v"]}]}]})");
    expect(m, negative, "return program.blocks[1].instructions[1].args[1].imm == -7", satisfied);
}

void adversarial(const Model &m, const SsaProgram &p) {
    using enum InvariantStatus;
    // Validate forbidden syntax even behind true/false short-circuit branches.
    for (const auto *source : {
        "return os.execute('touch forbidden')", "return io.open('forbidden')",
        "return require('os')", "return load('return true')()", "return dofile('forbidden')",
        "return debug.getregistry()", "return collectgarbage()", "return setmetatable(program,{})",
        "return program:callback()", "return program.blocks[1]()",
        "return true or io.open('forbidden')", "return true or _ENV", "return true or _G",
        "return true or (function() return true end)", "return false and (1 + 2)",
        "return ...", "return {}", "return 1.0 == 1", "return 'a' .. 'b' == 'ab'",
        "return 2 ^ 100 == 1", "return 1 / 0 == 0", "return 1 // 0 == 0", "return ~1 == 0",
        "program.entry = 'mutated'; return true", "program.blocks[1].instructions[1].op = 'ret'; return true",
        "while true do end", "repeat until false", "for i=1,10 do end",
        "if true then return true end", "local x = true; return x",
        "return true, false", "return", "; return true", "return true; return false",
        "{!Predicate} return true", "return (", "return true garbage"})
        expect(m, p, source, unknown);
    expect(m, p, std::string("\x1bLua"), unknown, "parse error");
    // The existing overload remains opt-out, including for a trivially true predicate.
    const auto disabled = evaluate_invariants(m, p, {"gssa", {lua("return true")}});
    check(disabled.front().status == unknown && disabled.front().detail.find("opt-in") != std::string::npos,
          "old API must not execute Lua implicitly");
    expect(m, p, "return true", unknown, "disabled", {});
    expect(m, p, "return true", unknown, "budget exhausted", {true, 0});
    expect(m, p, "return true", unknown, "budget exhausted", {true, 1});
    expect(m, p, "return " + std::string(1000, '(') + "true" + std::string(1000, ')'), unknown, "resource limit");
    expect(m, p, std::string(600, ';'), unknown, "resource limit");
    expect(m, p, "return true --" + std::string(8192, 'x'), unknown, "source byte budget");

    InvariantsContract many{"gssa", {}};
    for (int i = 0; i < 1400; ++i) many.invariants.push_back(lua("return true", "p" + std::to_string(i)));
    many.invariants.push_back({"catalogue_still_works", "max_blocks", 4});
    const auto steps = evaluate_invariants(m, p, many, {true, std::numeric_limits<std::size_t>::max()});
    check(steps.front().status == satisfied && steps[1399].status == unknown &&
          steps.back().status == satisfied, "shared step hard cap must survive oversized caller budget");
    many.invariants.clear();
    for (int i = 0; i < 9; ++i)
        many.invariants.push_back(lua("return true --" + std::string(8000, 'x'), "p" + std::to_string(i)));
    const auto bytes = evaluate_invariants(m, p, many, {true});
    check(bytes[7].status == satisfied && bytes[8].status == unknown &&
          bytes[8].detail.find("source byte budget") != std::string::npos, "shared source byte cap");

    auto large = p;
    large.parameters[0].id = std::string(8193, 'x');
    large.blocks[0].instructions[0].args[0].value = large.parameters[0].id;
    expect(m, large, "return program.parameters[1].id == 'x'", unknown, "accessed string");
    // No earlier predicate, including a failed mutation, can modify the input.
    expect(m, p, "return program.entry == 'entry' and program.blocks[1].instructions[1].op == 'branch'", satisfied);
    auto invalid = p;
    invalid.blocks[0].instructions[0].args[0].value = "undefined";
    try { (void)evaluate_invariants(m, invalid, {"gssa", {lua("return true")}}, {true}); }
    catch (const std::invalid_argument &e) {
        check(std::string_view(e.what()).find("SSA verification failed") != std::string_view::npos, e.what());
        return;
    }
    throw std::runtime_error("invalid SSA must be refused before Lua evaluation");
}

void contracts(const Model &m, const SsaProgram &p) {
    using enum InvariantStatus;
    const auto c = parse_invariants_contract(R"({"protocol":"dynamo.invariants.v1","ir":"gssa","invariants":[
      {"name":"policy","kind":"lua_predicate","params":{"source":"return #program.blocks == 4"}}]})");
    check(evaluate_invariants(m, p, c, {true}).front().status == satisfied, "parse source parameter");
    for (const auto *entry : {
        R"({"name":"x","kind":"lua_predicate"})",
        R"({"name":"x","kind":"lua_predicate","params":{}})",
        R"({"name":"x","kind":"lua_predicate","params":{"source":""}})",
        R"({"name":"x","kind":"lua_predicate","params":{"source":true}})",
        R"({"name":"x","kind":"lua_predicate","params":{"source":"return true\u0000"}})",
        R"({"name":"x","kind":"lua_predicate","params":{"source":"return true","value":0}})",
        R"({"name":"x","kind":"max_blocks","params":{"source":"return true","value":4}})",
        R"({"name":"x","kind":"future","params":{"source":"return true"}})"}) {
        bool rejected = false;
        try { (void)parse_invariants_contract(std::string(R"({"protocol":"dynamo.invariants.v1","ir":"gssa","invariants":[)") + entry + "]}"); }
        catch (const std::invalid_argument &) { rejected = true; }
        check(rejected, std::string("invalid contract accepted: ") + entry);
    }
    // Programmatic construction is checked too, independent of JSON Schema.
    for (auto entry : {lua(""), lua("return true")}) {
        entry.value = 1;
        bool rejected = false;
        try { (void)evaluate_invariants(m, p, {"gssa", {entry}}, {true}); }
        catch (const std::invalid_argument &) { rejected = true; }
        check(rejected, "programmatic malformed Lua contract accepted");
    }
}
} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected graphical example path");
        const auto m = build({"gssa", "graphical", {"ir.lua", "return {name='gssa',kind='graphical',invariants={'policy'}}"}, {}});
        const auto base = build({"gssa", "graphical", {"ir.lua", "return {name='gssa',kind='graphical'}"}, {}});
        const auto p = parse_ssa_program(read(std::filesystem::path(argv[1]) / "contracts/ssa.diamond.json"));
        predicates(base, p);
        contracts(base, p);
        adversarial(base, p);
        check(evaluate_invariants(m, p, {"gssa", {lua("return true", "policy")}}, {true}).front().status ==
              InvariantStatus::satisfied, "explicit Lua mapping of project profile name");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
