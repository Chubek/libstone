#include "MLVM/optimization/pgo_train.h"

#include "MLVM/ir/compiler_detail.hpp"
#include "MLVM/optimization/pgo.h"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace {

using namespace mlvm::ilkern::detail;
using Record = const mlvm_k_value *;
constexpr auto smallest = std::numeric_limits<long long>::min();
constexpr auto largest = std::numeric_limits<long long>::max();

void check(bool condition, const char *description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

Value names(std::initializer_list<std::string_view> values)
{
    auto result = array();
    for (auto value : values)
        push(result.get(), string(value));
    return result;
}

Value function(std::string_view name, std::string_view argument)
{
    auto result = object();
    put(result.get(), "name", string(name));
    put(result.get(), "entry", string("entry"));
    put(result.get(), "params", names({argument}));
    put(result.get(), "blocks", array());
    return result;
}

Value terminator(std::string_view op)
{
    auto result = object();
    put(result.get(), "op", string(op));
    return result;
}

void add_block(mlvm_k_value *function, std::string_view name,
               std::initializer_list<std::string_view> successors, Value term)
{
    auto block = object();
    put(block.get(), "name", string(name));
    put(block.get(), "instructions", array());
    put(block.get(), "successors", names(successors));
    put(block.get(), "terminator", std::move(term));
    push(get(function, "blocks"), std::move(block));
}

void add_entry(mlvm_k_value *function, std::string_view argument,
               std::string_view yes, std::string_view no)
{
    auto term = terminator("cond_br");
    put(term.get(), "condition", string(argument));
    put(term.get(), "true_target", string(yes));
    put(term.get(), "false_target", string(no));
    add_block(function, "entry", {yes, no}, std::move(term));
}

void add_return(mlvm_k_value *function, std::string_view name, std::string_view op, Value value)
{
    auto term = terminator(op);
    put(term.get(), "value", std::move(value));
    add_block(function, name, {}, std::move(term));
}

Value diamond()
{
    auto result = function("diamond", "%x");
    add_entry(result.get(), "%x", "yes", "no");
    auto br = terminator("br");
    put(br.get(), "operands", names({"literal"}));
    add_block(result.get(), "no", {"literal"}, std::move(br));
    auto jump = terminator("jump");
    put(jump.get(), "target", string("argument"));
    add_block(result.get(), "yes", {"argument"}, std::move(jump));
    add_return(result.get(), "argument", "ret", string("%x"));
    add_return(result.get(), "literal", "return", integer(smallest));
    add_return(result.get(), "isolated", "return", integer(0));
    return result;
}

Value inputs(std::initializer_list<long long> numbers)
{
    auto result = array();
    for (auto number : numbers)
        push(result.get(), integer(number));
    return result;
}

std::vector<long long> integers(Record values)
{
    check(values && values->kind == MLVM_K_ARRAY, "expected array of integers");
    std::vector<long long> result;
    for (auto value : items(values)) {
        check(value && value->kind == MLVM_K_INTEGER, "expected an integer");
        result.push_back(value->as.integer);
    }
    return result;
}

Record success(const Value &result)
{
    check(text(get(result.get(), "status")) == "ok", "expected successful training");
    check(text(get(result.get(), "operation")) == "pgo_train", "wrong envelope operation");
    const auto diagnostics = get(result.get(), "diagnostics");
    check(diagnostics && diagnostics->kind == MLVM_K_ARRAY && diagnostics->as.array.len == 0,
          "unexpected training diagnostics");
    return get(result.get(), "value");
}

void expect_error(Record function, Record samples, long long budget, std::string_view code)
{
    const auto result = owned(mlvm_pgo_train(function, samples, budget));
    check(text(get(result.get(), "status")) == "error", "invalid training succeeded");
    check(text(get(result.get(), "operation")) == "pgo_train", "wrong error operation");
    const auto value = get(result.get(), "value");
    check(value && value->kind == MLVM_K_NULL, "training error exposed a partial result");
    const auto diagnostics = items(get(result.get(), "diagnostics"));
    check(diagnostics.size() == 1 && text(get(diagnostics.front(), "code")) == code &&
              text(get(diagnostics.front(), "severity")) == "error" &&
              !text(get(diagnostics.front(), "message")).empty(), "unexpected error diagnostic");
}

void check_edge(Record edge, std::string_view from, std::string_view to, long long count)
{
    check(text(get(edge, "from")) == from && text(get(edge, "to")) == to,
          "incorrect profile edge");
    const auto value = get(edge, "count");
    check(value && value->kind == MLVM_K_INTEGER && value->as.integer == count,
          "incorrect profile edge count");
}

void test_observed_profile()
{
    auto function = diamond();
    auto samples = inputs({0, -3, 0, smallest, largest});
    const auto result = owned(mlvm_pgo_train(function.get(), samples.get(), 3));
    check(integers(samples.get()) == std::vector<long long>{0, -3, 0, smallest, largest} &&
              text(get(items(get(function.get(), "blocks"))[1], "name")) == "no",
          "training mutated borrowed inputs");
    function.reset();
    samples.reset();

    const auto value = success(result);
    check(integers(get(value, "returns")) ==
              std::vector<long long>{smallest, -3, smallest, smallest, largest},
          "unexpected return values or input order");
    const auto profile = get(value, "profile");
    const auto version = get(profile, "version");
    check(text(get(profile, "function")) == "diamond" && text(get(profile, "entry")) == "entry" &&
              version && version->kind == MLVM_K_INTEGER && version->as.integer == 1,
          "wrong v1 profile identity");
    const auto successors = get(profile, "successors");
    const auto entry = items(get(successors, "entry"));
    const auto isolated = get(successors, "isolated");
    check(successors && successors->kind == MLVM_K_OBJECT && successors->as.object.len == 6 &&
              entry.size() == 2 && text(entry[0]) == "yes" && text(entry[1]) == "no" &&
              isolated && isolated->kind == MLVM_K_ARRAY && isolated->as.array.len == 0,
          "profile did not preserve the full CFG");
    const auto edges = items(get(profile, "edges"));
    check(edges.size() == 4, "unexpected profile edge count");
    check_edge(edges[0], "entry", "yes", 3);
    check_edge(edges[1], "entry", "no", 2);
    check_edge(edges[2], "no", "literal", 2);
    check_edge(edges[3], "yes", "argument", 3);

    function = diamond();
    const auto placed = owned(mlvm_pgo_place(function.get(), profile));
    check(text(get(placed.get(), "status")) == "ok", "placement rejected a collected profile");
    const auto layout = get(placed.get(), "value");
    check(get(layout, "changed")->as.boolean, "observed hot edge did not affect layout");
    samples = inputs({largest, 0});
    const auto retrained = owned(mlvm_pgo_train(get(layout, "function"), samples.get(), 3));
    const auto after = success(retrained);
    check(integers(get(after, "returns")) == std::vector<long long>{largest, smallest},
          "physical block placement changed training semantics");
    const auto rerun_edges = items(get(get(after, "profile"), "edges"));
    check(rerun_edges.size() == 4, "earlier samples leaked into retraining");
    check_edge(rerun_edges[0], "entry", "yes", 1);
    check_edge(rerun_edges[1], "entry", "no", 1);
}

void test_budget_and_sparse_profiles()
{
    const auto cycle = function("cycle", "x");
    add_entry(cycle.get(), "x", "loop", "exit");
    auto jump = terminator("jump");
    put(jump.get(), "target", string("loop"));
    add_block(cycle.get(), "loop", {"loop"}, std::move(jump));
    add_return(cycle.get(), "exit", "ret", integer(7));
    const auto terminating = inputs({0, 0});
    const auto mixed = inputs({0, 1});
    expect_error(cycle.get(), terminating.get(), -1, "invalid-budget");
    expect_error(cycle.get(), terminating.get(), 0, "budget-exceeded");
    expect_error(cycle.get(), terminating.get(), 1, "budget-exceeded");
    expect_error(cycle.get(), mixed.get(), 6, "budget-exceeded");
    expect_error(cycle.get(), mixed.get(), largest, "budget-exceeded");

    const auto result = owned(mlvm_pgo_train(cycle.get(), terminating.get(), 2));
    const auto value = success(result);
    check(integers(get(value, "returns")) == std::vector<long long>{7, 7},
          "budget did not reset per input or branch was misexecuted");
    const auto edges = items(get(get(value, "profile"), "edges"));
    check(edges.size() == 1, "untraversed edges should be omitted");
    check_edge(edges[0], "entry", "exit", 2);

    const auto empty = array();
    const auto no_samples = owned(mlvm_pgo_train(cycle.get(), empty.get(), 0));
    const auto empty_value = success(no_samples);
    check(integers(get(empty_value, "returns")).empty() &&
              items(get(get(empty_value, "profile"), "edges")).empty(),
          "empty training recorded executions");

    const auto identity = function("identity", "x");
    add_return(identity.get(), "entry", "ret", string("x"));
    const auto single_block = owned(mlvm_pgo_train(identity.get(), terminating.get(), 1));
    const auto identity_value = success(single_block);
    check(integers(get(identity_value, "returns")) == std::vector<long long>{0, 0} &&
              items(get(get(identity_value, "profile"), "edges")).empty(),
          "single-block returns should consume one step and traverse no edges");
}

void test_validation()
{
    const auto samples = inputs({0});
    const auto bad_samples = inputs({0});
    push(bad_samples.get(), owned(mlvm_k_number(1.0)));
    const auto function = diamond();
    expect_error(function.get(), nullptr, 3, "invalid-inputs");
    expect_error(function.get(), bad_samples.get(), 3, "invalid-inputs");
    expect_error(nullptr, samples.get(), 3, "invalid-cfg");
    put(function.get(), "params", names({"%x", "%y"}));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(function.get(), "params", names({""}));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(function.get(), "params", names({"%x"}));
    put(function.get(), "entry", string("yes"));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(function.get(), "entry", string("entry"));

    const auto blocks = get(function.get(), "blocks")->as.array.items;
    const auto branch = get(blocks[0], "terminator");
    put(branch, "condition", string("%other"));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(branch, "condition", string("%x"));
    put(blocks[0], "successors", names({"no", "yes"}));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(blocks[0], "successors", names({"yes", "yes"}));
    put(branch, "false_target", string("yes"));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(blocks[0], "successors", names({"unknown", "no"}));
    put(branch, "true_target", string("unknown"));
    put(branch, "false_target", string("no"));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(blocks[0], "successors", names({"yes", "no"}));
    put(branch, "true_target", string("yes"));

    const auto br = get(blocks[1], "terminator");
    put(br, "operands", names({"argument"}));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(br, "operands", names({"literal"}));

    const auto unreachable = blocks[5];
    put(unreachable, "name", string("yes"));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(unreachable, "name", string("isolated"));
    auto body = array();
    push(body.get(), terminator("add"));
    put(unreachable, "instructions", std::move(body));
    expect_error(function.get(), samples.get(), 3, "invalid-cfg");
    put(unreachable, "instructions", array());
    put(get(unreachable, "terminator"), "value", string("%other"));
    const auto empty = array();
    expect_error(function.get(), empty.get(), 0, "invalid-cfg");
}

} // namespace

int main()
{
    test_observed_profile();
    test_budget_and_sparse_profiles();
    test_validation();
}
