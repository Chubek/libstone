#include "MLVM/ir/compiler_detail.hpp"
#include "MLVM/optimization/pgo_pipeline.h"
#include "MLVM/optimization/pgo_train.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace mlvm::ilkern::detail;
using Record = const mlvm_k_value *;

constexpr std::int64_t zero_result = -17;

void require(bool condition, const char *description)
{
    if (!condition)
        throw std::runtime_error(description);
}

Record result_value(Record result, std::string_view operation)
{
    if (text(get(result, "status")) != "ok") {
        std::string message(operation);
        const auto stage = text(get(result, "stage"));
        if (!stage.empty())
            message += " failed at " + std::string(stage);
        for (auto diagnostic : items(get(result, "diagnostics")))
            message += ": " + std::string(text(get(diagnostic, "message")));
        throw std::runtime_error(message);
    }
    return get(result, "value");
}

Value block(const char *name, std::initializer_list<const char *> successors, Value terminator)
{
    auto result = object();
    put(result.get(), "name", string(name));
    put(result.get(), "instructions", array());
    auto targets = array();
    for (auto target : successors)
        push(targets.get(), string(target));
    put(result.get(), "successors", std::move(targets));
    put(result.get(), "terminator", std::move(terminator));
    return result;
}

Value branch(const char *name, const char *nonzero, const char *zero)
{
    auto term = object();
    put(term.get(), "op", string("cond_br"));
    put(term.get(), "condition", string("input"));
    put(term.get(), "true_target", string(nonzero));
    put(term.get(), "false_target", string(zero));
    return block(name, {nonzero, zero}, std::move(term));
}

Value returning(const char *name, Value value)
{
    auto term = object();
    put(term.get(), "op", string("ret"));
    put(term.get(), "value", std::move(value));
    return block(name, {}, std::move(term));
}

Value fixture()
{
    auto function = object();
    put(function.get(), "name", string("biased_return"));
    put(function.get(), "entry", string("entry"));
    auto params = array();
    push(params.get(), string("input"));
    put(function.get(), "params", std::move(params));

    auto blocks = array();
    // Both paths reach the second branch. It starts with the less frequent
    // zero return as its fallthrough; the zero path reaches it via a jump.
    push(blocks.get(), branch("entry", "return_test", "zero_path"));
    push(blocks.get(), returning("nonzero_return", string("input")));
    push(blocks.get(), branch("return_test", "nonzero_return", "zero_return"));
    push(blocks.get(), returning("zero_return", integer(zero_result)));
    auto jump = object();
    put(jump.get(), "op", string("jump"));
    put(jump.get(), "target", string("return_test"));
    push(blocks.get(), block("zero_path", {"return_test"}, std::move(jump)));
    put(function.get(), "blocks", std::move(blocks));
    return function;
}

bool is_integer(Record value, long long expected)
{
    return value && value->kind == MLVM_K_INTEGER && value->as.integer == expected;
}

void train_shard(Record function, std::initializer_list<std::int64_t> samples,
                 mlvm_k_value *profiles, std::ostream &oracle)
{
    auto inputs = array();
    for (auto input : samples)
        push(inputs.get(), integer(input));
    const auto run = owned(mlvm_pgo_train(function, inputs.get(), 8));
    const auto trained = result_value(run.get(), "train");
    const auto returns = items(get(trained, "returns"));
    require(returns.size() == samples.size(), "wrong training result count");
    std::size_t i = 0;
    for (auto input : samples) {
        const auto observed = returns[i++];
        require(is_integer(observed, input == 0 ? zero_result : input),
                "training returned an incorrect fixture result");
        oracle << input << ' ' << observed->as.integer << '\n';
    }
    push(profiles, clone(get(trained, "profile")));
}

void check_merged_profile(Record profile)
{
    struct Edge { std::string_view from, to; long long count; };
    const std::array expected{
        Edge{"entry", "return_test", 7}, Edge{"entry", "zero_path", 2},
        Edge{"return_test", "nonzero_return", 7}, Edge{"return_test", "zero_return", 2},
        Edge{"zero_path", "return_test", 2},
    };
    const auto edges = items(get(profile, "edges"));
    require(edges.size() == expected.size(), "wrong number of merged nonzero edges");
    for (std::size_t i = 0; i < edges.size(); ++i) {
        require(text(get(edges[i], "from")) == expected[i].from &&
                text(get(edges[i], "to")) == expected[i].to &&
                is_integer(get(edges[i], "count"), expected[i].count), "wrong merged edge");
    }
}

void check_layout(Record placement, bool changed, long long before, long long after,
                  std::initializer_list<std::string_view> expected)
{
    const auto flag = get(placement, "changed");
    require(flag && flag->kind == MLVM_K_BOOL && flag->as.boolean == changed,
            "unexpected placement change");
    require(is_integer(get(placement, "adjacency_weight_before"), before) &&
            is_integer(get(placement, "adjacency_weight_after"), after),
            "wrong profile-weighted adjacency");
    const auto blocks = items(get(get(placement, "function"), "blocks"));
    require(blocks.size() == expected.size(), "wrong number of placed blocks");
    auto name = expected.begin();
    for (auto item : blocks)
        require(text(get(item, "name")) == *name++, "unexpected physical block order");
}

void check_native(Record native, long long jumps, long long fallthroughs)
{
    require(is_integer(get(native, "conditional_branches"), 2) &&
            is_integer(get(native, "unconditional_jumps"), jumps) &&
            is_integer(get(native, "fallthroughs"), fallthroughs),
            "unexpected native branch and fallthrough counts");
}

void write_artifact(const std::filesystem::path &directory, const std::string &name,
                    Record compiled)
{
    const auto native = get(compiled, "native");
    const auto artifact = get(compiled, "object");
    require(text(get(artifact, "provider")) == "sandstone", "expected a Sandstone object");
    const auto bytes = items(get(artifact, "bytes"));
    require(!bytes.empty(), "missing object bytes");
    std::ofstream output(directory / (name + ".o"), std::ios::binary);
    for (auto byte : bytes) {
        require(byte && byte->kind == MLVM_K_INTEGER && byte->as.integer >= 0 &&
                byte->as.integer <= 255, "invalid object byte");
        const auto value = static_cast<unsigned char>(byte->as.integer);
        output.write(reinterpret_cast<const char *>(&value), 1);
    }
    output.close();
    require(output.good(), "cannot write ELF object");

    std::ofstream assembly(directory / (name + ".asm"));
    assembly << text(get(native, "assembly"));
    assembly.close();
    require(assembly.good(), "cannot write assembly");
}

void generate(const std::filesystem::path &directory)
{
    const auto function = fixture();
    auto profiles = array();
    std::ofstream oracle(directory / "training.tsv");
    train_shard(function.get(), {0, 1, -1, INT64_MIN, 941}, profiles.get(), oracle);
    train_shard(function.get(), {-9, 0, INT64_MAX, INT64_C(0x100000000)}, profiles.get(), oracle);
    oracle.close();
    require(oracle.good(), "cannot write training results");

    const auto merged = owned(mlvm_pgo_merge(function.get(), profiles.get()));
    const auto profile = result_value(merged.get(), "merge");
    check_merged_profile(profile);

    // An empty edge array gives all edges zero weight and preserves the
    // original physical order while using the same native compilation path.
    const auto empty_profiles = array();
    const auto untrained = owned(mlvm_pgo_merge(function.get(), empty_profiles.get()));
    const auto baseline = owned(mlvm_pgo_compile_amd64(
        function.get(), result_value(untrained.get(), "empty merge")));
    const auto optimized = owned(mlvm_pgo_compile_amd64(function.get(), profile));
    const auto before = result_value(baseline.get(), "compile baseline");
    const auto after = result_value(optimized.get(), "compile optimized");
    check_layout(get(before, "placement"), false, 0, 0,
                 {"entry", "nonzero_return", "return_test", "zero_return", "zero_path"});
    check_layout(get(after, "placement"), true, 2, 14,
                 {"entry", "return_test", "nonzero_return", "zero_return", "zero_path"});
    check_native(get(before, "native"), 2, 1);
    check_native(get(after, "native"), 1, 2);
    write_artifact(directory, "baseline", before);
    write_artifact(directory, "optimized", after);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::cerr << "usage: mlvm_pgo_amd64 OUTPUT_DIRECTORY\n";
        return 2;
    }
    try {
        generate(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "PGO fixture: " << error.what() << '\n';
        return 1;
    }
}
