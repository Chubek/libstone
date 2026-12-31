#include "../ir/compiler.h"
#include "../ir/compiler_detail.hpp"

#include <iostream>
#include <tuple>
#include <utility>

#ifdef MLVM_TEST_WITH_ISL
#include <isl/union_map.h>
#include <isl/union_set.h>
#endif

namespace {
using namespace mlvm::ilkern::detail;

template<class... Fields>
Value record(Fields &&...fields)
{
    auto output = object();
    (put(output.get(), fields.first, std::move(fields.second)), ...);
    return output;
}

auto field(std::string_view key, Value value)
{
    return std::pair{key, std::move(value)};
}

template<class... Values>
Value list(Values &&...values)
{
    auto output = array();
    (push(output.get(), std::move(values)), ...);
    return output;
}

void check(bool condition, std::string_view message)
{
    if (!condition)
        throw std::runtime_error(std::string(message));
}

Value run(const char *kernel, const char *op, Value payload, bool succeeds = true)
{
    auto options = record(field("operation", string(op)));
    auto reply = owned(mlvm_ilkern_run(kernel, payload.get(), options.get()));
    const auto *result = get(reply.get(), "result");
    const auto expected = succeeds ? "ok" : "error";
    if (text(get(result, "status")) != expected) {
        std::string error = std::string(kernel) + "." + op + ": expected " + expected;
        const auto diagnostics = items(get(result, "diagnostics"));
        if (!diagnostics.empty())
            error += ": " + std::string(text(get(diagnostics.front(), "message")));
        throw std::runtime_error(error);
    }
    return clone(succeeds ? get(result, "value") : get(result, "diagnostics"));
}

bool flag(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_BOOL && value->as.boolean;
}

long long count(const mlvm_k_value *value)
{
    if (!value || value->kind != MLVM_K_INTEGER)
        throw std::runtime_error("expected integer");
    return value->as.integer;
}

#ifdef MLVM_TEST_WITH_ISL
bool same_set(const mlvm_k_value *actual, const char *expected)
{
    const auto *actual_text = actual && actual->kind == MLVM_K_STRING ? actual->as.string : "";
    std::unique_ptr<isl_ctx, decltype(&isl_ctx_free)> ctx(isl_ctx_alloc(), isl_ctx_free);
    std::unique_ptr<isl_union_set, decltype(&isl_union_set_free)>
        a(isl_union_set_read_from_str(ctx.get(), actual_text), isl_union_set_free),
        b(isl_union_set_read_from_str(ctx.get(), expected), isl_union_set_free);
    return isl_union_set_is_equal(a.get(), b.get()) == isl_bool_true;
}

bool same_map(const mlvm_k_value *actual, const char *expected)
{
    const auto *actual_text = actual && actual->kind == MLVM_K_STRING ? actual->as.string : "";
    std::unique_ptr<isl_ctx, decltype(&isl_ctx_free)> ctx(isl_ctx_alloc(), isl_ctx_free);
    std::unique_ptr<isl_union_map, decltype(&isl_union_map_free)>
        a(isl_union_map_read_from_str(ctx.get(), actual_text), isl_union_map_free),
        b(isl_union_map_read_from_str(ctx.get(), expected), isl_union_map_free);
    return isl_union_map_is_equal(a.get(), b.get()) == isl_bool_true;
}
#endif

Value instruction(std::string_view op, std::string_view name, Value operands)
{
    return record(field("op", string(op)), field("result", string(name)), field("operands", std::move(operands)));
}

Value block(std::string_view name, Value instructions, Value successors = array())
{
    return record(field("name", string(name)), field("instructions", std::move(instructions)),
                  field("successors", std::move(successors)));
}

Value function(Value blocks, Value params = array())
{
    return record(field("name", string("example")), field("entry", string("entry")),
                  field("blocks", std::move(blocks)), field("params", std::move(params)));
}

void polyhedral(bool with_isl)
{
    const char *domain = "[N] -> { S[i, j] : 0 <= i < N and 0 <= j < 4 }";
    const char *context = "[N] -> { : N = 8 }";
    const auto query = [&] {
        return record(field("domain", string(domain)), field("context", string(context)));
    };
    for (const auto *op : {"probe_backend", "describe_pipeline"}) {
        auto value = run("langsys.polyhedral.polly_bridge", op, object());
        check(flag(get(get(value.get(), "backend"), "libisl")) == with_isl, "incorrect backend probe");
        check(items(get(value.get(), "pipeline")).size() == 6, "missing pipeline");
    }
    if (!with_isl) {
        auto diagnostics = run("langsys.polyhedral.iteration_domain", "normalize_domain", query(), false);
        check(text(get(items(diagnostics.get()).at(0), "code")) == "unimplemented-operation",
              "optional provider should report unavailable");
        return;
    }
#ifdef MLVM_TEST_WITH_ISL
    const char *access = "{ S[i] -> A[i] : 0 <= i < 8 }";
    const char *schedule = "{ S[i] -> [i] : 0 <= i < 8 }";
    const char *forward = "{ S[i] -> S[i + 1] : 0 <= i < 7 }";
    for (const auto *op : {"normalize_domain", "summarize_domain"}) {
        auto value = run("langsys.polyhedral.iteration_domain", op, query());
        check(same_set(get(value.get(), "lexmin"), "[N] -> { S[0, 0] }"), "incorrect lexical minimum");
        check(!flag(get(value.get(), "is_empty")), "nonempty iteration domain was lost");
    }
    for (const auto *op : {"extract_parameters", "gist_with_context"}) {
        auto value = run("langsys.polyhedral.parameter_context", op, query());
        check(count(get(value.get(), "parameter_count")) == 1, "parameter count");
        check(text(get(value.get(), "parameter_context")).find("N = 8") != std::string_view::npos,
              "context not intersected");
    }
    for (const auto *op : {"normalize_access", "summarize_access"}) {
        auto value = run("langsys.polyhedral.access_relation", op,
                         record(field("access", string(access)), field("domain", string("{ S[i = 3] }"))));
        check(same_set(get(value.get(), "footprint"), "{ A[3] }"), "access domain restriction");
        check(get(value.get(), "inverse"), "missing inverse access map");
    }
    for (const auto *op : {"compute_footprint", "summarize_footprint"}) {
        auto value = run("langsys.polyhedral.footprint", op,
                         record(field("accesses", list(string(access), string("{ T[] -> A[15] }")))));
        check(same_set(get(value.get(), "footprint"), "{ A[i] : 0 <= i < 8; A[15] }"),
              "footprint did not union access maps");
    }
    auto parts = run("langsys.polyhedral.array_partition", "partition_footprint",
                     record(field("accesses", string(access)),
                            field("partitions", record(field("first", string("{ A[i] : 0 <= i < 4 }"))))));
    check(same_set(get(get(parts.get(), "partitions"), "first"), "{ A[i] : 0 <= i < 4 }"),
          "missing footprint partition intersection");
    check(same_set(get(parts.get(), "unpartitioned"), "{ A[i] : 4 <= i < 8 }"),
          "missing uncovered footprint");
    for (const auto *op : {"close_dependences", "detect_dependence_cycles"}) {
        auto value = run("langsys.polyhedral.dependence_closure", op,
                         record(field("dependences", string("{ S[0] -> S[1]; S[1] -> S[0] }"))));
        check(flag(get(value.get(), "exact")) && flag(get(value.get(), "has_cycles")), "dependence cycle");
    }
    for (const auto *op : {"scatter_relation", "invert_scattering"}) {
        auto value = run("langsys.polyhedral.scattering", op,
                         record(field("schedule", string(schedule)), field("relation", string("{ T[] -> S[2] }"))));
        check(same_map(get(value.get(), "inverse"), "{ [2] -> T[] }"),
              "incorrect inverse scattering");
    }
    for (const auto *op : {"normalize_schedule", "summarize_schedule"}) {
        auto value = run("langsys.polyhedral.schedule_normalization", op, record(field("schedule", string(schedule))));
        check(get(value.get(), "range") && get(value.get(), "reverse"), "missing schedule summary");
    }
    for (const auto *deps : {forward, "{ S[5] -> S[0] }"}) {
        auto value = run("langsys.polyhedral.schedule_legality", "check_schedule_legality",
                         record(field("schedule", string(schedule)), field("dependences", string(deps))));
        check(flag(get(value.get(), "is_legal")) == (deps == forward), "schedule legality");
    }
    for (const auto *op : {"apply_schedule_transform", "tile", "interchange", "skew", "fuse"}) {
        auto value = run("langsys.polyhedral.schedule_transform", op,
                         record(field("schedule", string(schedule)), field("dependences", string(forward)),
                                field("transform", string("{ [i] -> [i + 1] }"))));
        check(flag(get(value.get(), "changed")), "affine transform did not change schedule");
    }
    run("langsys.polyhedral.schedule_transform", "skew",
        record(field("schedule", string(schedule)), field("dependences", string(forward)),
               field("transform", string("{ [i] -> [-i] }"))), false);
    run("langsys.polyhedral.schedule_transform", "tile",
        record(field("schedule", string(schedule)), field("transform", string("{ [i] -> [i] : i <= 3 }"))), false);
    for (const auto *op : {"analyze_parallelism", "find_parallel_dimensions", "mark_vectorizable"}) {
        auto value = run("langsys.polyhedral.parallelism", op,
                         record(field("domain", string("{ S[i, j] : 0 <= i, j < 4 }")),
                                field("dependences", string("{ S[i,j] -> S[i + 1,j] : 0 <= i < 3 and 0 <= j < 4 }"))));
        check(items(get(value.get(), "dimensions")).size() >= 2, "missing schedule dimensions");
        check(items(get(value.get(), "parallel_dimensions")).size() == 1, "parallelism ignored dependences");
    }
#else
    check(false, "test configured without access to libisl headers");
#endif
}

void cfg_and_optimization()
{
    const auto input = [] {
        auto loop = block("loop", list(), list(string("loop"), string("exit")));
        put(loop.get(), "condition", boolean(true));
        return function(list(
            block("entry", list(instruction("add", "x", list(string("p"), integer(1))),
                                instruction("add", "y", list(string("p"), integer(1))),
                                instruction("mul", "z", list(string("y"), integer(2)))),
                  list(string("loop"))),
            std::move(loop),
            block("exit", list(instruction("ret", "", list(string("z"))))),
            block("dead", list(instruction("ret", "", list(integer(0)))))),
            list(string("p")));
    };
    for (const auto *op : {"build_def_use", "track_uses"}) {
        auto value = run("langsys.ir.def_use_graph", op, input());
        const auto *facts = get(get(value.get(), "def_use_graph"), "example");
        check(items(get(get(facts, "uses"), "p")).size() == 2, "missing def-use edges");
    }
    auto dominators = run("langsys.ir.dominator_tree", "compute_dominators", input());
    const auto *tree = get(get(dominators.get(), "dominators"), "example");
    check(text(get(get(tree, "idom"), "loop")) == "entry", "incorrect immediate dominator");
    auto frontier = run("langsys.ir.dominator_tree", "compute_frontiers", input());
    check(items(get(get(get(frontier.get(), "frontiers"), "example"), "loop")).size() == 1,
          "missing self-loop frontier");
    for (const auto *op : {"discover_loops", "nest_loops"}) {
        auto value = run("langsys.ir.loop_nest", op, input());
        check(get(value.get(), op == std::string_view("discover_loops") ? "loops" : "loop_forest"),
              "missing loop facts");
    }
    for (const auto *op : {"compute_reachable", "warn_unreachable_code", "detect_dead_blocks"}) {
        auto value = run("langsys.validator.reachability", op, input());
        const auto dead = items(get(get(get(value.get(), "reachability"), "example"), "dead_blocks"));
        check(dead.size() == 1 && text(dead.front()) == "dead", "unreachable block missing");
    }
    for (const auto *op : {"check_ssa_properties", "check_phi_consistency", "check_def_use_wellformedness"}) {
        auto value = run("langsys.validator.ir_invariants", op, input());
        check(flag(get(value.get(), "valid")), "well-formed SSA was rejected");
    }
    auto value = run("langsys.validator.ir_invariants", "check_dominator_tree",
                     record(field("data", input()), field("idom", clone(get(tree, "idom")))));
    check(flag(get(value.get(), "valid")), "computed dominator tree did not verify");
    auto conflict = input();
    auto *invalid_loop = const_cast<mlvm_k_value *>(items(get(conflict.get(), "blocks")).at(1));
    put(invalid_loop, "terminator",
        record(field("op", string("cond_br")), field("cond", boolean(true)),
               field("true_target", string("exit")), field("false_target", string("loop"))));
    run("langsys.optimization.global_value_numbering", "merge_equivalences", std::move(conflict), false);
    auto duplicate_edges = input();
    put(const_cast<mlvm_k_value *>(items(get(duplicate_edges.get(), "blocks")).at(1)),
        "successors", list(string("loop"), string("loop")));
    run("langsys.ir.loop_nest", "discover_loops", std::move(duplicate_edges), false);

    auto diamond = [] {
        return function(list(block("entry", list(), list(string("a"), string("b"))),
                             block("a", list(instruction("const", "value", list())), list(string("join"))),
                             block("b", list(), list(string("join"))),
                             block("join", list(instruction("ret", "", list(string("value")))))));
    };
    for (const auto *op : {"track_definiteness", "check_before_use", "warn_uninitialized"}) {
        auto initialization = run("langsys.validator.initialization", op, diamond());
        check(!flag(get(initialization.get(), "valid")), "missing initialization on one CFG path");
        check(items(get(initialization.get(), "diagnostics")).size() == 1, "uninitialized-use diagnostic");
    }
    for (const auto [kernel, op] : {
             std::pair{"langsys.ir.value_numbering", "assign_values"},
             {"langsys.ir.value_numbering", "fold_equivalences"},
             {"langsys.optimization.global_value_numbering", "number_values"},
             {"langsys.optimization.global_value_numbering", "merge_equivalences"},
             {"langsys.optimization.common_subexpression_elimination", "find_common_subexpressions"},
             {"langsys.optimization.common_subexpression_elimination", "reuse_values"}}) {
        auto value = run(kernel, op, input());
        const auto *numbers = get(get(value.get(), "value_numbers"), "example");
        check(count(get(numbers, "x")) == count(get(numbers, "y")), "equivalent expressions have different numbers");
        check(count(get(value.get(), "reused")) == 1, "expected exactly one redundant computation");
    }
    auto reduced = run("langsys.optimization.strength_reduction", "reduce_strength", input());
    check(count(get(reduced.get(), "rewritten")) == 1, "integer strength reduction");
    auto copied = run("langsys.optimization.inlining", "clone_function_body",
                      record(field("data", input()), field("function", string("example")),
                             field("new_name", string("clone"))));
    check(items(get(get(copied.get(), "module"), "functions")).size() == 2, "function clone missing");

    auto parameterless = function(list(block("entry", list(instruction("ret", "", list(integer(0)))))));
    put(parameterless.get(), "name", string("%callback"));
    auto hook = instruction("call", "", list(string("managed")));
    put(hook.get(), "callee", string("%callback"));
    auto indirect_caller = function(list(block("entry", list(instruction("alloc", "managed", list()),
                                                              std::move(hook),
                                                              instruction("ret", "", list(integer(0)))))),
                                    list(string("%callback")));
    auto calls = record(field("functions", list(std::move(parameterless), std::move(indirect_caller))));
    auto effects = run("langsys.analyzer.side_effect", "check_purity", clone(calls.get()));
    const auto *actual_effects = get(get(get(effects.get(), "functions"), "example"), "effects");
    bool unknown = false;
    for (const auto *effect : items(actual_effects))
        unknown |= text(effect) == "unknown";
    check(unknown, "an indirect call cannot resolve to a coincidentally named function");
    auto escaped = run("langsys.analyzer.escape_analysis", "track_capture", std::move(calls));
    const auto *allocation = get(get(get(get(escaped.get(), "escape_summary"), "example"), "allocations"), "managed");
    check(flag(get(allocation, "escapes")), "unknown indirect call must conservatively capture its argument");
    auto indirect_invalid = function(list(block("entry", list(instruction("call", "", list(string("absent"))),
                                                                instruction("ret", "", list(integer(0)))))));
    auto *indirect_inst = const_cast<mlvm_k_value *>(
        items(get(items(get(indirect_invalid.get(), "blocks")).front(), "instructions")).front());
    put(indirect_inst, "callee", string("%missing"));
    run("langsys.analyzer.side_effect", "check_purity", std::move(indirect_invalid), false);
    auto indirect_pointer = function(list(block("entry", list(instruction("alloc", "managed", list()),
                                                               instruction("ret", "", list(string("managed")))))));
    auto extra = instruction("load", "read", list());
    put(extra.get(), "ptr", string("%undefined"));
    auto *indirect_block = const_cast<mlvm_k_value *>(items(get(indirect_pointer.get(), "blocks")).front());
    put(indirect_block, "instructions", list(instruction("alloc", "managed", list()), std::move(extra),
                                              instruction("ret", "", list(string("managed")))));
    run("langsys.analyzer.points_to", "andersen_analysis", std::move(indirect_pointer), false);

    auto params = list(record(field("name", string("p")), field("type", string("i64"))));
    auto numbered = function(list(block("entry", list(instruction("add", "early", list(string("p"), integer(1))),
                                                       instruction("add", "source", list(string("p"), integer(1))),
                                                       instruction("add", "late", list(string("source"), integer(1)))))),
                             std::move(params));
    auto numbers = run("langsys.ir.value_numbering", "fold_equivalences", std::move(numbered));
    check(count(get(numbers.get(), "reused")) == 1, "available expression was not reused safely");
    const auto *numbered_fn = items(get(get(numbers.get(), "module"), "functions")).front();
    const auto numbered_body = items(get(items(get(numbered_fn, "blocks")).front(), "instructions"));
    check(text(get(numbered_body.back(), "op")) == "add", "distinct expression must not reuse a self-definition");

    auto callee = function(list(block("entry", list(instruction("ret", "", list(string("v")))))),
                           list(string("v")));
    put(callee.get(), "name", string("identity"));
    auto call = instruction("call", "r", list(integer(42)));
    put(call.get(), "callee", string("identity"));
    auto caller = function(list(block("entry", list(std::move(call), instruction("ret", "", list(string("r")))))));
    auto inlined = run("langsys.optimization.inlining", "inline_calls",
                       record(field("functions", list(std::move(callee), std::move(caller)))));
    check(count(get(get(inlined.get(), "report"), "inlined_sites")) == 1, "eligible direct call did not inline");

    auto loop = function(list(block("entry", list(), list(string("loop"))),
                              block("loop", list(), list(string("loop"), string("exit"))),
                              block("exit", list(instruction("ret", "", list(integer(0)))))),
                         list(string("take_loop")));
    auto headers = items(get(loop.get(), "blocks"));
    put(const_cast<mlvm_k_value *>(headers.at(1)), "condition", string("take_loop"));
    auto invariant = run("langsys.transformer.loop_unswitch", "find_invariant_condition", std::move(loop));
    check(count(get(invariant.get(), "total")) == 1, "invariant conditional was not identified");
    auto cold = input();
    put(const_cast<mlvm_k_value *>(items(get(cold.get(), "blocks")).at(2)), "frequency",
        owned(mlvm_k_number(0.01)));
    auto outline = run("langsys.transformer.outlining", "find_cold_region", std::move(cold));
    check(items(get(outline.get(), "cold_candidates")).size() == 1, "cold block not identified");
}

void ssa_transforms()
{
    const auto constant = [](long long value) {
        auto result = instruction("const", "x", list());
        put(result.get(), "value", integer(value));
        return result;
    };
    const auto diamond = [&] {
        auto entry = block("entry", list(), list(string("a"), string("b")));
        put(entry.get(), "condition", boolean(true));
        return function(list(std::move(entry), block("a", list(constant(10)), list(string("join"))),
                             block("b", list(constant(20)), list(string("join"))),
                             block("join", list(instruction("ret", "", list(string("x")))))));
    };
    for (const auto *op : {"build_ssa", "insert_phi"}) {
        auto ssa = run("langsys.ir.ssa_builder", op, diamond());
        const auto assigned = items(get(ssa.get(), "inserted_phis"));
        check(assigned.size() == 1 && text(get(assigned.front(), "block")) == "join", "missing SSA join phi");
        auto lowered = run("langsys.ir.phi_elimination", "eliminate_phi", clone(get(ssa.get(), "module")));
        check(count(get(lowered.get(), "split_edges")) == 2, "phi copies must be on the two incoming edges");
    }

    auto cyclic = run("langsys.ir.phi_elimination", "resolve_parallel_copy",
                      record(field("copies", list(record(field("dst", string("a")), field("src", string("b"))),
                                                  record(field("dst", string("b")), field("src", string("a")))))));
    const auto copies = items(get(cyclic.get(), "instructions"));
    check(copies.size() == 3, "parallel-copy cycle must use a temporary");
    check(text(get(copies.front(), "result")).starts_with("%pcopy."), "cycle preservation temporary");

    const auto local_memory = [] {
        auto slot = instruction("alloca", "local", list());
        put(slot.get(), "slot_type", string("i64"));
        auto store = instruction("store", "", list(string("local"), integer(42)));
        put(store.get(), "type", string("i64"));
        auto load = instruction("load", "loaded", list(string("local")));
        put(load.get(), "type", string("i64"));
        return function(list(block("entry", list(std::move(slot), std::move(store), std::move(load),
                                                  instruction("ret", "", list(string("loaded")))))));
    };
    for (const auto *op : {"promote_memory", "scalarize_slots"}) {
        auto promoted = run("langsys.ir.mem2reg", op, local_memory());
        check(items(get(promoted.get(), "promoted_slots")).size() == 1, "eligible local slot was not promoted");
        const auto *f = items(get(get(promoted.get(), "module"), "functions")).front();
        const auto *entry = items(get(f, "blocks")).front();
        const auto body = items(get(entry, "instructions"));
        check(body.size() == 3 && text(get(body[0], "op")) == "copy" && text(get(body[1], "op")) == "copy",
              "promotion did not rewrite slot accesses");
    }
    const auto aggregate = [] {
        auto slot = instruction("alloca", "pair", list());
        put(slot.get(), "field_types", list(string("bool"), string("i64")));
        auto address = instruction("field_addr", "address", list(string("pair"), integer(1)));
        auto store = instruction("store", "", list(string("address"), integer(42)));
        put(store.get(), "type", string("i64"));
        auto load = instruction("load", "loaded", list(string("address")));
        put(load.get(), "type", string("i64"));
        return function(list(block("entry", list(std::move(slot), std::move(address), std::move(store),
                                                 std::move(load), instruction("ret", "", list(string("loaded")))))));
    };
    for (auto [kernel, op] : {
             std::pair{"langsys.transformer.scalar_replacement", "find_aggregate_alloca"},
             {"langsys.transformer.scalar_replacement", "split_into_scalars"},
             {"langsys.transformer.scalar_replacement", "rewrite_accesses"},
             {"langsys.transformer.scalar_replacement", "dead_aggregate_removal"},
             {"langsys.optimization.scalar_replacement_of_aggregates", "split_aggregates"},
             {"langsys.optimization.scalar_replacement_of_aggregates", "promote_fields"}}) {
        auto result = run(kernel, op, aggregate());
        const auto report = items(get(result.get(), "aggregate_allocations"));
        check(report.size() == 1 && count(get(report.front(), "scalar_slots")) == 1,
              "aggregate field slot was not identified");
        if (op == std::string_view("promote_fields"))
            check(items(get(result.get(), "promoted_slots")).size() == 1, "scalar field was not promoted");
    }
}

void sparse_constants()
{
    const auto input = [] {
        auto flag = instruction("const", "take_left", list());
        put(flag.get(), "value", boolean(true));
        auto entry = block("entry", list(std::move(flag)), list(string("left"), string("right")));
        put(entry.get(), "condition", string("take_left"));
        auto phi = instruction("phi", "x", list());
        put(phi.get(), "incoming",
            list(record(field("block", string("left")), field("value", integer(41))),
                 record(field("block", string("right")), field("value", integer(10)))));
        return function(list(std::move(entry), block("left", list(), list(string("join"))),
                             block("right", list(), list(string("join"))),
                             block("join", list(std::move(phi), instruction("add", "y", list(string("x"), integer(1))),
                                                 instruction("ret", "", list(string("y")))))));
    };
    auto propagated = run("langsys.optimization.sparse_conditional_constant_propagation", "propagate_constants", input());
    check(count(get(get(get(propagated.get(), "states"), "example"), "y")) == 42,
          "SCCP joined values on a nonexecutable edge");
    check(count(get(propagated.get(), "propagated")) == 1, "known arithmetic was not replaced");
    auto pruned = run("langsys.optimization.sparse_conditional_constant_propagation", "prune_feasible_edges", input());
    const auto *selected = items(get(get(pruned.get(), "module"), "functions")).front();
    const auto blocks = items(get(selected, "blocks"));
    check(blocks.size() == 3 && text(get(blocks[1], "name")) == "left", "SCCP kept a dead block");
    const auto *phi = items(get(blocks[2], "instructions")).front();
    check(items(get(phi, "incoming")).size() == 1, "SCCP left a stale phi edge");
}

void loop_and_outline_transforms()
{
    const auto counted = [] {
        auto phi = instruction("phi", "i", list());
        put(phi.get(), "incoming",
            list(record(field("block", string("entry")), field("value", integer(0))),
                 record(field("block", string("loop")), field("value", string("next")))));
        auto header = block("loop", list(std::move(phi), instruction("mul", "twice", list(string("i"), integer(2))),
                                         instruction("add", "next", list(string("i"), integer(1))),
                                         instruction("lt", "more", list(string("next"), integer(5)))),
                            list(string("loop"), string("exit")));
        put(header.get(), "condition", string("more"));
        auto exit_phi = instruction("phi", "final", list());
        put(exit_phi.get(), "incoming", list(record(field("block", string("loop")), field("value", string("twice")))));
        return function(list(block("entry", list(), list(string("loop"))), std::move(header),
                             block("exit", list(std::move(exit_phi), instruction("ret", "", list(string("final")))))));
    };
    for (const auto *op : {"unroll_loops", "replicate_bodies"}) {
        auto unrolled = run("langsys.optimization.loop_unrolling", op,
                            record(field("data", counted()), field("function", string("example")),
                                   field("header", string("loop")), field("factor", integer(3))));
        const auto *selected = items(get(get(unrolled.get(), "module"), "functions")).front();
        const auto unrolled_blocks = items(get(selected, "blocks"));
        check(count(get(unrolled.get(), "copies")) == 3 && unrolled_blocks.size() == 5,
              "loop missing unrolled copies");
        const auto *exit_phi = items(get(unrolled_blocks.back(), "instructions")).front();
        check(items(get(exit_phi, "incoming")).size() == 3, "missing exit phi edge for a replicated loop body");
    }
    auto strength = run("langsys.optimization.strength_reduction", "rewrite_inductions", counted());
    check(count(get(strength.get(), "rewritten")) == 1, "multiply using loop induction was not reduced");

    const auto invariant = [] {
        auto loop = block("loop", list(instruction("add", "answer", list(integer(40), integer(2)))),
                          list(string("loop"), string("exit")));
        put(loop.get(), "condition", string("keep_going"));
        return function(list(block("entry", list(), list(string("loop"))), std::move(loop),
                             block("exit", list(instruction("ret", "", list(string("answer")))))),
                        list(string("keep_going")));
    };
    for (const auto *op : {"clone_loop_body", "hoist_branch_outside"}) {
        auto unswitched = run("langsys.transformer.loop_unswitch", op,
                              record(field("data", invariant()), field("function", string("example")),
                                     field("header", string("loop"))));
        const auto *selected = items(get(get(unswitched.get(), "module"), "functions")).front();
        const auto transformed = items(get(selected, "blocks"));
        check(transformed.size() == 5 && text(get(transformed[1], "condition")) == "keep_going",
              "loop branch was not hoisted to a dispatch block");
        check(items(get(transformed[2], "successors")).size() == 1 &&
              items(get(transformed[3], "successors")).size() == 1, "cloned paths were not specialized");
    }
    for (const auto *op : {"extract_to_function", "insert_call", "remap_returns"}) {
        auto outlined = run("langsys.transformer.outlining", op,
                            record(field("data", invariant()), field("function", string("example")),
                                   field("block", string("exit"))));
        const auto functions = items(get(get(outlined.get(), "module"), "functions"));
        check(functions.size() == 2, "outlining did not create a helper");
        const auto *caller_exit = items(get(functions[0], "blocks")).back();
        check(text(get(items(get(caller_exit, "instructions")).front(), "op")) == "call",
              "outlined block was not replaced by a call");
        check(text(get(get(caller_exit, "terminator"), "op")) == "ret", "caller return was not retained");
    }
}

void integration_safety()
{
    const auto unrelated = [] {
        return function(list(block("entry", list(instruction("const", "value", list()),
                                                   instruction("ret", "", list(string("value")))))));
    };
    auto other_ir = run("langsys.ir.critical_edges", "summarize", unrelated());
    check(other_ir->kind == MLVM_K_OBJECT, "unrelated structural IR executor stopped working");
    auto other_analyzer = run("langsys.analyzer.nullability", "summarize", unrelated());
    check(other_analyzer->kind == MLVM_K_OBJECT, "unrelated structural analyzer stopped working");
    auto other_transformer = run("langsys.transformer.jump_threading", "summarize", unrelated());
    check(other_transformer->kind == MLVM_K_OBJECT, "unrelated structural transformer stopped working");
    auto escape_summary = run("langsys.memory.escape_tracking", "summarize", unrelated());
    check(escape_summary->kind == MLVM_K_OBJECT && !get(escape_summary.get(), "escape_summary"),
          "preexisting structural summarize behavior was replaced");
}

void interchange(bool with_isl)
{
    const auto rectangular = [](std::string_view access) {
        const auto axis = [](std::string_view label, std::string_view name, std::string_view next,
                             std::string_view guard, std::string_view pre, std::string_view latch,
                             std::string_view forward, std::string_view leave) {
            auto phi = instruction("phi", name, list());
            put(phi.get(), "incoming",
                list(record(field("block", string(pre)), field("value", integer(0))),
                     record(field("block", string(latch)), field("value", string(next)))));
            auto value = block(label, list(std::move(phi), instruction("lt", guard, list(string(name), integer(3)))),
                               list(string(forward), string(leave)));
            put(value.get(), "condition", string(guard));
            return value;
        };
        auto store = instruction("store", "", list(string("buffer"), string("i"), string("j")));
        put(store.get(), "access", string(access));
        auto program = function(list(
            block("entry", list(), list(string("outer"))),
            axis("outer", "i", "next_i", "more_i", "entry", "outer_latch", "inner_pre", "exit"),
            block("inner_pre", list(), list(string("inner"))),
            axis("inner", "j", "next_j", "more_j", "inner_pre", "inner_latch", "body", "outer_latch"),
            block("body", list(std::move(store)), list(string("inner_latch"))),
            block("inner_latch", list(instruction("add", "next_j", list(string("j"), integer(1)))), list(string("inner"))),
            block("outer_latch", list(instruction("add", "next_i", list(string("i"), integer(1)))), list(string("outer"))),
            block("exit", list(instruction("ret", "", list(integer(0)))))), list(string("buffer")));
        return record(field("data", std::move(program)), field("function", string("example")),
                      field("outer", string("outer")), field("inner", string("inner")),
                      field("verified_accesses", boolean(true)));
    };
    for (const auto *op : {"interchange_loops", "reshape_iteration_space"}) {
        auto reply = run("langsys.optimization.loop_interchange", op,
                         rectangular("{ S[i,j] -> A[i,j] }"), with_isl);
        if (with_isl) {
            check(text(get(reply.get(), "outer_induction")) == "j", "outer induction was not interchanged");
            const auto *selected = items(get(get(reply.get(), "module"), "functions")).front();
            const auto *outer = items(get(selected, "blocks")).at(1);
            check(text(get(outer, "condition")) == "more_j", "outer header retained the old guard");
        } else {
            check(text(get(items(reply.get()).front(), "code")) == "unimplemented-operation",
                  "interchange must require the legality provider");
        }
    }
    if (with_isl)
        run("langsys.optimization.loop_interchange", "interchange_loops",
            rectangular("{ S[i,j] -> A[i+j] }"), false);
}

void memory_and_analysis()
{
    const auto bytes = [](std::string_view name, long long size, long long alignment) {
        return record(field("name", string(name)), field("size", integer(size)), field("alignment", integer(alignment)));
    };
    for (const auto *op : {"layout_struct", "layout_union", "layout_object"}) {
        auto value = run("langsys.memory.layout", op,
                         record(field("fields", list(bytes("a", 9, 1), bytes("b", 8, 8)))));
        check(count(get(value.get(), "size")) == (op == std::string_view("layout_union") ? 16 : 24),
              "incorrect aggregate layout size");
    }
    auto array = run("langsys.memory.layout", "layout_array",
                     record(field("element", bytes("e", 3, 4)), field("count", integer(3))));
    check(count(get(array.get(), "size")) == 12, "array stride must include padding");
    for (const auto *op : {"select_allocator", "size_class", "lower_allocate", "lower_deallocate"}) {
        auto request = bytes("heap", 13, 8);
        put(request.get(), "value", string("allocation"));
        put(request.get(), "result", string("allocation"));
        put(request.get(), "target_runtime", record(field("allocate", string("allocate_bytes")),
                                                   field("deallocate", string("free_bytes")),
                                                   field("size_classes", list(integer(8), integer(16), integer(32)))));
        auto value = run("langsys.memory.allocator", op, std::move(request));
        check(text(get(value.get(), "storage")) == "heap", "default allocator");
        if (op == std::string_view("size_class"))
            check(count(get(value.get(), "size_class")) == 16, "incorrect size class");
        if (std::string_view(op).starts_with("lower_"))
            check(items(get(value.get(), "instructions")).size() == 1, "lowered runtime call missing");
    }
    const auto event = [](std::string_view op, std::string_view name) {
        return record(field("op", string(op)), field("value", string(name)));
    };
    const auto trace = [&] {
        auto borrow = event("borrow", "p");
        put(borrow.get(), "result", string("loan"));
        return record(field("events", list(event("own", "p"), std::move(borrow), event("free", "p"),
                                           event("end_borrow", "loan"), event("free", "p"), event("use", "p"))));
    };
    for (auto [kernel, op] : {
             std::pair{"langsys.memory.borrow_checker", "infer_borrows"},
             {"langsys.memory.borrow_checker", "check_aliasing"}, {"langsys.memory.borrow_checker", "check_moves"},
             {"langsys.memory.borrow_checker", "emit_diagnostics"},
             {"langsys.validator.ownership", "track_ownership"}, {"langsys.validator.ownership", "check_borrow_lifetime"},
             {"langsys.validator.ownership", "detect_use_after_move"}, {"langsys.validator.ownership", "check_mut_aliasing"},
             {"langsys.memory.lifetime", "check_use_after_free"}}) {
        auto value = run(kernel, op, trace());
        check(!flag(get(value.get(), "valid")) && items(get(value.get(), "diagnostics")).size() == 2,
              "ownership path did not diagnose a live loan and use-after-free");
    }
    auto placement = run("langsys.memory.lifetime", "place_drops",
                         record(field("events", list(event("own", "first"), event("own", "second")))));
    const auto placed = items(get(placement.get(), "events"));
    check(placed.size() == 4 && text(get(placed[2], "value")) == "second" &&
          text(get(placed[3], "value")) == "first", "scope drops must be in reverse acquisition order");
    auto extension = run("langsys.memory.lifetime", "extend_lifetime",
                         record(field("events", list(event("own", "local"), event("drop", "local"),
                                                     event("use", "local"))),
                                field("value", string("local")), field("through", integer(2))));
    check(text(get(items(get(extension.get(), "events")).back(), "op")) == "drop",
          "explicit drop did not move to the requested point");
    const auto ir = [] {
        return function(list(block("entry", list(instruction("alloca", "p", list()),
                                                  instruction("copy", "q", list(string("p"))),
                                                  instruction("ret", "", list(string("q")))))));
    };
    for (const auto *op : {"andersen_analysis", "steensgaard_analysis", "query_points_to", "build_constraint_graph"}) {
        auto value = run("langsys.analyzer.points_to", op,
                         record(field("data", ir()), field("value", string("q"))));
        if (op == std::string_view("build_constraint_graph"))
            check(items(get(value.get(), "constraints")).size() == 2, "missing pointer constraints");
        else if (op == std::string_view("query_points_to"))
            check(items(get(value.get(), "points_to")).size() == 1, "pointer query returned no location");
        else
            check(items(get(get(value.get(), "points_to"), "example::q")).size() == 1, "pointer copy was not solved");
    }
    for (const auto [kernel, op] : {
             std::pair{"langsys.analyzer.escape_analysis", "track_capture"},
             {"langsys.analyzer.escape_analysis", "decide_stack_alloc"},
             {"langsys.analyzer.escape_analysis", "decide_heap_alloc"},
             {"langsys.analyzer.escape_analysis", "propagate_noescape"},
             {"langsys.memory.escape_tracking", "collect_uses"},
             {"langsys.memory.escape_tracking", "propagate_escape"},
             {"langsys.memory.escape_tracking", "classify_allocation"}}) {
        auto value = run(kernel, op, ir());
        const auto *facts = get(get(get(get(value.get(), "escape_summary"), "example"), "allocations"), "p");
        check(flag(get(facts, "escapes")), "returning a derived pointer escapes its allocation");
    }
    const auto nested_allocation = [](bool escapes) {
        return function(list(block("entry", list(instruction("alloc", "holder", list()),
            instruction("alloc", "child", list()), instruction("store", "", list(string("holder"), string("child"))),
            instruction("ret", "", escapes ? list(string("holder")) : list(integer(0)))))));
    };
    for (bool escapes : {false, true}) {
        auto value = run("langsys.analyzer.escape_analysis", "track_capture", nested_allocation(escapes));
        const auto *allocations = get(get(get(value.get(), "escape_summary"), "example"), "allocations");
        check(flag(get(get(allocations, "child"), "escapes")) == escapes,
              "contained reference escape must follow its destination container");
    }
    for (const auto *op : {"classify_effects", "summarize_function", "check_purity", "propagate_effects"}) {
        auto value = run("langsys.analyzer.side_effect", op, ir());
        const auto *facts = get(get(value.get(), "functions"), "example");
        check(text(items(get(facts, "effects")).at(0)) == "allocate" && !flag(get(facts, "pure")),
              "allocation effect missing");
    }
    auto live = run("langsys.memory.lifetime", "compute_liveness", ir());
    check(get(get(get(get(live.get(), "liveness"), "example"), "entry"), "live_in"),
          "missing liveness analysis");
    const auto region_input = [] {
        auto alloc = instruction("alloc", "managed", list());
        put(alloc.get(), "region_eligible", boolean(true));
        auto scope = record(field("name", string("local")), field("entry", string("entry")),
                            field("blocks", list(string("entry"))));
        auto duplicate = clone(scope.get());
        put(duplicate.get(), "name", string("duplicate"));
        return record(field("data", function(list(
                          block("entry", list(std::move(alloc),
                                              instruction("load", "loaded", list(string("managed")))),
                                list(string("exit"))),
                          block("exit", list(instruction("ret", "", list(string("loaded")))))))),
                      field("scopes", record(field("example", list(std::move(scope), std::move(duplicate))))));
    };
    for (const auto *op : {"infer_regions", "assign_allocations", "insert_region_exit", "coalesce_regions"}) {
        auto value = run("langsys.memory.region", op, region_input());
        const auto *facts = get(get(value.get(), "region_plan"), "example");
        check(text(get(get(facts, "assignments"), "managed")) == "duplicate", "incorrect inner region assignment");
        if (op == std::string_view("insert_region_exit")) {
            const auto actions = items(get(facts, "release_actions"));
            check(actions.size() == 1 && text(get(actions.front(), "to")) == "exit", "missing region release edge");
        }
        if (op == std::string_view("coalesce_regions"))
            check(text(get(get(facts, "merged_regions"), "local")) == "duplicate", "identical scopes did not coalesce");
    }
}

void machine_hooks()
{
    const auto request = [] {
        const auto access = [](const char *op, const char *kind) {
            return record(field("opcode", string(op)),
                          field("memory", record(field("kind", string(kind)), field("width", integer(8)),
                                                 field("address", string("%p")), field("value", string("%ref")),
                                                 field("pointer", boolean(true)))));
        };
        auto call = record(field("opcode", string("call")), field("target", string("worker")),
                           field("safepoint_roots", list(string("%ref"))));
        auto machine = record(field("phase", string("pre_abi")),
                              field("memory_annotations_complete", boolean(true)),
                              field("instructions", list(access("store", "store"), access("load", "load"),
                                                        std::move(call))));
        auto gc = record(field("write_mode", string("post")), field("read_mode", string("observe")),
                         field("hooks", record(field("write", string("write_barrier")),
                                                field("read", string("read_barrier")),
                                                field("safepoint", string("safepoint_hook")))));
        auto sanitizer = record(field("hooks", record(field("bounds", string("bounds_hook")),
                                                     field("lifetime", string("lifetime_hook")),
                                                     field("race", string("race_hook")))));
        return record(field("machine_ir", std::move(machine)), field("gc_policy", std::move(gc)),
                      field("sanitizer_policy", std::move(sanitizer)));
    };
    auto stores = run("langsys.memory.gc_barrier", "identify_pointer_stores", request());
    check(items(get(stores.get(), "pointer_stores")).size() == 1, "pointer store discovery");
    for (const auto [op, target, position] : {
             std::tuple{"insert_write_barrier", "write_barrier", 1},
             {"insert_read_barrier", "read_barrier", 2},
             {"insert_safepoint", "safepoint_hook", 2}}) {
        auto barrier = run("langsys.memory.gc_barrier", op, request());
        const auto instructions = items(get(get(barrier.get(), "machine_ir"), "instructions"));
        check(count(get(barrier.get(), "inserted_hooks")) == 1 &&
              text(get(instructions.at(position), "opcode")) == "call" &&
              text(get(instructions.at(position), "target")) == target, "barrier call not inserted in order");
    }
    for (const auto [op, expected] : {
             std::pair{"instrument_bounds", 2}, {"instrument_lifetime", 2}, {"instrument_race", 2},
             {"emit_runtime_hooks", 6}}) {
        auto instrumented = run("langsys.memory.sanitizer", op, request());
        const auto instructions = items(get(get(instrumented.get(), "machine_ir"), "instructions"));
        check(count(get(instrumented.get(), "inserted_hooks")) == expected &&
              text(get(instructions.front(), "opcode")) == "call", "sanitizer checks must precede memory access");
    }
}

} // namespace

int main(int argc, char **argv)
{
    try {
#ifdef MLVM_TEST_WITH_ISL
        const bool with_isl = argc < 2 || std::string_view(argv[1]) != "--without-isl";
#else
        (void)argc;
        (void)argv;
        const bool with_isl = false;
#endif
        polyhedral(with_isl);
        cfg_and_optimization();
        ssa_transforms();
        sparse_constants();
        loop_and_outline_transforms();
        interchange(with_isl);
        memory_and_analysis();
        machine_hooks();
        integration_safety();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
