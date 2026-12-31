#include "pgo_train.h"

#include "../ir/compiler_detail.hpp"

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace {

using namespace mlvm::ilkern::detail;
using Record = const mlvm_k_value *;

struct Edge {
    size_t target;
    long long count = 0;
};

struct Block {
    std::string_view name;
    std::vector<Edge> edges;
    bool returns_argument = false;
    long long return_literal = 0;
};

struct Graph {
    std::string_view name;
    std::vector<Block> blocks;
};

void require(bool valid, const char *message)
{
    if (!valid)
        throw std::invalid_argument(message);
}

bool is(Record value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

bool is_i64(Record value)
{
    return is(value, MLVM_K_INTEGER) && std::in_range<std::int64_t>(value->as.integer);
}

void read_terminator(Block &block, Record term, Record successors,
                     std::string_view argument,
                     const std::map<std::string_view, size_t> &index)
{
    require(is(successors, MLVM_K_ARRAY) && successors->as.array.len <= 2,
            "expected an array with at most two successors");
    for (size_t i = 0; i < successors->as.array.len; ++i) {
        const auto target = index.find(text(successors->as.array.items[i]));
        require(target != index.end(), "successor must name an existing block");
        block.edges.push_back({target->second});
    }

    const auto op = text(get(term, "op"));
    const auto target_name = [&](size_t i) { return text(successors->as.array.items[i]); };
    if (op == "ret" || op == "return") {
        require(block.edges.empty(), "return cannot have successors");
        const auto value = get(term, "value");
        block.returns_argument = text(value) == argument;
        require(block.returns_argument || is_i64(value), "return must yield an i64 literal or the argument");
        if (!block.returns_argument)
            block.return_literal = value->as.integer;
    } else if (op == "jump") {
        require(block.edges.size() == 1 && text(get(term, "target")) == target_name(0),
                "jump target must match its successor");
    } else if (op == "br") {
        const auto operands = get(term, "operands");
        require(block.edges.size() == 1 && is(operands, MLVM_K_ARRAY) && operands->as.array.len == 1 &&
                    text(operands->as.array.items[0]) == target_name(0),
                "br operands must name the single successor");
    } else if (op == "cond_br") {
        require(block.edges.size() == 2 && target_name(0) != target_name(1) &&
                    text(get(term, "true_target")) == target_name(0) &&
                    text(get(term, "false_target")) == target_name(1),
                "cond_br must name distinct true and false successors in order");
        require(text(get(term, "condition")) == argument, "cond_br must test the named argument");
    } else {
        throw std::invalid_argument("block requires a supported explicit terminator");
    }
}

Graph read_graph(Record function)
{
    const auto params = get(function, "params");
    require(is(params, MLVM_K_ARRAY) && params->as.array.len == 1, "expected exactly one parameter");
    const auto argument = text(params->as.array.items[0]);
    require(!argument.empty(), "expected a nonempty argument name");
    Graph graph{text(get(function, "name")), {}};
    require(!graph.name.empty(), "expected a nonempty function name");
    const auto blocks = get(function, "blocks");
    require(is(blocks, MLVM_K_ARRAY) && blocks->as.array.len != 0,
            "function must have a nonempty blocks array");

    std::map<std::string_view, size_t> index;
    graph.blocks.reserve(blocks->as.array.len);
    for (size_t i = 0; i < blocks->as.array.len; ++i) {
        const auto name = text(get(blocks->as.array.items[i], "name"));
        require(!name.empty() && index.emplace(name, i).second,
                "block names must be nonempty and unique");
        graph.blocks.push_back({name, {}});
    }
    require(text(get(function, "entry")) == graph.blocks.front().name, "entry must be the first block");
    for (size_t i = 0; i < graph.blocks.size(); ++i) {
        const auto record = blocks->as.array.items[i];
        const auto instructions = get(record, "instructions");
        require(is(instructions, MLVM_K_ARRAY) && instructions->as.array.len == 0,
                "training requires an empty instructions array in every block");
        read_terminator(graph.blocks[i], get(record, "terminator"), get(record, "successors"),
                        argument, index);
    }
    return graph;
}

std::optional<long long> execute(Graph &graph, long long input, long long remaining,
                                 long long &total)
{
    size_t current = 0;
    // The argument never changes. Revisiting a block repeats the same path
    // forever, so visiting more blocks than the CFG contains cannot help.
    for (size_t visits = 0; visits < graph.blocks.size() && remaining > 0;
         ++visits, --remaining) {
        auto &block = graph.blocks[current];
        if (block.edges.empty())
            return block.returns_argument ? input : block.return_literal;

        auto &edge = block.edges[block.edges.size() == 2 && input == 0 ? 1 : 0];
        // The v1 schema bounds the sum, which also bounds every edge count.
        if (total == std::numeric_limits<long long>::max())
            throw std::overflow_error("sum of profile counts exceeds integer range");
        ++total;
        ++edge.count;
        current = edge.target;
    }
    return std::nullopt;
}

Value make_profile(const Graph &graph)
{
    auto successors = object();
    auto edges = array();
    for (const auto &block : graph.blocks) {
        auto targets = array();
        for (const auto &edge : block.edges) {
            const auto target = graph.blocks[edge.target].name;
            push(targets.get(), string(target));
            if (edge.count == 0)
                continue;
            auto record = object();
            put(record.get(), "from", string(block.name));
            put(record.get(), "to", string(target));
            put(record.get(), "count", integer(edge.count));
            push(edges.get(), std::move(record));
        }
        put(successors.get(), block.name, std::move(targets));
    }
    auto profile = object();
    put(profile.get(), "version", integer(1));
    put(profile.get(), "function", string(graph.name));
    put(profile.get(), "entry", string(graph.blocks.front().name));
    put(profile.get(), "successors", std::move(successors));
    put(profile.get(), "edges", std::move(edges));
    return profile;
}

Value envelope(Value value, const char *code = nullptr, std::string_view message = {})
{
    auto result = object();
    put(result.get(), "status", string(code ? "error" : "ok"));
    put(result.get(), "operation", string("pgo_train"));
    put(result.get(), "value", std::move(value));
    auto diagnostics = array();
    if (code) {
        auto diagnostic = object();
        put(diagnostic.get(), "code", string(code));
        put(diagnostic.get(), "severity", string("error"));
        put(diagnostic.get(), "message", string(message));
        push(diagnostics.get(), std::move(diagnostic));
    }
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

} // namespace

extern "C" mlvm_k_value *mlvm_pgo_train(const mlvm_k_value *function,
                                       const mlvm_k_value *inputs, long long max_steps)
{
    try {
        const char *invalid_code = "invalid-cfg";
        try {
            auto graph = read_graph(function);
            invalid_code = "invalid-budget";
            require(max_steps >= 0, "max_steps must be nonnegative");
            invalid_code = "invalid-inputs";
            require(is(inputs, MLVM_K_ARRAY), "inputs must be an array of signed i64 integers");
            for (size_t i = 0; i < inputs->as.array.len; ++i)
                require(is_i64(inputs->as.array.items[i]), "each input must be a signed i64 integer");

            auto returns = array();
            long long total = 0;
            for (size_t i = 0; i < inputs->as.array.len; ++i) {
                const auto returned = execute(graph, inputs->as.array.items[i]->as.integer, max_steps, total);
                if (!returned)
                    return envelope(clone(nullptr), "budget-exceeded",
                                    "input at index " + std::to_string(i) +
                                        " cannot reach a return within max_steps").release();
                push(returns.get(), integer(*returned));
            }

            auto value = object();
            put(value.get(), "profile", make_profile(graph));
            put(value.get(), "returns", std::move(returns));
            return envelope(std::move(value)).release();
        } catch (const std::invalid_argument &error) {
            return envelope(clone(nullptr), invalid_code, error.what()).release();
        } catch (const std::overflow_error &error) {
            return envelope(clone(nullptr), "count-overflow", error.what()).release();
        }
    } catch (const std::exception &) {
        return nullptr;
    }
}
