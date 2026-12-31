#include "pgo.h"

#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace {

using namespace mlvm::ilkern::detail;
using Record = const mlvm_k_value *;
using Label = std::string_view;
using Edge = std::pair<size_t, size_t>;
using Counts = std::map<Edge, long long>;
constexpr size_t no_block = std::numeric_limits<size_t>::max();

void require(bool valid, const char *message)
{
    if (!valid)
        throw std::invalid_argument(message);
}

bool is(Record value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

bool is_array(Record value)
{
    return is(value, MLVM_K_ARRAY) && (!value->as.array.len || value->as.array.items);
}

void validate_object(Record value, const char *message)
{
    require(is(value, MLVM_K_OBJECT), message);
    require(!value->as.object.len || (value->as.object.keys && value->as.object.values),
            "object is missing member storage");
    std::set<Label> keys;
    for (size_t i = 0; i < value->as.object.len; ++i) {
        require(value->as.object.keys[i] && value->as.object.values[i],
                "object contains a missing key or value");
        require(keys.emplace(value->as.object.keys[i]).second, "duplicate object key");
    }
}

Label read_text(Record value)
{
    require(!is(value, MLVM_K_STRING) || value->as.string, "string is missing its data");
    return text(value);
}

Label label(Record value)
{
    const auto name = read_text(value);
    require(!name.empty(), "expected a nonempty string label");
    return name;
}

std::vector<Label> labels(Record value)
{
    require(is_array(value), "expected an array of labels");
    require(value->as.array.len <= 2, "expected at most two successors");
    std::vector<Label> result;
    for (size_t i = 0; i < value->as.array.len; ++i)
        result.push_back(label(value->as.array.items[i]));
    return result;
}

void validate_terminator(Record block, const std::vector<Label> &targets)
{
    const auto term = get(block, "terminator");
    validate_object(term, "block requires an explicit terminator object");
    const auto op = read_text(get(term, "op"));
    if (op == "ret" || op == "return") {
        require(targets.empty(), "return cannot have successors");
    } else if (op == "jump") {
        require(targets.size() == 1 && targets[0] == read_text(get(term, "target")),
                "jump target must match its successor");
    } else if (op == "br") {
        require(targets.size() == 1 && targets == labels(get(term, "operands")),
                "br operands must name the single successor");
    } else if (op == "cond_br") {
        require(get(term, "condition") && targets.size() == 2 &&
                    targets[0] == read_text(get(term, "true_target")) &&
                    targets[1] == read_text(get(term, "false_target")),
                "cond_br must supply a condition and name its true and false successors in order");
    } else {
        throw std::invalid_argument("block requires a supported explicit terminator");
    }

    const auto body = get(block, "instructions");
    require(is_array(body), "block instructions must be an array");
    for (size_t i = 0; i < body->as.array.len; ++i) {
        const auto instruction = body->as.array.items[i];
        validate_object(instruction, "block instructions must be objects");
        auto opcode = read_text(get(instruction, "op"));
        if (opcode.empty())
            opcode = read_text(get(instruction, "opcode"));
        require(opcode != "ret" && opcode != "return" && opcode != "jump" &&
                    opcode != "br" && opcode != "cond_br" && opcode != "branch" &&
                    opcode != "switch" && opcode != "jnz" && opcode != "fallthrough",
                "control flow must be expressed in the block terminator");
    }
}

struct Block {
    Record record;
    Label name;
    std::vector<Label> successors;
};

struct Graph {
    Label function;
    Label entry;
    std::vector<Block> blocks;
    std::map<Label, size_t> index;
    size_t edge_count = 0;
};

Graph read_graph(Record function)
{
    validate_object(function, "function must be an object");
    Graph graph{label(get(function, "name")), label(get(function, "entry")), {}, {}};
    const auto blocks = get(function, "blocks");
    require(is_array(blocks) && blocks->as.array.len,
            "function must have a nonempty blocks array");
    for (size_t i = 0; i < blocks->as.array.len; ++i) {
        const auto block = blocks->as.array.items[i];
        validate_object(block, "function blocks must be objects");
        const auto name = label(get(block, "name"));
        require(graph.index.emplace(name, i).second, "duplicate block label");
        auto successors = labels(get(block, "successors"));
        validate_terminator(block, successors);
        require(successors.size() != 2 || successors[0] != successors[1],
                "duplicate successor label");
        graph.edge_count += successors.size();
        graph.blocks.push_back({block, name, std::move(successors)});
    }
    require(graph.blocks.front().name == graph.entry, "entry must be the first block");
    for (const auto &block : graph.blocks)
        for (auto target : block.successors)
            require(graph.index.contains(target), "unknown successor label");
    return graph;
}

struct ProfileCounts {
    Counts edges;
    long long total = 0;
};

ProfileCounts import_profile(const Graph &graph, Record profile)
{
    validate_object(profile, "profile must be an object");
    const auto version = get(profile, "version");
    require(is(version, MLVM_K_INTEGER) && version->as.integer == 1,
            "expected integer profile version 1");
    require(profile->as.object.len == 5 && read_text(get(profile, "function")) == graph.function &&
                read_text(get(profile, "entry")) == graph.entry,
            "profile must identify the same function and entry");

    const auto successors = get(profile, "successors");
    validate_object(successors, "profile successors must be an object");
    require(successors->as.object.len == graph.blocks.size(),
            "profile must declare all CFG blocks");
    for (size_t i = 0; i < successors->as.object.len; ++i) {
        const auto block = graph.index.find(successors->as.object.keys[i]);
        require(block != graph.index.end() &&
                    labels(successors->as.object.values[i]) == graph.blocks[block->second].successors,
                "profile successors differ from function CFG");
    }

    const auto edges = get(profile, "edges");
    require(is_array(edges) && edges->as.array.len <= graph.edge_count,
            "profile must have an edges array with at most one count per CFG edge");
    ProfileCounts counts;
    for (size_t i = 0; i < edges->as.array.len; ++i) {
        const auto edge = edges->as.array.items[i];
        validate_object(edge, "profile edge must be an object");
        require(edge->as.object.len == 3,
                "profile edge must contain from, to, and count");
        const auto from = graph.index.find(label(get(edge, "from")));
        const auto to = graph.index.find(label(get(edge, "to")));
        require(from != graph.index.end() && to != graph.index.end(), "unknown profile edge label");
        const auto &targets = graph.blocks[from->second].successors;
        require(std::find(targets.begin(), targets.end(), to->first) != targets.end(),
                "profile edge is absent from CFG");
        const auto count = get(edge, "count");
        require(is(count, MLVM_K_INTEGER) && count->as.integer >= 0,
                "profile count must be a nonnegative integer");
        require(count->as.integer <= std::numeric_limits<long long>::max() - counts.total,
                 "sum of profile counts exceeds integer range");
        require(counts.edges.emplace(Edge{from->second, to->second}, count->as.integer).second,
                 "duplicate profile edge");
        counts.total += count->as.integer;
    }
    return counts;
}

Value export_profile(const Graph &graph, const Counts &counts)
{
    auto successors = object();
    auto edges = array();
    for (const auto &[name, index] : graph.index) {
        auto targets = array();
        const auto &ordered = graph.blocks[index].successors;
        for (auto target : ordered)
            push(targets.get(), string(target));
        put(successors.get(), name, std::move(targets));

        auto sorted = ordered;
        std::sort(sorted.begin(), sorted.end());
        for (auto target : sorted) {
            const auto count = counts.find({index, graph.index.at(target)});
            if (count == counts.end() || count->second == 0)
                continue;
            auto edge = object();
            put(edge.get(), "from", string(name));
            put(edge.get(), "to", string(target));
            put(edge.get(), "count", integer(count->second));
            push(edges.get(), std::move(edge));
        }
    }

    auto profile = object();
    put(profile.get(), "version", integer(1));
    put(profile.get(), "function", string(graph.function));
    put(profile.get(), "entry", string(graph.entry));
    put(profile.get(), "successors", std::move(successors));
    put(profile.get(), "edges", std::move(edges));
    return profile;
}

Value merge(const Graph &graph, Record profiles)
{
    require(is_array(profiles), "profiles must be an array of version 1 records");
    ProfileCounts merged;
    for (size_t i = 0; i < profiles->as.array.len; ++i) {
        try {
            const auto counts = import_profile(graph, profiles->as.array.items[i]);
            require(counts.total <= std::numeric_limits<long long>::max() - merged.total,
                    "sum of merged counts exceeds integer range");
            merged.total += counts.total;
            // All counts are nonnegative, so each edge sum is bounded by the checked total.
            for (const auto &[edge, count] : counts.edges)
                merged.edges[edge] += count;
        } catch (const std::invalid_argument &error) {
            throw std::invalid_argument("profiles[" + std::to_string(i) + "]: " + error.what());
        }
    }
    return export_profile(graph, merged.edges);
}

size_t chain_root(std::vector<size_t> &roots, size_t block)
{
    while (roots[block] != block) {
        roots[block] = roots[roots[block]];
        block = roots[block];
    }
    return block;
}

std::vector<size_t> chain_blocks(const Graph &graph, const Counts &counts)
{
    std::vector<std::pair<Edge, long long>> edges;
    for (const auto &[edge, count] : counts) {
        const auto [from, to] = edge;
        if (count > 0 && from != to && to != 0)
            edges.emplace_back(edge, count);
    }
    const auto names = [&](Edge edge) {
        return std::pair{graph.blocks[edge.first].name, graph.blocks[edge.second].name};
    };
    std::sort(edges.begin(), edges.end(), [&](const auto &lhs, const auto &rhs) {
        if (lhs.second != rhs.second)
            return lhs.second > rhs.second;
        return names(lhs.first) < names(rhs.first);
    });

    const auto size = graph.blocks.size();
    std::vector<size_t> next(size, no_block), previous(size, no_block), roots(size);
    std::iota(roots.begin(), roots.end(), size_t{0});
    for (const auto &edge : edges) {
        const auto [from, to] = edge.first;
        if (next[from] != no_block || previous[to] != no_block)
            continue;
        const auto left = chain_root(roots, from);
        const auto right = chain_root(roots, to);
        if (left == right)
            continue;
        roots[right] = left;
        next[from] = to;
        previous[to] = from;
    }

    std::vector<size_t> order;
    order.reserve(size);
    for (size_t head = 0; head < size; ++head)
        if (previous[head] == no_block)
            for (size_t block = head; block != no_block; block = next[block])
                order.push_back(block);
    return order;
}

long long adjacency_weight(const std::vector<size_t> &order, const Counts &counts)
{
    long long result = 0;
    for (size_t i = 1; i < order.size(); ++i)
        if (const auto edge = counts.find({order[i - 1], order[i]}); edge != counts.end())
            result += edge->second;
    return result;
}

Value place(Record function, const Graph &graph, const Counts &counts)
{
    std::vector<size_t> original(graph.blocks.size());
    std::iota(original.begin(), original.end(), size_t{0});
    const auto candidate = chain_blocks(graph, counts);
    const auto before = adjacency_weight(original, counts);
    const auto after = adjacency_weight(candidate, counts);
    const bool changed = after > before;
    const auto &order = changed ? candidate : original;
    auto blocks = array();
    for (auto block : order)
        push(blocks.get(), clone(graph.blocks[block].record));

    auto output = object();
    for (size_t i = 0; i < function->as.object.len; ++i) {
        const Label key = function->as.object.keys[i];
        put(output.get(), key, key == "blocks" ? std::move(blocks) : clone(function->as.object.values[i]));
    }

    auto result = object();
    put(result.get(), "function", std::move(output));
    put(result.get(), "changed", boolean(changed));
    put(result.get(), "adjacency_weight_before", integer(before));
    put(result.get(), "adjacency_weight_after", integer(changed ? after : before));
    return result;
}

Value envelope(const char *operation, Value value,
               const char *error_code = nullptr, const char *error = nullptr)
{
    auto result = object();
    put(result.get(), "status", string(error ? "error" : "ok"));
    put(result.get(), "operation", string(operation));
    put(result.get(), "value", std::move(value));
    auto diagnostics = array();
    if (error) {
        auto diagnostic = object();
        put(diagnostic.get(), "code", string(error_code));
        put(diagnostic.get(), "severity", string("error"));
        put(diagnostic.get(), "message", string(error));
        push(diagnostics.get(), std::move(diagnostic));
    }
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

template <typename Apply>
mlvm_k_value *run(const char *operation, Record function, Apply apply)
{
    try {
        const char *error_code = "invalid-cfg";
        try {
            const auto graph = read_graph(function);
            error_code = "invalid-profile";
            return envelope(operation, apply(graph)).release();
        } catch (const std::invalid_argument &error) {
            return envelope(operation, clone(nullptr), error_code, error.what()).release();
        }
    } catch (const std::exception &) {
        return nullptr;
    }
}

} // namespace

extern "C" mlvm_k_value *mlvm_pgo_place(const mlvm_k_value *function,
                                        const mlvm_k_value *profile)
{
    return run("pgo_place", function, [&](const Graph &graph) {
        return place(function, graph, import_profile(graph, profile).edges);
    });
}

extern "C" mlvm_k_value *mlvm_pgo_merge(const mlvm_k_value *function,
                                        const mlvm_k_value *profiles)
{
    return run("pgo_merge", function, [&](const Graph &graph) {
        return merge(graph, profiles);
    });
}
