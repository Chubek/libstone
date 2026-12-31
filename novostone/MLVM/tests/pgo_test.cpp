#include "MLVM/optimization/pgo.h"

#include "MLVM/ir/compiler_detail.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

namespace {

using namespace mlvm::ilkern::detail;
using Record = const mlvm_k_value *;
using Names = std::vector<std::string_view>;

void check(bool condition, const char *description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

Value strings(std::initializer_list<std::string_view> names)
{
    auto result = array();
    for (auto name : names)
        push(result.get(), string(name));
    return result;
}

Value block(std::string_view name, std::initializer_list<std::string_view> targets,
            long long marker = 0)
{
    auto result = object();
    put(result.get(), "name", string(name));
    put(result.get(), "successors", strings(targets));
    auto body = array();
    auto instruction = object();
    put(instruction.get(), "op", string("pgo_test_accumulate"));
    put(instruction.get(), "value", integer(marker));
    push(body.get(), std::move(instruction));
    put(result.get(), "instructions", std::move(body));

    auto term = object();
    if (targets.size() == 2) {
        put(term.get(), "op", string("cond_br"));
        put(term.get(), "condition", string("%choose_cold"));
        put(term.get(), "true_target", string(*targets.begin()));
        put(term.get(), "false_target", string(*(targets.begin() + 1)));
    } else if (targets.size() == 1) {
        put(term.get(), "op", string("jump"));
        put(term.get(), "target", string(*targets.begin()));
    } else {
        put(term.get(), "op", string("ret"));
    }
    put(result.get(), "terminator", std::move(term));
    return result;
}

Value diamond()
{
    auto function = object();
    put(function.get(), "name", string("diamond"));
    put(function.get(), "entry", string("entry"));
    put(function.get(), "params", strings({"%choose_cold"}));
    auto blocks = array();
    push(blocks.get(), block("entry", {"cold", "hot"}, 1));
    push(blocks.get(), block("cold", {"join"}, 10));
    push(blocks.get(), block("hot", {"join"}, 20));
    push(blocks.get(), block("join", {}, 100));
    push(blocks.get(), block("isolated", {}, 1000));
    put(function.get(), "blocks", std::move(blocks));
    return function;
}

void edge(mlvm_k_value *edges, std::string_view from, std::string_view to, Value count)
{
    auto record = object();
    put(record.get(), "from", string(from));
    put(record.get(), "to", string(to));
    put(record.get(), "count", std::move(count));
    push(edges, std::move(record));
}

Value profile(Record function, Value edges)
{
    auto result = object();
    put(result.get(), "version", integer(1));
    put(result.get(), "entry", clone(get(function, "entry")));
    put(result.get(), "function", clone(get(function, "name")));
    auto successors = object();
    for (auto item : items(get(function, "blocks")))
        put(successors.get(), text(get(item, "name")), clone(get(item, "successors")));
    put(result.get(), "successors", std::move(successors));
    put(result.get(), "edges", std::move(edges));
    return result;
}

Names order(Record function)
{
    Names result;
    for (auto item : items(get(function, "blocks")))
        result.push_back(text(get(item, "name")));
    return result;
}

Record value(const Value &result)
{
    check(text(get(result.get(), "status")) == "ok", "expected successful PGO");
    check(items(get(result.get(), "diagnostics")).empty(), "unexpected success diagnostics");
    return get(result.get(), "value");
}

void check_error(const Value &result, std::string_view operation, std::string_view code)
{
    check(text(get(result.get(), "status")) == "error", "invalid input was accepted");
    check(text(get(result.get(), "operation")) == operation, "unexpected operation");
    check(get(result.get(), "value") && get(result.get(), "value")->kind == MLVM_K_NULL,
          "error exposed a partial result");
    const auto diagnostics = items(get(result.get(), "diagnostics"));
    check(diagnostics.size() == 1 && text(get(diagnostics.front(), "code")) == code,
          "unexpected diagnostic");
}

void expect_error(Record function, Record counts, std::string_view code)
{
    check_error(owned(mlvm_pgo_place(function, counts)), "pgo_place", code);
    auto profiles = array();
    push(profiles.get(), clone(counts));
    check_error(owned(mlvm_pgo_merge(function, profiles.get())), "pgo_merge", code);
}

long long run_diamond(Record function, bool choose_cold)
{
    // Interpret the fixture's explicit, named control flow independently of
    // block placement, including each executed block's distinctive effect.
    const auto blocks = items(get(function, "blocks"));
    auto destination = text(get(function, "entry"));
    long long accumulator = 0;
    for (size_t step = 0; step < blocks.size(); ++step) {
        const auto block = std::find_if(blocks.begin(), blocks.end(), [&](Record item) {
            return text(get(item, "name")) == destination;
        });
        check(block != blocks.end(), "branch target is missing");
        for (auto instruction : items(get(*block, "instructions")))
            accumulator += get(instruction, "value")->as.integer;
        const auto term = get(*block, "terminator");
        const auto op = text(get(term, "op"));
        if (op == "ret")
            return accumulator;
        destination = op == "jump" ? text(get(term, "target"))
            : text(get(term, choose_cold ? "true_target" : "false_target"));
    }
    check(false, "diamond execution did not return");
    return 0;
}

void test_hot_diamond()
{
    const auto function = diamond();
    const auto edges = array();
    edge(edges.get(), "entry", "hot", integer(80));
    edge(edges.get(), "entry", "cold", integer(20));
    edge(edges.get(), "hot", "join", integer(80));
    edge(edges.get(), "cold", "join", integer(20));
    const auto counts = profile(function.get(), clone(edges.get()));
    const auto result = owned(mlvm_pgo_place(function.get(), counts.get()));
    const auto placed = value(result);
    const auto output = get(placed, "function");
    check(get(placed, "changed")->as.boolean, "hot profile did not change layout");
    check(order(output) == Names{"entry", "hot", "join", "cold", "isolated"}, "unexpected hot order");
    check(get(placed, "adjacency_weight_before")->as.integer == 100 &&
              get(placed, "adjacency_weight_after")->as.integer == 160, "incorrect adjacency scores");
    check(order(function.get()) == Names{"entry", "cold", "hot", "join", "isolated"}, "input was mutated");
    check(text(items(get(output, "params")).front()) == "%choose_cold", "lost function metadata");
    for (bool cold : {false, true}) {
        const auto expected = cold ? 111 : 121;
        check(run_diamond(function.get(), cold) == expected &&
                  run_diamond(output, cold) == expected, "branch semantics changed");
    }

    // The profile is keyed by CFG, not by the input's physical block order.
    const auto repeated = owned(mlvm_pgo_place(output, counts.get()));
    check(!get(value(repeated), "changed")->as.boolean, "repeated layout regressed");

    auto cold_edges = array();
    edge(cold_edges.get(), "entry", "cold", integer(80));
    edge(cold_edges.get(), "cold", "join", integer(80));
    const auto cold_counts = profile(function.get(), std::move(cold_edges));
    const auto retuned = owned(mlvm_pgo_place(output, cold_counts.get()));
    check(order(get(value(retuned), "function")) == Names{"entry", "cold", "join", "hot", "isolated"},
          "the alternate profile did not select the cold path");
}

void test_ties_and_cycle()
{
    const auto function = object();
    put(function.get(), "name", string("cycle"));
    put(function.get(), "entry", string("entry"));
    auto blocks = array();
    push(blocks.get(), block("entry", {"head", "tail"}));
    push(blocks.get(), block("spare", {}));
    push(blocks.get(), block("tail", {"head"}));
    push(blocks.get(), block("head", {"tail"}));
    put(function.get(), "blocks", std::move(blocks));

    for (bool reversed : {false, true}) {
        auto edges = array();
        const auto record = [&](std::string_view from, std::string_view to, long long count) {
            edge(edges.get(), from, to, integer(count));
        };
        record("head", "tail", 10);
        record("tail", "head", 10);
        record("entry", reversed ? "tail" : "head", 10);
        record("entry", reversed ? "head" : "tail", 10);
        const auto counts = profile(function.get(), std::move(edges));
        const auto result = owned(mlvm_pgo_place(function.get(), counts.get()));
        check(order(get(value(result), "function")) == Names{"entry", "head", "tail", "spare"},
              "equal counts, record order or cyclic edges changed tie-breaking");
    }
}

void test_preserve_baseline()
{
    const auto function = object();
    put(function.get(), "name", string("baseline"));
    put(function.get(), "entry", string("entry"));
    auto blocks = array();
    push(blocks.get(), block("entry", {"a", "b"}));
    push(blocks.get(), block("b", {"a"}));
    push(blocks.get(), block("a", {"exit"}));
    push(blocks.get(), block("exit", {}));
    put(function.get(), "blocks", std::move(blocks));

    for (const long long baseline_edge_weight : {5, 9}) {
        auto edges = array();
        edge(edges.get(), "entry", "a", integer(10));
        edge(edges.get(), "entry", "b", integer(baseline_edge_weight));
        edge(edges.get(), "b", "a", integer(baseline_edge_weight));
        edge(edges.get(), "a", "exit", integer(10));
        const auto counts = profile(function.get(), std::move(edges));
        const auto result = owned(mlvm_pgo_place(function.get(), counts.get()));
        const auto placed = value(result);
        const long long baseline = 10 + 2 * baseline_edge_weight;
        check(!get(placed, "changed")->as.boolean &&
                  order(get(placed, "function")) == order(function.get()) &&
                  get(placed, "adjacency_weight_before")->as.integer == baseline &&
                  get(placed, "adjacency_weight_after")->as.integer == baseline,
              "layout did not preserve a baseline with equal or higher weight");
    }

    const auto empty_counts = profile(function.get(), array());
    const auto empty_result = owned(mlvm_pgo_place(function.get(), empty_counts.get()));
    check(!get(value(empty_result), "changed")->as.boolean, "empty profile reordered blocks");
}

void test_invalid_inputs()
{
    const auto function = diamond();
    auto counts = profile(function.get(), array());
    auto edges = get(counts.get(), "edges");
    edge(edges, "entry", "hot", integer(-1));
    expect_error(function.get(), counts.get(), "invalid-profile");

    put(edges->as.array.items[0], "count", owned(mlvm_k_number(2.5)));
    expect_error(function.get(), counts.get(), "invalid-profile");
    put(edges->as.array.items[0], "count", integer(1));
    edge(edges, "hot", "cold", integer(1));
    expect_error(function.get(), counts.get(), "invalid-profile");
    put(edges->as.array.items[1], "to", string("unknown"));
    expect_error(function.get(), counts.get(), "invalid-profile");
    put(edges->as.array.items[1], "from", string("entry"));
    put(edges->as.array.items[1], "to", string("hot"));
    expect_error(function.get(), counts.get(), "invalid-profile");
    put(edges->as.array.items[1], "to", string("cold"));
    put(edges->as.array.items[0], "count", integer(std::numeric_limits<long long>::max()));
    expect_error(function.get(), counts.get(), "invalid-profile");

    counts = profile(function.get(), array());
    put(get(counts.get(), "successors"), "entry", strings({"hot", "cold"}));
    expect_error(function.get(), counts.get(), "invalid-profile");
    counts = profile(function.get(), array());
    put(counts.get(), "function", string("stale"));
    expect_error(function.get(), counts.get(), "invalid-profile");
    put(counts.get(), "function", string("diamond"));
    put(counts.get(), "version", integer(2));
    expect_error(function.get(), counts.get(), "invalid-profile");

    counts = profile(function.get(), array());
    const auto blocks = get(function.get(), "blocks");
    auto entry = blocks->as.array.items[0];
    auto cold = blocks->as.array.items[1];
    put(cold, "name", string("entry"));
    expect_error(function.get(), counts.get(), "invalid-cfg");
    put(cold, "name", string("renamed_cold"));
    expect_error(function.get(), counts.get(), "invalid-cfg");
    put(cold, "name", string("cold"));
    put(entry, "successors", strings({"hot", "cold"}));
    expect_error(function.get(), counts.get(), "invalid-cfg");
    put(entry, "successors", strings({"cold", "hot"}));
    put(entry, "terminator", clone(nullptr));
    expect_error(function.get(), counts.get(), "invalid-cfg");
    expect_error(nullptr, counts.get(), "invalid-cfg");
}

void check_merged_diamond(Record merged)
{
    check(merged->as.object.len == 5 && get(merged, "version")->as.integer == 1 &&
              text(get(merged, "function")) == "diamond" && text(get(merged, "entry")) == "entry",
          "merge did not emit a version 1 profile directly");
    const auto successors = get(merged, "successors");
    Names keys;
    for (size_t i = 0; i < successors->as.object.len; ++i)
        keys.push_back(successors->as.object.keys[i]);
    check(keys == Names{"cold", "entry", "hot", "isolated", "join"},
          "successor mapping lost a block or is not in canonical order");
    const auto targets = items(get(successors, "entry"));
    check(targets.size() == 2 && text(targets[0]) == "hot" && text(targets[1]) == "cold",
          "merge reordered the true and false successors");

    const auto counts = items(get(merged, "edges"));
    check(counts.size() == 3, "merge did not emit exactly the nonzero edges");
    const auto check_edge = [&](size_t i, std::string_view from, std::string_view to, long long count) {
        check(text(get(counts[i], "from")) == from && text(get(counts[i], "to")) == to &&
                  get(counts[i], "count")->as.integer == count, "incorrect canonical edge or count");
    };
    check_edge(0, "entry", "cold", 10);
    check_edge(1, "entry", "hot", 80);
    check_edge(2, "hot", "join", 80);
}

void test_merge()
{
    const auto function = diamond();
    auto entry = get(function.get(), "blocks")->as.array.items[0];
    put(entry, "successors", strings({"hot", "cold"}));
    put(get(entry, "terminator"), "true_target", string("hot"));
    put(get(entry, "terminator"), "false_target", string("cold"));

    auto first = array();
    edge(first.get(), "hot", "join", integer(80));
    edge(first.get(), "entry", "hot", integer(30));
    edge(first.get(), "cold", "join", integer(0));
    auto second = array();
    edge(second.get(), "entry", "hot", integer(50));
    edge(second.get(), "entry", "cold", integer(10));
    auto profiles = array();
    push(profiles.get(), profile(function.get(), std::move(first)));
    push(profiles.get(), profile(function.get(), std::move(second)));

    const auto result = owned(mlvm_pgo_merge(function.get(), profiles.get()));
    check(text(get(result.get(), "operation")) == "pgo_merge", "unexpected merge operation");
    const auto merged = value(result);
    check_merged_diamond(merged);

    const auto placed = owned(mlvm_pgo_place(function.get(), merged));
    const auto layout = value(placed);
    const auto reordered = get(layout, "function");
    check(get(layout, "changed")->as.boolean && get(layout, "adjacency_weight_after")->as.integer == 160 &&
              order(reordered) == Names{"entry", "hot", "join", "cold", "isolated"},
          "merged counts did not drive placement");

    // Merge is independent of the order of profile records, profile edges,
    // successor-map entries, and the function's physical layout.
    auto &inputs = profiles->as.array;
    const auto input_edge = get(inputs.items[0], "edges")->as.array.items[1];
    check(get(input_edge, "count")->as.integer == 30,
          "merge modified an input count");
    std::swap(inputs.items[0], inputs.items[1]);
    auto &edges = get(inputs.items[0], "edges")->as.array;
    std::reverse(edges.items, edges.items + edges.len);
    auto &successors = get(inputs.items[0], "successors")->as.object;
    std::reverse(successors.keys, successors.keys + successors.len);
    std::reverse(successors.values, successors.values + successors.len);
    const auto repeated = owned(mlvm_pgo_merge(reordered, profiles.get()));
    check_merged_diamond(value(repeated));

    const auto empty = array();
    const auto identity = owned(mlvm_pgo_merge(function.get(), empty.get()));
    check(items(get(value(identity), "edges")).empty(), "empty merge introduced counts");
    const auto unchanged = owned(mlvm_pgo_place(function.get(), value(identity)));
    check(!get(value(unchanged), "changed")->as.boolean, "empty merge produced an unusable profile");
}

void test_merge_overflow_and_arrays()
{
    const auto function = diamond();
    auto profiles = array();
    auto first = array();
    edge(first.get(), "entry", "hot", integer(std::numeric_limits<long long>::max() - 1));
    auto second = array();
    edge(second.get(), "entry", "hot", integer(1));
    push(profiles.get(), profile(function.get(), std::move(first)));
    push(profiles.get(), profile(function.get(), std::move(second)));
    const auto exact = owned(mlvm_pgo_merge(function.get(), profiles.get()));
    const auto edges = items(get(value(exact), "edges"));
    check(edges.size() == 1 &&
              get(edges.front(), "count")->as.integer == std::numeric_limits<long long>::max(),
          "merge rejected or miscomputed the exact integer limit");

    auto third = array();
    edge(third.get(), "cold", "join", integer(1));
    push(profiles.get(), profile(function.get(), std::move(third)));
    const auto overflow = owned(mlvm_pgo_merge(function.get(), profiles.get()));
    check_error(overflow, "pgo_merge", "invalid-profile");
    const auto diagnostic = items(get(overflow.get(), "diagnostics")).front();
    check(text(get(diagnostic, "message")).starts_with("profiles[2]:"),
          "merge did not identify the failing profile");
    auto last = get(profiles->as.array.items[2], "edges")->as.array.items[0];
    put(last, "from", string("entry"));
    put(last, "to", string("hot"));
    check_error(owned(mlvm_pgo_merge(function.get(), profiles.get())), "pgo_merge", "invalid-profile");
    put(last, "to", string("join"));
    check_error(owned(mlvm_pgo_merge(function.get(), profiles.get())), "pgo_merge", "invalid-profile");

    check_error(owned(mlvm_pgo_merge(function.get(), profiles->as.array.items[0])),
                "pgo_merge", "invalid-profile");
    check_error(owned(mlvm_pgo_merge(function.get(), nullptr)), "pgo_merge", "invalid-profile");
    mlvm_k_value malformed{};
    malformed.kind = MLVM_K_ARRAY;
    malformed.as.array.len = 1;
    check_error(owned(mlvm_pgo_merge(function.get(), &malformed)), "pgo_merge", "invalid-profile");

    const auto counts = profile(function.get(), array());
    const auto successors = get(counts.get(), "successors");
    auto **keys = successors->as.object.keys;
    auto *isolated = keys[4];
    keys[4] = keys[3]; // A duplicate must not substitute for an omitted CFG block.
    check_error(owned(mlvm_pgo_place(function.get(), counts.get())), "pgo_place", "invalid-profile");
    mlvm_k_value *records[] = {counts.get()};
    mlvm_k_value borrowed_profiles{};
    borrowed_profiles.kind = MLVM_K_ARRAY;
    borrowed_profiles.as.array = {records, 1};
    check_error(owned(mlvm_pgo_merge(function.get(), &borrowed_profiles)), "pgo_merge", "invalid-profile");
    keys[4] = isolated;

    const auto blocks = get(function.get(), "blocks");
    auto saved = blocks->as.array.items;
    blocks->as.array.items = nullptr;
    check_error(owned(mlvm_pgo_merge(function.get(), profiles.get())), "pgo_merge", "invalid-cfg");
    blocks->as.array.items = saved;
}

} // namespace

int main()
{
    test_hot_diamond();
    test_ties_and_cycle();
    test_preserve_baseline();
    test_invalid_inputs();
    test_merge();
    test_merge_overflow_and_arrays();
}
