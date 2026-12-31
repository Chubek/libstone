#include "../ir/compiler_detail.hpp"

#include "../analyzer/dataflow.h"
#include "../ir/langsys_cfg.hpp"
#include "../ir/parallel_copy.hpp"
#include "../memory/catalog_operations.hpp"
#include "../memory/instrumentation.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

#ifdef MLVM_HAVE_ISL
#include <isl/version.h>
#endif

namespace mlvm::ilkern::detail {
namespace {

using Json = const mlvm_k_value *;
using Names = std::set<std::string>;

const mlvm_k_value *either(Json value, std::string_view key, std::string_view alternate)
{
    if (auto first = get(value, key))
        return first;
    return get(value, alternate);
}

bool truth(Json value)
{
    if (!value)
        return false;
    switch (value->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_BOOL: return value->as.boolean;
    case MLVM_K_INTEGER: return value->as.integer != 0;
    case MLVM_K_NUMBER: return value->as.number != 0;
    case MLVM_K_STRING: return *value->as.string != '\0';
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    }
    return false;
}

std::string repr(Json value, bool quote = false)
{
    if (!value)
        return "None";
    switch (value->kind) {
    case MLVM_K_NULL: return "None";
    case MLVM_K_BOOL: return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        char buffer[64];
        auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value->as.number);
        if (error != std::errc{})
            throw std::invalid_argument("invalid numeric value");
        std::string result(buffer, end);
        if (result.find_first_of(".eE") == std::string::npos && std::isfinite(value->as.number))
            result += ".0";
        return result;
    }
    case MLVM_K_STRING: {
        std::string_view value_text(value->as.string);
        if (!quote)
            return std::string(value_text);
        const char delimiter = value_text.find('\'') != value_text.npos &&
                               value_text.find('"') == value_text.npos ? '"' : '\'';
        std::string result(1, delimiter);
        for (char ch : value_text) {
            if (ch == '\n') result += "\\n";
            else if (ch == '\r') result += "\\r";
            else if (ch == '\t') result += "\\t";
            else {
                if (ch == delimiter || ch == '\\')
                    result += '\\';
                result += ch;
            }
        }
        result += delimiter;
        return result;
    }
    case MLVM_K_ARRAY: {
        std::string result = "[";
        for (size_t i = 0; i < value->as.array.len; ++i) {
            if (i) result += ", ";
            result += repr(value->as.array.items[i], true);
        }
        return result + "]";
    }
    case MLVM_K_OBJECT: {
        std::string result = "{";
        for (size_t i = 0; i < value->as.object.len; ++i) {
            if (i) result += ", ";
            result += repr(string(value->as.object.keys[i]).get(), true);
            result += ": ";
            result += repr(value->as.object.values[i], true);
        }
        return result + "}";
    }
    }
    return {};
}

std::string name_of(Json value, std::string_view fallback = {})
{
    return value ? repr(value) : std::string(fallback);
}

std::string function_name(Json function) { return name_of(get(function, "name"), "anonymous"); }
std::string block_name(Json block) { return name_of(get(block, "name"), "entry"); }
std::string opcode(Json instruction) { return name_of(either(instruction, "op", "opcode"), "nop"); }

std::string result_name(Json instruction)
{
    const auto *result = get(instruction, "result");
    return truth(result) ? repr(result) : std::string{};
}

std::vector<std::string> names(Json values)
{
    std::vector<std::string> result;
    for (auto value : items(values))
        result.push_back(repr(value));
    return result;
}

std::vector<std::string> operands(Json instruction)
{
    return names(either(instruction, "operands", "args"));
}

template<class Range>
Value strings(const Range &values)
{
    auto result = array();
    for (const auto &value : values)
        push(result.get(), string(value));
    return result;
}

Value strings(std::initializer_list<std::string_view> values)
{
    return strings<std::initializer_list<std::string_view>>(values);
}

Value field(std::string_view key, Value value)
{
    auto result = object();
    put(result.get(), key, std::move(value));
    return result;
}

Value unavailable_dependency(std::string_view operation)
{
    auto result = field("status", string("error"));
    put(result.get(), "operation", string(operation));
    put(result.get(), "value", clone(nullptr));
    auto diagnostics = array();
    auto diagnostic = field("code", string("unavailable-dependency"));
    put(diagnostic.get(), "severity", string("error"));
    put(diagnostic.get(), "message", string("No dependency executor is connected to this analysis."));
    push(diagnostics.get(), std::move(diagnostic));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value normalized_block(Json block)
{
    auto result = object();
    if (block && block->kind == MLVM_K_OBJECT)
        result = clone(block);
    else if (block && block->kind != MLVM_K_NULL)
        put(result.get(), "data", clone(block));
    if (!get(result.get(), "name"))
        put(result.get(), "name", string("entry"));
    for (auto key : {"instructions", "predecessors", "successors"})
        if (!get(result.get(), key))
            put(result.get(), key, array());
    return result;
}

struct Block {
    Json record = nullptr;
    Names predecessors;
    Names successors;
};

struct Graph {
    std::string entry;
    std::vector<std::string> order;
    std::map<std::string, Block> blocks;

    Block &add(const std::string &name)
    {
        auto [it, inserted] = blocks.try_emplace(name);
        if (inserted)
            order.push_back(name);
        return it->second;
    }
};

Graph make_graph(Json function, bool include_undeclared = false)
{
    Graph graph;
    graph.entry = name_of(get(function, "entry"), "entry");
    auto records = items(get(function, "blocks"));
    for (auto block : records)
        graph.add(block_name(block)).record = block;
    for (auto block : records) {
        auto label = block_name(block);
        if (!include_undeclared && graph.blocks.at(label).record != block)
            continue;
        for (const auto &target : names(get(block, "successors"))) {
            if (include_undeclared || graph.blocks.contains(target)) {
                graph.add(target).predecessors.insert(label);
                graph.blocks.at(label).successors.insert(target);
            }
        }
    }
    if (!include_undeclared && !graph.order.empty() && !graph.blocks.contains(graph.entry))
        graph.entry = graph.order.front();
    return graph;
}

std::vector<std::string> reverse_postorder(const Graph &graph)
{
    std::vector<std::string> order;
    if (!graph.blocks.contains(graph.entry))
        return order;
    struct Frame {
        std::string label;
        Names::const_iterator next;
    };
    std::vector<Frame> stack{{graph.entry, graph.blocks.at(graph.entry).successors.begin()}};
    Names seen{graph.entry};
    while (!stack.empty()) {
        auto &frame = stack.back();
        if (frame.next == graph.blocks.at(frame.label).successors.end()) {
            order.push_back(frame.label);
            stack.pop_back();
        } else {
            auto next = *frame.next++;
            if (seen.insert(next).second)
                stack.push_back({next, graph.blocks.at(next).successors.begin()});
        }
    }
    std::reverse(order.begin(), order.end());
    return order;
}

using Dominators = std::map<std::string, std::string>;

Dominators dominators(const Graph &graph)
{
    auto order = reverse_postorder(graph);
    if (order.empty())
        return {};
    std::map<std::string, size_t> indices;
    for (size_t i = 0; i < order.size(); ++i)
        indices.emplace(order[i], i);
    Dominators parents{{graph.entry, graph.entry}};
    bool changed;
    do {
        changed = false;
        for (size_t i = 1; i < order.size(); ++i) {
            const auto &label = order[i];
            std::optional<std::string> parent;
            for (const auto &predecessor : graph.blocks.at(label).predecessors) {
                if (!parents.contains(predecessor))
                    continue;
                if (!parent) {
                    parent = predecessor;
                    continue;
                }
                auto other = predecessor;
                while (*parent != other) {
                    if (indices.at(*parent) > indices.at(other))
                        *parent = parents.at(*parent);
                    else
                        other = parents.at(other);
                }
            }
            if (parent) {
                auto previous = parents.find(label);
                if (previous == parents.end() || previous->second != *parent) {
                    parents.insert_or_assign(label, *parent);
                    changed = true;
                }
            }
        }
    } while (changed);
    parents.erase(graph.entry);
    return parents;
}

bool dominates(const Dominators &parents, const std::string &left, std::string right)
{
    while (left != right) {
        auto parent = parents.find(right);
        if (parent == parents.end())
            return false;
        right = parent->second;
    }
    return true;
}

std::map<std::string, Names> dominance_frontiers(const Graph &graph, const Dominators &parents,
                                               const Names &reachable)
{
    std::map<std::string, Names> frontiers;
    for (const auto &[label, block] : graph.blocks) {
        if (!reachable.contains(label))
            continue;
        const auto stop = parents.find(label);
        for (auto predecessor : block.predecessors) {
            if (!reachable.contains(predecessor))
                continue;
            while (stop == parents.end() || predecessor != stop->second) {
                frontiers[predecessor].insert(label);
                const auto parent = parents.find(predecessor);
                if (parent == parents.end())
                    break;
                predecessor = parent->second;
            }
        }
    }
    return frontiers;
}

Value synthetic_block(const std::string &label, const std::string &target, std::string_view kind)
{
    auto result = field("name", string(label));
    put(result.get(), "instructions", array());
    put(result.get(), "successors", strings({target}));
    put(result.get(), "synthetic", string(kind));
    return result;
}

Value split_critical_edges(Json input)
{
    auto output = module(input), functions = array(), edges = array();
    long long count = 0;
    for (auto function : items(get(input, "functions"))) {
        auto name = function_name(function);
        auto new_function = function && function->kind == MLVM_K_OBJECT ? clone(function) : object();
        auto blocks = array();
        auto records = items(get(function, "blocks"));
        std::map<std::string, size_t> predecessor_counts;
        for (auto block : records)
            for (const auto &target : names(get(block, "successors")))
                ++predecessor_counts[target];
        for (auto block : records) {
            auto label = block_name(block);
            auto targets = names(get(block, "successors"));
            if (targets.size() > 1)
                for (auto &target : targets) {
                    if (predecessor_counts.at(target) < 2)
                        continue;
                    auto edge = field("function", string(name));
                    put(edge.get(), "from", string(label));
                    put(edge.get(), "to", string(target));
                    push(edges.get(), std::move(edge));
                    ++count;
                    auto middle = "crit_" + label + "_" + target;
                    push(blocks.get(), synthetic_block(middle, target, "critical_edge_split"));
                    target = std::move(middle);
                }
            auto replacement = normalized_block(block);
            put(replacement.get(), "successors", strings(targets));
            push(blocks.get(), std::move(replacement));
        }
        put(new_function.get(), "blocks", std::move(blocks));
        push(functions.get(), std::move(new_function));
    }
    put(output.get(), "functions", std::move(functions));
    auto result = field("module", std::move(output));
    put(result.get(), "critical_edges", std::move(edges));
    put(result.get(), "split_count", integer(count));
    put(result.get(), "langsys", unavailable_dependency("validate_input"));
    return result;
}

Value dominance(std::string_view operation, Json input, Json payload)
{
    if (operation == "split_critical_edges")
        return split_critical_edges(input);
    const bool query = operation == "check_dominance";
    if (!query && operation != "compute_dominators" && operation != "compute_frontiers")
        return {};
    auto left = name_of(either(payload, "a", "ancestor"));
    auto right = name_of(either(payload, "b", "descendant"));
    auto filter = name_of(get(payload, "function"));
    if (query && (left.empty() || right.empty()))
        throw std::invalid_argument("check_dominance requires 'a' and 'b' block labels");

    auto report = object();
    for (auto function : items(get(input, "functions"))) {
        auto name = function_name(function);
        if (query && !filter.empty() && filter != name)
            continue;
        auto graph = make_graph(function, true);
        auto parents = dominators(graph);
        const auto reachable_order = reverse_postorder(graph);
        const Names reachable(reachable_order.begin(), reachable_order.end());
        if (query) {
            put(report.get(), name, boolean(reachable.contains(left) && reachable.contains(right) &&
                                            dominates(parents, left, right)));
        } else if (operation == "compute_dominators") {
            auto idom = object(), children = object();
            std::map<std::string, Names> child_sets;
            for (const auto &[node, parent] : parents) {
                put(idom.get(), node, string(parent));
                child_sets[parent].insert(node);
            }
            for (const auto &[parent, children_of_parent] : child_sets)
                put(children.get(), parent, strings(children_of_parent));
            auto result = field("entry", string(graph.entry));
            put(result.get(), "idom", std::move(idom));
            put(result.get(), "children", std::move(children));
            put(report.get(), name, std::move(result));
        } else {
            const auto frontiers = dominance_frontiers(graph, parents, reachable);
            auto result = object();
            for (const auto &[label, frontier] : frontiers)
                put(result.get(), label, strings(frontier));
            put(report.get(), name, std::move(result));
        }
    }
    if (query) {
        auto result = field("a", string(left));
        put(result.get(), "b", string(right));
        put(result.get(), "dominates", std::move(report));
        return result;
    }
    if (operation == "compute_frontiers")
        return field("frontiers", std::move(report));
    auto result = field("dominators", std::move(report));
    put(result.get(), "langsys", unavailable_dependency(operation));
    return result;
}

struct Loop {
    std::string header;
    std::string latch;
    Names body;
};

std::vector<Loop> natural_loops(const Graph &graph, const Dominators &parents)
{
    std::vector<Loop> loops;
    for (const auto &label : graph.order)
        for (const auto &target : graph.blocks.at(label).successors) {
            if ((label != graph.entry && !parents.contains(label)) || !dominates(parents, target, label))
                continue;
            Loop loop{target, label, {target, label}};
            std::vector<std::string> pending;
            if (label != target)
                pending.push_back(label);
            while (!pending.empty()) {
                auto current = std::move(pending.back());
                pending.pop_back();
                for (const auto &pred : graph.blocks.at(current).predecessors)
                    if (dominates(parents, target, pred) && loop.body.insert(pred).second)
                        pending.push_back(pred);
            }
            loops.push_back(std::move(loop));
        }
    return loops;
}

Value loop_json(const std::vector<Loop> &loops)
{
    auto result = array();
    for (const auto &loop : loops) {
        auto record = field("header", string(loop.header));
        put(record.get(), "latch", string(loop.latch));
        put(record.get(), "back_edge", strings({loop.latch, loop.header}));
        put(record.get(), "body", strings(loop.body));
        push(result.get(), std::move(record));
    }
    return result;
}

Value simplify_loops(Json input)
{
    auto output = module(input), functions = array(), notes = array();
    for (auto function : items(get(input, "functions"))) {
        auto graph = make_graph(function, true);
        auto loops = natural_loops(graph, dominators(graph));
        auto new_function = function && function->kind == MLVM_K_OBJECT ? clone(function) : object();
        std::vector<Value> blocks;
        for (auto block : items(get(function, "blocks")))
            blocks.push_back(block && block->kind == MLVM_K_OBJECT ? clone(block) : object());
        std::map<std::string, Names> bodies;
        std::vector<std::string> headers;
        for (const auto &loop : loops) {
            auto [entry, first] = bodies.try_emplace(loop.header);
            if (first)
                headers.push_back(loop.header);
            entry->second.insert(loop.body.begin(), loop.body.end());
        }
        Names used_labels(graph.order.begin(), graph.order.end());
        for (const auto &header : headers) {
            const auto &body = bodies.at(header);
            const auto &preds = graph.blocks.at(header).predecessors;
            auto outside = std::ranges::count_if(preds, [&](const auto &pred) { return !body.contains(pred); });
            if (outside == 1)
                continue;
            auto base = "preheader_" + header;
            auto preheader = base;
            for (size_t suffix = 1; !used_labels.insert(preheader).second; ++suffix)
                preheader = base + "_" + std::to_string(suffix);
            for (auto &block : blocks) {
                if (body.contains(block_name(block.get())))
                    continue;
                auto targets = items(get(block.get(), "successors"));
                if (std::ranges::none_of(targets, [&](Json target) { return name_of(target) == header; }))
                    continue;
                auto successors = array();
                for (auto target : targets)
                    push(successors.get(), name_of(target) == header ? string(preheader) : clone(target));
                put(block.get(), "successors", std::move(successors));
            }
            if (graph.entry == header)
                put(new_function.get(), "entry", string(preheader));
            blocks.push_back(synthetic_block(preheader, header, "loop_simplify_preheader"));
            auto note = field("function", string(function_name(function)));
            put(note.get(), "header", string(header));
            put(note.get(), "preheader_created", string(preheader));
            push(notes.get(), std::move(note));
        }
        auto block_array = array();
        for (auto &block : blocks)
            push(block_array.get(), std::move(block));
        put(new_function.get(), "blocks", std::move(block_array));
        push(functions.get(), std::move(new_function));
    }
    put(output.get(), "functions", std::move(functions));
    auto result = field("module", std::move(output));
    put(result.get(), "preheaders", std::move(notes));
    put(result.get(), "simplified", boolean(true));
    put(result.get(), "langsys", unavailable_dependency("validate_input"));
    return result;
}

Value loop_nest(std::string_view operation, Json input)
{
    if (operation == "simplify_loop_form")
        return simplify_loops(input);
    if (operation != "discover_loops" && operation != "compute_loop_depth" && operation != "build_loop_forest")
        return {};
    auto report = object();
    for (auto function : items(get(input, "functions"))) {
        auto graph = make_graph(function, true);
        auto parents = dominators(graph);
        auto loops = natural_loops(graph, parents);
        auto name = function_name(function);
        if (operation == "discover_loops") {
            put(report.get(), name, loop_json(loops));
        } else if (operation == "compute_loop_depth") {
            auto depths = object();
            std::map<std::string, Names> bodies;
            for (const auto &loop : loops)
                bodies[loop.header].insert(loop.body.begin(), loop.body.end());
            for (auto block : items(get(function, "blocks"))) {
                auto label = block_name(block);
                auto depth = std::ranges::count_if(bodies, [&](const auto &loop) { return loop.second.contains(label); });
                put(depths.get(), label, integer(depth));
            }
            put(report.get(), name, std::move(depths));
        } else {
            std::map<std::string, Names> bodies;
            std::map<std::string, Names> children;
            Names roots;
            for (const auto &loop : loops)
                bodies[loop.header].insert(loop.body.begin(), loop.body.end());
            for (const auto &[header, body] : bodies) {
                children[header];
                std::optional<std::string> parent;
                for (const auto &[other, outer_body] : bodies)
                    if (header != other && std::ranges::includes(outer_body, body) &&
                        dominates(parents, other, header) &&
                        (!parent || dominates(parents, *parent, other)))
                        parent = other;
                if (parent)
                    children[*parent].insert(header);
                else
                    roots.insert(header);
            }
            auto tree = field("roots", strings(roots));
            auto child_json = object();
            for (const auto &[header, labels] : children)
                put(child_json.get(), header, strings(labels));
            put(tree.get(), "children", std::move(child_json));
            put(tree.get(), "loops", loop_json(loops));
            put(report.get(), name, std::move(tree));
        }
    }
    if (operation == "compute_loop_depth")
        return field("loop_depth", std::move(report));
    if (operation == "build_loop_forest")
        return field("loop_forest", std::move(report));
    long long total = 0;
    for (size_t i = 0; i < report->as.object.len; ++i)
        total += report->as.object.values[i]->as.array.len;
    auto result = field("loops", std::move(report));
    put(result.get(), "total", integer(total));
    put(result.get(), "langsys", unavailable_dependency(operation));
    return result;
}

Value sea_of_nodes(std::string_view operation, Json input)
{
    if (operation != "build_sea" && operation != "export_dag" && operation != "schedule_nodes")
        return {};
    auto nodes = array(), edges = array();
    std::map<std::string, std::string> definitions;
    std::map<std::string, Names> dependencies, consumers;
    std::optional<std::string> last_control, last_memory;
    auto add_edge = [&](const std::string &from, const std::string &to, std::string_view kind,
                        const std::string *operand = nullptr) {
        if (operation == "schedule_nodes" && kind != "control") {
            dependencies[to].insert(from);
            consumers[from].insert(to);
        }
        if (operation == "build_sea" || (operation == "export_dag" && kind == "value")) {
            auto edge = field("from", string(from));
            put(edge.get(), "to", string(to));
            put(edge.get(), "kind", string(kind));
            if (operand)
                put(edge.get(), "value", string(*operand));
            push(edges.get(), std::move(edge));
        }
    };
    long long count = 0;
    for (auto function : items(get(input, "functions"))) {
        auto name = function_name(function);
        for (auto block : items(get(function, "blocks"))) {
            auto label = name_of(either(block, "name", "label"), "entry");
            auto control = "ctrl." + name + "." + label;
            ++count;
            if (operation == "build_sea") {
                auto node = field("id", string(control));
                put(node.get(), "kind", string("control"));
                put(node.get(), "op", string("block"));
                put(node.get(), "function", string(name));
                put(node.get(), "block", string(label));
                push(nodes.get(), std::move(node));
            }
            if (operation == "schedule_nodes")
                dependencies.try_emplace(control);
            if (last_control)
                add_edge(*last_control, control, "control");
            last_control = control;
            long long ordinal = 0;
            for (auto instruction : items(get(block, "instructions"))) {
                auto explicit_id = either(instruction, "id", "result");
                auto id = truth(explicit_id) ? repr(explicit_id) : name + "." + label + "." + std::to_string(ordinal);
                auto op = opcode(instruction);
                ++count;
                if (operation == "schedule_nodes") {
                    dependencies.try_emplace(id);
                } else {
                    auto node = field("id", string(id));
                    put(node.get(), "block", string(label));
                    if (operation == "export_dag") {
                        put(node.get(), "opcode", string(op));
                    } else {
                        put(node.get(), "kind", string("operation"));
                        put(node.get(), "op", string(op));
                        put(node.get(), "function", string(name));
                        put(node.get(), "ordinal", integer(ordinal));
                        auto type = either(instruction, "type", "result_type");
                        put(node.get(), "type", type ? clone(type) : string("unknown"));
                    }
                    push(nodes.get(), std::move(node));
                }
                add_edge(control, id, "control");
                for (const auto &operand : operands(instruction))
                    if (auto producer = definitions.find(operand); producer != definitions.end())
                        add_edge(producer->second, id, "value", &operand);
                if (op == "load" || op == "store" || op == "alloca" || op == "call") {
                    if (last_memory)
                        add_edge(*last_memory, id, "memory");
                    last_memory = id;
                }
                auto result = result_name(instruction);
                if (!result.empty())
                    definitions[result] = id;
                ++ordinal;
            }
        }
    }
    if (operation == "schedule_nodes") {
        Names ready;
        for (const auto &[node, deps] : dependencies)
            if (deps.empty())
                ready.insert(node);
        auto order = array();
        long long scheduled = 0;
        while (!ready.empty()) {
            auto current = ready.extract(ready.begin()).value();
            push(order.get(), string(current));
            ++scheduled;
            for (const auto &target : consumers[current])
                if (dependencies.at(target).erase(current) && dependencies.at(target).empty())
                    ready.insert(target);
        }
        auto result = field("order", std::move(order));
        put(result.get(), "scheduled", integer(scheduled));
        put(result.get(), "nodes", integer(count));
        return result;
    }
    auto graph = field("nodes", std::move(nodes));
    put(graph.get(), "edges", std::move(edges));
    if (operation == "export_dag")
        return graph;
    auto values = object();
    for (const auto &[value, id] : definitions)
        put(values.get(), value, string(id));
    put(graph.get(), "values", std::move(values));
    put(graph.get(), "langsys_def_use", unavailable_dependency("build_def_use"));
    return field("sea_of_nodes", std::move(graph));
}

struct Instruction {
    Json record;
    std::string function;
    std::string block;
    std::string op;
    std::string result;
    std::vector<std::string> operands;
};

std::vector<Instruction> instructions(Json input)
{
    std::vector<Instruction> result;
    for (auto function : items(get(input, "functions")))
        for (auto block : items(get(function, "blocks")))
            for (auto instruction : items(get(block, "instructions")))
                result.push_back({instruction, function_name(function), block_name(block), opcode(instruction),
                                  result_name(instruction), operands(instruction)});
    return result;
}

bool one_of(std::string_view value, std::initializer_list<std::string_view> candidates)
{
    return std::ranges::find(candidates, value) != candidates.end();
}

Value reasons_json(const std::map<std::string, Names> &reasons)
{
    auto result = object();
    for (const auto &[name, labels] : reasons)
        put(result.get(), name, strings(labels));
    return result;
}

Value instruction_path(const Instruction &instruction, std::string_view key,
                       const std::vector<std::string> &values)
{
    auto path = field("function", string(instruction.function));
    put(path.get(), "block", string(instruction.block));
    put(path.get(), "op", string(instruction.op));
    put(path.get(), key, strings(values));
    return path;
}

Value taint_flow(std::string_view operation, Json input, Json payload)
{
    if (!one_of(operation, {"mark_sources", "propagate_taint", "find_sinks", "summarize_taint"}))
        return {};
    auto operations = instructions(input);
    auto declared = names(get(payload, "sources"));
    Names sources(declared.begin(), declared.end());
    for (const auto &instruction : operations)
        if (!instruction.result.empty() &&
            (truth(get(instruction.record, "taint_source")) ||
             one_of(instruction.op, {"input", "recv", "read", "load_tainted"})))
            sources.insert(instruction.result);
    if (operation == "mark_sources") {
        auto result = field("sources", strings(sources));
        put(result.get(), "total", integer(sources.size()));
        return result;
    }

    std::map<std::string, Names> taint;
    for (const auto &source : sources)
        taint[source].insert("source");
    bool changed;
    do {
        changed = false;
        for (const auto &instruction : operations) {
            if (instruction.result.empty() || taint.contains(instruction.result))
                continue;
            Names incoming;
            for (const auto &operand : instruction.operands)
                if (taint.contains(operand))
                    incoming.insert("via:" + operand);
            if (!incoming.empty()) {
                taint.emplace(instruction.result, std::move(incoming));
                changed = true;
            }
        }
    } while (changed);

    if (operation == "find_sinks") {
        auto sinks = array();
        for (const auto &instruction : operations) {
            if (!one_of(instruction.op, {"store", "call", "invoke", "syscall", "return", "ret",
                                        "branch", "cond_br", "jnz"}))
                continue;
            std::vector<std::string> tainted;
            for (const auto &operand : instruction.operands)
                if (taint.contains(operand))
                    tainted.push_back(operand);
            if (!tainted.empty())
                push(sinks.get(), instruction_path(instruction, "tainted_operands", tainted));
        }
        auto count = sinks->as.array.len;
        auto result = field("sinks", std::move(sinks));
        put(result.get(), "total", integer(count));
        return result;
    }
    auto result = field("sources", strings(sources));
    if (operation == "propagate_taint") {
        put(result.get(), "tainted", reasons_json(taint));
        put(result.get(), "total_tainted", integer(taint.size()));
    } else {
        std::vector<std::string> sanitizers;
        for (const auto &instruction : operations)
            if (!instruction.result.empty() && one_of(instruction.op, {"sanitize", "clean", "untaint"}))
                sanitizers.push_back(instruction.result);
        std::ranges::sort(sanitizers);
        put(result.get(), "tainted_count", integer(taint.size()));
        put(result.get(), "sanitizers", strings(sanitizers));
        put(result.get(), "langsys", unavailable_dependency("summarize"));
    }
    return result;
}

bool allocation(std::string_view opcode)
{
    return one_of(opcode, {"alloca", "malloc", "calloc", "realloc", "new", "alloc"});
}

Value escape_tracking(std::string_view operation, const std::vector<Instruction> &operations)
{
    struct UseCount {
        std::string op;
        long long total = 0;
        long long escaping = 0;
    };
    std::map<std::string, UseCount> uses;
    for (const auto &instruction : operations)
        if (allocation(instruction.op) && !instruction.result.empty())
            uses[instruction.function + "::" + instruction.result].op = instruction.op;
    for (const auto &instruction : operations)
        for (size_t i = 0; i < instruction.operands.size(); ++i) {
            auto use = uses.find(instruction.function + "::" + instruction.operands[i]);
            if (use == uses.end())
                continue;
            ++use->second.total;
            if (one_of(instruction.op, {"call", "invoke", "syscall", "return", "ret"}) ||
                (instruction.op == "store" && i != 0))
                ++use->second.escaping;
        }
    auto table = object();
    Names escaping;
    for (const auto &[name, use] : uses) {
        if (use.escaping)
            escaping.insert(name);
        if (operation == "decide_stack_allocation") {
            put(table.get(), name, string(use.escaping ? "heap" : "stack"));
        } else {
            auto fact = field("op", string(use.op));
            put(fact.get(), "escapes", boolean(use.escaping != 0));
            put(fact.get(), "use_count", integer(use.total));
            put(fact.get(), "escaping_uses", integer(use.escaping));
            put(table.get(), name, std::move(fact));
        }
    }
    if (operation == "decide_stack_allocation") {
        auto result = field("decisions", std::move(table));
        put(result.get(), "langsys", unavailable_dependency("classify_allocation"));
        return result;
    }
    auto result = field("escape_table", std::move(table));
    put(result.get(), "escaping", strings(escaping));
    put(result.get(), "langsys", unavailable_dependency("track_capture"));
    return result;
}

Value escape_nullability(std::string_view operation, Json input)
{
    if (!one_of(operation, {"track_escape", "decide_stack_allocation", "track_nullability", "report_nullable_paths"}))
        return {};
    auto operations = instructions(input);
    if (operation == "track_escape" || operation == "decide_stack_allocation")
        return escape_tracking(operation, operations);
    std::map<std::string, Names> nullable;
    Names checks;
    for (const auto &instruction : operations) {
        auto result = name_of(get(instruction.record, "result"));
        if (instruction.op == "const" &&
            one_of(name_of(get(instruction.record, "value")), {"null", "nullptr", "none", "nil"}))
            nullable[result].insert("null-literal");
        bool has_nullable_operand = false;
        for (const auto &operand : instruction.operands)
            if (nullable.contains(operand)) {
                nullable[result].insert("from:" + operand);
                has_nullable_operand = true;
            }
        if (one_of(instruction.op, {"is_null", "not_null", "check_null", "null_check"}) ||
            (has_nullable_operand && one_of(instruction.op, {"branch", "cond_br", "jnz"})))
            checks.insert(instruction.operands.begin(), instruction.operands.end());
    }
    if (operation == "report_nullable_paths") {
        auto paths = array();
        for (const auto &instruction : operations) {
            std::vector<std::string> risky;
            for (const auto &operand : instruction.operands)
                if (nullable.contains(operand) && !checks.contains(operand))
                    risky.push_back(operand);
            if (!risky.empty())
                push(paths.get(), instruction_path(instruction, "nullable_operands", risky));
        }
        auto total = paths->as.array.len;
        auto result = field("risky_paths", std::move(paths));
        put(result.get(), "total", integer(total));
        return result;
    }
    Names unchecked;
    for (const auto &[name, reasons] : nullable)
        if (!checks.contains(name))
            unchecked.insert(name);
    auto result = field("nullable_values", reasons_json(nullable));
    put(result.get(), "checked_values", strings(checks));
    put(result.get(), "unchecked", strings(unchecked));
    put(result.get(), "langsys", unavailable_dependency("validate_input"));
    return result;
}

void diagnostic(mlvm_k_value *diagnostics, std::string_view code, std::string message)
{
    auto result = field("severity", string("error"));
    put(result.get(), "code", string(code));
    put(result.get(), "message", string(message));
    push(diagnostics, std::move(result));
}

bool literal(const std::string &value)
{
    if (one_of(value, {"null", "nullptr", "true", "false", "True", "False", "none", "None", "nil", "undef"}))
        return true;
    char *end;
    std::strtod(value.c_str(), &end);
    if (end == value.c_str())
        return false;
    while (std::isspace(static_cast<unsigned char>(*end)))
        ++end;
    return *end == '\0';
}

void verify_ssa(Json input, mlvm_k_value *diagnostics)
{
    struct Definition {
        std::optional<std::string> block;
        size_t ordinal = 0;
    };
    for (auto function : items(get(input, "functions"))) {
        const auto name = function_name(function);
        const auto graph = make_graph(function);
        const auto parents = dominators(graph);
        const auto records = items(get(function, "blocks"));
        std::map<std::string, Definition> definitions;
        const auto define = [&](const std::string &value, Definition location) {
            if (!value.empty() && !definitions.try_emplace(value, std::move(location)).second)
                diagnostic(diagnostics, "multiple-definitions", name + ": " + value + " defined more than once");
        };
        for (auto parameter : items(get(function, "params"))) {
            const auto param_name = parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter;
            if (truth(param_name))
                define(repr(param_name), {});
        }
        for (auto block : records) {
            const auto label = block_name(block);
            size_t ordinal = 0;
            for (auto instruction : items(get(block, "instructions")))
                define(result_name(instruction), {label, ordinal++});
        }

        const auto use = [&](const std::string &value, const std::string *block, size_t ordinal) {
            const auto definition = definitions.find(value);
            if (definition == definitions.end()) {
                if (!literal(value))
                    diagnostic(diagnostics, "use-without-def", name + ": operand " + value + " has no definition");
                return;
            }
            if (!block || !definition->second.block)
                return;
            const auto &source = *definition->second.block;
            // Same-block instruction order applies even in dead code. Cross-block
            // dominance is defined only for uses reachable from the entry.
            const bool available = source == *block ? definition->second.ordinal < ordinal
                : (*block != graph.entry && !parents.contains(*block)) || dominates(parents, source, *block);
            if (!available)
                diagnostic(diagnostics, "def-does-not-dominate-use",
                           name + "/" + *block + ": definition of " + value + " does not dominate its use");
        };

        for (auto block : records) {
            const auto label = block_name(block);
            const auto &cfg_block = graph.blocks.at(label);
            const auto check_operands = [&](Json instruction, size_t ordinal) {
                const auto op = opcode(instruction);
                const auto branch = one_of(op, {"br", "branch", "jump", "cond_br", "jnz", "switch"});
                const auto condition = either(instruction, "condition", "cond");
                const auto args = operands(instruction);
                for (size_t i = 0; i < args.size(); ++i) {
                    const auto &operand = args[i];
                    const bool direct_callee = one_of(op, {"call", "invoke"}) && i == 0 &&
                                               !either(instruction, "callee", "fn") && !operand.starts_with("%");
                    if (!(branch && cfg_block.successors.contains(operand)) && !direct_callee)
                        use(operand, &label, ordinal);
                }
                if (condition && branch)
                    use(repr(condition), &label, ordinal);
                if (auto value = either(instruction, "value", "src"); value && one_of(op, {"ret", "return"}))
                    use(repr(value), &label, ordinal);
                if (auto pointer = either(instruction, "ptr", "address");
                    pointer && (op.starts_with("load") || op.starts_with("store") || op == "deref"))
                    use(repr(pointer), &label, ordinal);
                if (auto callee = either(instruction, "callee", "fn");
                    callee && one_of(op, {"call", "invoke"}) && text(callee).starts_with("%"))
                    use(repr(callee), &label, ordinal);
            };
            const auto body = items(get(block, "instructions"));
            for (size_t ordinal = 0; ordinal < body.size(); ++ordinal) {
                const auto instruction = body[ordinal];
                if (opcode(instruction) != "phi") {
                    check_operands(instruction, ordinal);
                    continue;
                }
                const auto incoming = items(get(instruction, "incoming"));
                // Positional phi operands do not identify their edge.
                if (incoming.empty())
                    for (const auto &operand : operands(instruction))
                        use(operand, nullptr, 0);
                for (auto edge : incoming) {
                    const auto predecessor = name_of(either(edge, "block", "from"));
                    const auto value = either(edge, "value", "arg");
                    if (!value) {
                        diagnostic(diagnostics, "phi-missing-value",
                                   name + "/" + label + ": phi incoming from " + predecessor + " has no value");
                        continue;
                    }
                    // Incoming values are used at the end of their predecessor,
                    // not at the phi's position in the destination.
                    use(repr(value), cfg_block.predecessors.contains(predecessor) ? &predecessor : nullptr,
                        std::numeric_limits<size_t>::max());
                }
            }
            if (auto condition = get(block, "condition"))
                use(repr(condition), &label, body.size());
            if (auto terminator = get(block, "terminator"))
                check_operands(terminator, body.size());
        }
    }
}

void verify_phis(Json input, mlvm_k_value *diagnostics)
{
    for (auto function : items(get(input, "functions"))) {
        auto graph = make_graph(function, true);
        for (auto block : items(get(function, "blocks"))) {
            auto label = block_name(block);
            const auto &expected = graph.blocks.at(label).predecessors;
            bool non_phi_seen = false;
            for (auto instruction : items(get(block, "instructions"))) {
                if (opcode(instruction) != "phi") {
                    non_phi_seen = true;
                    continue;
                }
                if (non_phi_seen)
                    diagnostic(diagnostics, "phi-not-at-start",
                               function_name(function) + "/" + label + ": phi follows a non-phi instruction");
                Names incoming;
                for (auto item : items(get(instruction, "incoming"))) {
                    const auto predecessor = name_of(either(item, "block", "from"));
                    if (!incoming.insert(predecessor).second)
                        diagnostic(diagnostics, "phi-duplicate-predecessor",
                                   function_name(function) + "/" + label + ": duplicate phi incoming from " + predecessor);
                }
                if (incoming != expected)
                    diagnostic(diagnostics, "phi-predecessor-mismatch",
                               function_name(function) + "/" + label + ": phi incoming " +
                               repr(strings(incoming).get()) + " does not match predecessors " +
                               repr(strings(expected).get()));
            }
        }
    }
}

Value verify(std::string_view operation, Json input)
{
    if (!one_of(operation, {"verify_module", "check_ssa_properties", "check_phi_consistency", "check_reachability"}))
        return {};
    auto report = object(), diagnostics = array();
    if (operation == "verify_module" || operation == "check_ssa_properties")
        verify_ssa(input, diagnostics.get());
    if (operation == "verify_module" || operation == "check_phi_consistency")
        verify_phis(input, diagnostics.get());
    if (operation == "verify_module" || operation == "check_reachability") {
        auto reachability = object();
        long long dead_count = 0;
        for (auto function : items(get(input, "functions"))) {
            auto name = function_name(function);
            auto graph = make_graph(function);
            if (graph.blocks.empty()) {
                if (operation == "verify_module")
                    diagnostic(diagnostics.get(), "empty-function", name + ": no blocks");
                continue;
            }
            auto order = reverse_postorder(graph);
            Names reachable(order.begin(), order.end()), dead;
            for (const auto &label : graph.order)
                if (!reachable.contains(label))
                    dead.insert(label);
            dead_count += dead.size();
            auto facts = field("entry", string(graph.entry));
            put(facts.get(), "reachable", strings(reachable));
            put(facts.get(), "dead_blocks", strings(dead));
            put(reachability.get(), name, std::move(facts));
        }
        put(report.get(), "dead_blocks", integer(dead_count));
        put(report.get(), "reachability", std::move(reachability));
        if (operation == "check_reachability") {
            put(report.get(), "langsys", unavailable_dependency("compute_reachable"));
            return report;
        }
    }
    put(report.get(), "valid", boolean(diagnostics->as.array.len == 0));
    put(report.get(), "diagnostics", std::move(diagnostics));
    if (operation == "check_ssa_properties")
        put(report.get(), "langsys", unavailable_dependency(operation));
    if (operation == "verify_module") {
        put(report.get(), "fekern", unavailable_dependency("validate_input"));
        put(report.get(), "langsys_soundness", unavailable_dependency("validate_input"));
    }
    return report;
}

Value dataflow_advertisement()
{
    auto operations = strings({"liveness", "reaching_defs", "constant_propagation"});
    auto capabilities = field("operations", clone(operations.get()));
    put(capabilities.get(), "input_types", strings({"cfg"}));
    put(capabilities.get(), "output_types", strings({"dataflow-result"}));
    auto resources = field("memory_mb", integer(64));
    put(resources.get(), "compute_intensity", string("medium"));
    auto metadata = field("layer", string("analyzer"));
    put(metadata.get(), "device", string("cpu"));
    put(metadata.get(), "operations", std::move(operations));
    auto result = field("name", string("langsys.analyzer.dataflow"));
    put(result.get(), "version", string("1.0.0"));
    put(result.get(), "capabilities", std::move(capabilities));
    put(result.get(), "resources", std::move(resources));
    put(result.get(), "endpoints", object());
    put(result.get(), "metadata", std::move(metadata));
    return result;
}

template<class State>
struct DataflowState {
    State in;
    State out;
};

// The MLVM bitset solver is limited to 64 facts. Keep the same worklist
// semantics with unbounded states for arbitrary numbers of IL values.
template<class State, class Join, class Transfer, class Equal = std::equal_to<State>>
auto solve_dataflow(const Graph &graph, bool forward, Join join, Transfer transfer, Equal equal = {})
{
    std::map<std::string, DataflowState<State>> states;
    std::deque<std::string> pending(graph.order.begin(), graph.order.end());
    Names queued(graph.order.begin(), graph.order.end());
    for (const auto &label : graph.order)
        states.try_emplace(label);
    while (!pending.empty()) {
        auto current = std::move(pending.front());
        pending.pop_front();
        queued.erase(current);
        const auto &block = graph.blocks.at(current);
        auto &state = states.at(current);
        auto &input = forward ? state.in : state.out;
        auto &output = forward ? state.out : state.in;
        input.clear();
        for (const auto &neighbor : forward ? block.predecessors : block.successors) {
            const auto &other = states.at(neighbor);
            join(input, forward ? other.out : other.in);
        }
        State next = output;
        join(next, transfer(current, block.record, input));
        if (equal(output, next))
            continue;
        output = std::move(next);
        for (const auto &target : forward ? block.successors : block.predecessors)
            if (queued.insert(target).second)
                pending.push_back(target);
    }
    return states;
}

struct BlockFacts {
    Names uses;
    Names definitions;
};

BlockFacts block_facts(Json block)
{
    BlockFacts facts;
    const auto targets_list = names(get(block, "successors"));
    const Names targets(targets_list.begin(), targets_list.end());
    const auto use = [&](const std::string &value) {
        if (!literal(value) && !facts.definitions.contains(value))
            facts.uses.insert(value);
    };
    const auto visit = [&](Json instruction) {
        const auto op = opcode(instruction);
        const bool branch = one_of(op, {"br", "branch", "jump", "cond_br", "jnz", "switch"});
        if (op != "phi" || items(get(instruction, "incoming")).empty())
            for (const auto &operand : operands(instruction))
                if (!branch || !targets.contains(operand))
                    use(operand);
        if (branch)
            if (auto condition = either(instruction, "condition", "cond"))
                use(repr(condition));
        if (one_of(op, {"ret", "return"}))
            if (auto value = either(instruction, "value", "src"))
                use(repr(value));
    };
    for (auto instruction : items(get(block, "instructions"))) {
        visit(instruction);
        auto result = result_name(instruction);
        if (!result.empty())
            facts.definitions.insert(result);
    }
    if (auto condition = get(block, "condition"))
        use(repr(condition));
    if (auto terminator = get(block, "terminator"))
        visit(terminator);
    return facts;
}

template<class Set>
void join_sets(Set &destination, const Set &source)
{
    destination.insert(source.begin(), source.end());
}

Value liveness(const Graph &graph)
{
    std::map<std::string, DataflowState<Names>> states;
    std::deque<std::string> pending(graph.order.begin(), graph.order.end());
    Names queued(graph.order.begin(), graph.order.end());
    for (const auto &label : graph.order)
        states.try_emplace(label);
    while (!pending.empty()) {
        auto label = std::move(pending.front());
        pending.pop_front();
        queued.erase(label);
        const auto &block = graph.blocks.at(label);
        Names live_out;
        for (const auto &successor : block.successors) {
            join_sets(live_out, states.at(successor).in);
            for (auto instruction : items(get(graph.blocks.at(successor).record, "instructions"))) {
                if (opcode(instruction) != "phi")
                    continue;
                for (auto edge : items(get(instruction, "incoming"))) {
                    auto value = either(edge, "value", "arg");
                    if (name_of(either(edge, "block", "from")) == label && value &&
                        !literal(repr(value)))
                        live_out.insert(repr(value));
                }
            }
        }
        auto facts = block_facts(block.record);
        std::ranges::set_difference(live_out, facts.definitions,
                                    std::inserter(facts.uses, facts.uses.end()));
        auto &state = states.at(label);
        state.out = std::move(live_out);
        if (state.in == facts.uses)
            continue;
        state.in = std::move(facts.uses);
        for (const auto &predecessor : block.predecessors)
            if (queued.insert(predecessor).second)
                pending.push_back(predecessor);
    }
    auto result = object();
    for (const auto &[label, state] : states) {
        auto block = field("live_in", strings(state.in));
        put(block.get(), "live_out", strings(state.out));
        put(result.get(), label, std::move(block));
    }
    return result;
}

Value reaching_definitions(const Graph &graph)
{
    using Definitions = std::set<std::pair<std::string, std::string>>;
    auto states = solve_dataflow<Definitions>(graph, true, join_sets<Definitions>,
        [](const std::string &label, Json record, const Definitions &input) {
            const auto facts = block_facts(record);
            Definitions output;
            for (const auto &def : input)
                if (!facts.definitions.contains(def.first))
                    output.insert(def);
            for (const auto &name : facts.definitions)
                output.emplace(name, label);
            return output;
        });
    auto render = [](const Definitions &definitions) {
        std::vector<std::string> values;
        for (const auto &[variable, label] : definitions)
            values.push_back(variable + "@" + label);
        std::ranges::sort(values);
        return strings(values);
    };
    auto result = object();
    for (const auto &[label, state] : states) {
        auto block = field("in", render(state.in));
        put(block.get(), "out", render(state.out));
        put(result.get(), label, std::move(block));
    }
    return result;
}

using ConstantState = std::map<std::string, mlvm_analysis_flat>;
constexpr mlvm_analysis_flat bottom{MLVM_ANALYSIS_FLAT_BOTTOM, 0};
constexpr mlvm_analysis_flat top{MLVM_ANALYSIS_FLAT_TOP, 0};

std::optional<long long> integer_literal(Json value)
{
    if (value && value->kind == MLVM_K_INTEGER)
        return value->as.integer;
    if (value && value->kind == MLVM_K_BOOL)
        return value->as.boolean;
    return std::nullopt;
}

mlvm_analysis_flat fold_constant(std::string_view op, long long lhs, long long rhs)
{
    constexpr auto low = std::numeric_limits<long long>::min();
    constexpr auto high = std::numeric_limits<long long>::max();
    long long value;
    if (op == "add") {
        if ((rhs > 0 && lhs > high - rhs) || (rhs < 0 && lhs < low - rhs))
            return top;
        value = lhs + rhs;
    } else if (op == "sub") {
        if ((rhs < 0 && lhs > high + rhs) || (rhs > 0 && lhs < low + rhs))
            return top;
        value = lhs - rhs;
    } else {
        if (lhs > 0 ? (rhs > high / lhs || rhs < low / lhs)
                    : lhs < 0 && ((rhs > 0 && lhs < low / rhs) || (rhs < 0 && lhs < high / rhs)))
            return top;
        value = lhs * rhs;
    }
    return {MLVM_ANALYSIS_FLAT_VALUE, value};
}

Value constant_propagation(const Graph &graph)
{
    Names variables;
    for (const auto &[label, block] : graph.blocks)
        join_sets(variables, block_facts(block.record).definitions);
    auto join = [](ConstantState &destination, const ConstantState &source) {
        for (const auto &[name, value] : source) {
            auto [entry, inserted] = destination.try_emplace(name, value);
            if (!inserted)
                entry->second = mlvm_analysis_flat_join(entry->second, value);
        }
    };
    auto equal = [](const ConstantState &left, const ConstantState &right) {
        return std::ranges::equal(left, right, [](const auto &a, const auto &b) {
            return a.first == b.first && a.second.kind == b.second.kind && a.second.value == b.second.value;
        });
    };
    auto transfer = [&](const std::string &, Json block, const ConstantState &input) {
        auto output = input;
        auto operand_state = [&](Json operand) -> mlvm_analysis_flat {
            if (auto literal = integer_literal(operand))
                return {MLVM_ANALYSIS_FLAT_VALUE, *literal};
            auto name = repr(operand);
            if (auto value = output.find(name); value != output.end())
                return value->second;
            return variables.contains(name) ? bottom : top;
        };
        for (auto instruction : items(get(block, "instructions"))) {
            auto name = result_name(instruction);
            if (name.empty())
                continue;
            auto op = opcode(instruction);
            auto values = items(either(instruction, "operands", "args"));
            auto state = top;
            if (op == "const") {
                if (auto literal = integer_literal(either(instruction, "value", "literal")))
                    state = {MLVM_ANALYSIS_FLAT_VALUE, *literal};
            } else if (values.size() == 2 && one_of(op, {"add", "sub", "mul"})) {
                auto lhs = operand_state(values[0]), rhs = operand_state(values[1]);
                if (lhs.kind == MLVM_ANALYSIS_FLAT_VALUE && rhs.kind == MLVM_ANALYSIS_FLAT_VALUE)
                    state = fold_constant(op, lhs.value, rhs.value);
                else if (lhs.kind == MLVM_ANALYSIS_FLAT_BOTTOM || rhs.kind == MLVM_ANALYSIS_FLAT_BOTTOM)
                    state = bottom;
            }
            if (state.kind == MLVM_ANALYSIS_FLAT_BOTTOM)
                output.erase(name);
            else
                output.insert_or_assign(name, state);
        }
        return output;
    };
    auto states = solve_dataflow<ConstantState>(graph, true, join, transfer, equal);
    auto result = object();
    for (const auto &[label, state] : states) {
        auto block = object();
        for (const auto &name : variables) {
            auto fact = state.out.find(name);
            if (fact == state.out.end())
                put(block.get(), name, string("bottom"));
            else if (fact->second.kind == MLVM_ANALYSIS_FLAT_TOP)
                put(block.get(), name, string("top"));
            else
                put(block.get(), name, integer(fact->second.value));
        }
        put(result.get(), label, std::move(block));
    }
    return result;
}

Value describe_dataflow(const Graph &graph)
{
    auto result = field("nodes", strings(graph.order));
    auto edges = array();
    std::optional<std::string> exit;
    for (const auto &label : graph.order) {
        const auto &successors = graph.blocks.at(label).successors;
        if (successors.empty() && !exit)
            exit = label;
        for (const auto &target : successors)
            push(edges.get(), strings({label, target}));
    }
    if (!exit && !graph.order.empty())
        exit = graph.order.back();
    put(result.get(), "entry", graph.order.empty() ? clone(nullptr) : string(graph.entry));
    put(result.get(), "exit", exit ? string(*exit) : clone(nullptr));
    put(result.get(), "edges", std::move(edges));
    return result;
}

Value dataflow(std::string_view operation, Json input)
{
    Value (*run)(const Graph &);
    std::string_view key;
    if (operation == "solve_liveness") {
        run = liveness;
        key = "liveness";
    } else if (operation == "solve_reaching_defs") {
        run = reaching_definitions;
        key = "reaching_definitions";
    } else if (operation == "solve_constant_propagation") {
        run = constant_propagation;
        key = "constant_states";
    } else if (operation == "describe_dataflow") {
        run = describe_dataflow;
        key = "dataflow_graphs";
    } else {
        return {};
    }
    auto report = object();
    for (auto function : items(get(input, "functions"))) {
        auto graph = make_graph(function);
        if (!graph.order.empty() || run == describe_dataflow)
            put(report.get(), function_name(function), run(graph));
    }
    auto result = field(key, std::move(report));
    if (run == describe_dataflow || run == liveness)
        put(result.get(), "langsys", dataflow_advertisement());
    return result;
}

enum class ConstraintKind { address, copy, load, store };

struct Constraint {
    ConstraintKind kind;
    std::string destination;
    std::string source;

    std::string render() const
    {
        switch (kind) {
        case ConstraintKind::address: return "AddressOf(" + destination + " ⊇ {" + source + "})";
        case ConstraintKind::copy: return "Copy(pts(" + destination + ") ⊇ pts(" + source + "))";
        case ConstraintKind::load: return "Load(pts(" + destination + ") ⊇ pts(*" + source + "))";
        case ConstraintKind::store: return "Store(pts(*" + destination + ") ⊇ pts(" + source + "))";
        }
        return {};
    }
};

struct ConstraintGraph {
    std::vector<Constraint> constraints;
    Names variables;

    void add(ConstraintKind kind, std::string destination, std::string source)
    {
        variables.insert(destination);
        if (kind != ConstraintKind::address)
            variables.insert(source);
        constraints.push_back({kind, std::move(destination), std::move(source)});
    }
};

ConstraintGraph constraint_graph(Json input)
{
    using Kind = ConstraintKind;
    ConstraintGraph graph;
    for (auto global : items(get(input, "globals"))) {
        auto name = global->kind == MLVM_K_OBJECT ? name_of(get(global, "name")) : repr(global);
        if (!name.empty())
            graph.add(Kind::address, "global::" + name, "global(" + name + ")");
    }
    for (auto function : items(get(input, "functions"))) {
        auto name = function_name(function);
        auto qualify = [&](const std::string &variable) { return name + "::" + variable; };
        for (auto parameter : items(get(function, "params"))) {
            const auto param_name = parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter;
            auto variable = qualify(repr(param_name));
            graph.add(Kind::address, variable, "param(" + variable + ")");
        }
        auto cfg = make_graph(function);
        for (const auto &label : cfg.order) {
            size_t ordinal = 0;
            for (auto instruction : items(get(cfg.blocks.at(label).record, "instructions"))) {
                auto result = result_name(instruction);
                auto op = opcode(instruction);
                auto args = operands(instruction);
                auto left = args.empty() ? std::string{} : args.front();
                auto destination = qualify(result);
                auto index = ordinal++;
                if (!result.empty())
                    graph.variables.insert(destination);
                if (allocation(op) && !result.empty()) {
                    auto location = op == "alloca" ? "stack(" + destination + ")" :
                        "heap(" + name + ":" + label + "[" + std::to_string(index) + "])";
                    graph.add(Kind::address, destination, std::move(location));
                } else if (one_of(op, {"global_addr", "addr_of_global"}) && !result.empty()) {
                    auto global = name_of(get(instruction, "global_name"));
                    if (!global.empty())
                        graph.add(Kind::address, destination, "global(" + global + ")");
                } else if (one_of(op, {"load", "load_ptr", "deref"}) && !result.empty() && !left.empty()) {
                    graph.add(Kind::load, destination, qualify(left));
                } else if (one_of(op, {"store", "store_ptr"}) && args.size() >= 2 && !left.empty() && !args[1].empty()) {
                    graph.add(Kind::store, qualify(left), qualify(args[1]));
                } else if (one_of(op, {"mov", "copy", "bitcast", "gep", "ptrtoint"}) &&
                           !result.empty() && !left.empty()) {
                    graph.add(Kind::copy, destination, qualify(left));
                } else if (op == "inttoptr" && !result.empty()) {
                    graph.add(Kind::address, destination, "unknown");
                } else if (op == "phi" && !result.empty()) {
                    std::vector<std::string> predecessors;
                    std::map<std::string, std::string> values;
                    size_t position = 0;
                    for (auto incoming : items(get(instruction, "incoming"))) {
                        auto from = name_of(either(incoming, "block", "from"), "pred" + std::to_string(position++));
                        if (!values.contains(from))
                            predecessors.push_back(from);
                        values[from] = name_of(either(incoming, "value", "arg"));
                    }
                    for (const auto &predecessor : predecessors)
                        graph.add(Kind::copy, destination, qualify(values.at(predecessor)));
                } else if (op == "call" || op == "invoke") {
                    auto explicit_callee = either(instruction, "callee", "fn");
                    std::string callee = "unknown";
                    size_t first_argument = 0;
                    if (explicit_callee && explicit_callee->kind != MLVM_K_NULL) {
                        callee = repr(explicit_callee);
                    } else if (!args.empty() && !left.starts_with("%")) {
                        callee = left;
                        first_argument = 1;
                    }
                    for (size_t arg = first_argument; arg < args.size(); ++arg)
                        graph.variables.insert(qualify(args[arg]));
                    if (!result.empty())
                        graph.add(Kind::address, destination, callee.empty() ? "unknown" : "ret(" + callee + ")");
                }
            }
        }
    }
    return graph;
}

struct PointsTo {
    std::map<std::string, Names> locations;
    long long worklist_pops = 0;
    long long edges_added = 0;

    std::string resolve(const std::string &name) const
    {
        if (locations.contains(name))
            return name;
        const auto suffix = "::" + name;
        const std::string *match = nullptr;
        for (const auto &[candidate, targets] : locations) {
            if (!candidate.ends_with(suffix))
                continue;
            if (match)
                return name;
            match = &candidate;
        }
        return match ? *match : name;
    }

    Names mod_set(const std::string &function) const
    {
        Names result;
        auto prefix = function + "::";
        for (const auto &[variable, targets] : locations)
            if (variable.starts_with(prefix))
                join_sets(result, targets);
        return result;
    }
};

PointsTo solve_points_to(const ConstraintGraph &constraints)
{
    PointsTo result;
    std::map<std::string, Names> edges;
    std::map<std::string, std::vector<std::string>> loads, stores;
    std::deque<std::string> pending;
    Names queued;
    auto enqueue = [&](const std::string &variable) {
        if (queued.insert(variable).second)
            pending.push_back(variable);
    };
    auto propagate = [&](const Names &source, const std::string &destination) {
        auto &target = result.locations[destination];
        auto size = target.size();
        join_sets(target, source);
        if (target.size() != size)
            enqueue(destination);
    };
    auto add_edge = [&](const std::string &source, const std::string &destination) {
        if (edges[source].insert(destination).second) {
            ++result.edges_added;
            propagate(result.locations[source], destination);
        }
    };

    for (const auto &constraint : constraints.constraints) {
        const auto &[kind, destination, source] = constraint;
        switch (kind) {
        case ConstraintKind::address:
            if (result.locations[destination].insert(source).second)
                enqueue(destination);
            break;
        case ConstraintKind::copy:
            add_edge(source, destination);
            break;
        case ConstraintKind::load:
            loads[source].push_back(destination);
            break;
        case ConstraintKind::store:
            stores[destination].push_back(source);
            break;
        }
    }
    while (!pending.empty()) {
        auto current = std::move(pending.front());
        pending.pop_front();
        queued.erase(current);
        ++result.worklist_pops;
        auto current_locations = result.locations.at(current);
        for (const auto &destination : edges[current])
            propagate(current_locations, destination);
        for (const auto &destination : loads[current])
            for (const auto &location : current_locations)
                add_edge("@loc::" + location, destination);
        for (const auto &source : stores[current])
            for (const auto &location : current_locations)
                add_edge(source, "@loc::" + location);
    }
    return result;
}

Value alias_points_to(std::string_view operation, Json input, Json payload)
{
    if (!one_of(operation, {"solve_points_to", "query_alias", "mod_ref", "build_constraint_graph"}))
        return {};
    auto left = name_of(either(payload, "left", "a"));
    auto right = name_of(either(payload, "right", "b"));
    if (operation == "query_alias" && (left.empty() || right.empty()))
        throw std::invalid_argument("query_alias requires 'left' and 'right' variable names");
    auto graph = constraint_graph(input);
    if (operation == "build_constraint_graph") {
        auto list = array();
        for (const auto &constraint : graph.constraints)
            push(list.get(), string(constraint.render()));
        auto result = field("constraints", std::move(list));
        put(result.get(), "variables", strings(graph.variables));
        put(result.get(), "total", integer(graph.constraints.size()));
        return result;
    }
    auto solution = solve_points_to(graph);
    if (operation == "query_alias") {
        auto qualified_left = solution.resolve(left), qualified_right = solution.resolve(right);
        const auto &left_targets = solution.locations[qualified_left];
        const auto &right_targets = solution.locations[qualified_right];
        bool same_variable = qualified_left == qualified_right;
        bool may_alias = same_variable;
        if (!left_targets.empty() && !right_targets.empty()) {
            may_alias = may_alias || left_targets.contains("unknown") || right_targets.contains("unknown") ||
                        std::ranges::any_of(left_targets, [&](const auto &target) { return right_targets.contains(target); });
        }
        bool must_alias = same_variable ||
            (left_targets.size() == 1 && left_targets == right_targets && !left_targets.contains("unknown"));
        auto result = field("left", string(left));
        put(result.get(), "right", string(right));
        put(result.get(), "qualified_left", string(qualified_left));
        put(result.get(), "qualified_right", string(qualified_right));
        put(result.get(), "may_alias", boolean(may_alias));
        put(result.get(), "must_alias", boolean(must_alias));
        put(result.get(), "left_points_to", strings(left_targets));
        put(result.get(), "right_points_to", strings(right_targets));
        return result;
    }
    if (operation == "mod_ref") {
        auto function = name_of(get(payload, "function"));
        if (!function.empty()) {
            auto result = field("function", string(function));
            put(result.get(), "mod_set", strings(solution.mod_set(function)));
            return result;
        }
        auto report = object();
        for (auto definition : items(get(input, "functions"))) {
            auto name = function_name(definition);
            put(report.get(), name, strings(solution.mod_set(name)));
        }
        return field("mod_sets", std::move(report));
    }
    auto report = field("total_variables", integer(graph.variables.size()));
    put(report.get(), "total_constraints", integer(graph.constraints.size()));
    put(report.get(), "iterations", integer(0)); // The source counts worklist pops separately.
    put(report.get(), "worklist_pops", integer(solution.worklist_pops));
    put(report.get(), "edges_added", integer(solution.edges_added));
    auto result = field("points_to", reasons_json(solution.locations));
    put(result.get(), "report", std::move(report));
    put(result.get(), "langsys", unavailable_dependency("andersen_analysis"));
    return result;
}

// Named uses in the ordinary instruction list and at its control-flow boundary.
// Explicit phi values are used on incoming edges, not in the destination block.
template<class Visitor>
void visit_uses(const Block &block, Visitor visit)
{
    const auto value = [&](Json operand, size_t index, std::string_view predecessor = {}) {
        const auto operand_name = text(operand);
        if (!operand_name.empty() && !one_of(operand_name, {"undef", "null", "nullptr"}))
            visit(operand_name, index, predecessor);
    };
    const auto inspect = [&](Json instruction, size_t index) {
        const auto op = opcode(instruction);
        const auto edges = items(get(instruction, "incoming"));
        if (op == "phi" && !edges.empty()) {
            for (auto edge : edges)
                value(either(edge, "value", "arg"), index, text(either(edge, "block", "from")));
            return;
        }
        const bool branch = one_of(op, {"br", "branch", "jump", "cond_br", "jnz", "switch"});
        const bool positional_callee = one_of(op, {"call", "invoke"}) &&
                                      !either(instruction, "callee", "fn");
        size_t ordinal = 0;
        for (auto argument : items(either(instruction, "operands", "args"))) {
            const auto arg = text(argument);
            if (!(branch && block.successors.contains(std::string(arg))) &&
                !(positional_callee && ordinal == 0 && !arg.starts_with("%")))
                value(argument, index);
            ++ordinal;
        }
        if (branch)
            value(either(instruction, "condition", "cond"), index);
        if (one_of(op, {"ret", "return"}))
            value(either(instruction, "value", "src"), index);
        if (op.starts_with("load") || op.starts_with("store") || op == "deref")
            value(either(instruction, "ptr", "address"), index);
        if (one_of(op, {"call", "invoke"})) {
            auto callee = either(instruction, "callee", "fn");
            if (text(callee).starts_with("%"))
                value(callee, index);
        }
        if (op == "const" && text(get(instruction, "value")) == "undef")
            visit(std::string_view("undef"), index, std::string_view{});
    };
    size_t index = 0;
    for (auto instruction : items(get(block.record, "instructions")))
        inspect(instruction, index++);
    value(get(block.record, "condition"), index);
    if (auto terminator = get(block.record, "terminator"); terminator && terminator->kind != MLVM_K_NULL)
        inspect(terminator, index);
}

Value site(std::string_view label, size_t ordinal, std::string_view predecessor = {})
{
    auto result = field("block", string(label));
    put(result.get(), "index", integer(ordinal));
    if (!predecessor.empty())
        put(result.get(), "predecessor", string(predecessor));
    return result;
}

Value def_use_graph(Json input, Json query)
{
    const auto requested = text(query);
    if (query && requested.empty())
        throw std::invalid_argument("value query must be a nonempty string");
    auto functions = object();
    for (const auto *function : items(get(input, "functions"))) {
        const auto graph = make_graph(function);
        const auto order = reverse_postorder(graph);
        auto definitions = object(), uses = object();
        const auto define = [&](const std::string &name, Value definition) {
            if (get(definitions.get(), name))
                throw std::invalid_argument("def-use graph requires unique definitions: " + name);
            put(definitions.get(), name, std::move(definition));
        };
        size_t parameter_index = 0;
        for (const auto *parameter : items(get(function, "params"))) {
            const auto *name = parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter;
            define(std::string(text(name)), field("parameter", integer(parameter_index++)));
        }
        for (const auto &label : graph.order) {
            size_t index = 0;
            for (const auto *instruction : items(get(graph.blocks.at(label).record, "instructions"))) {
                if (auto name = result_name(instruction); !name.empty())
                    define(name, site(label, index));
                ++index;
            }
        }
        const Names reachable(order.begin(), order.end());
        for (const auto &label : order) {
            visit_uses(graph.blocks.at(label), [&](auto name, auto index, auto predecessor) {
                if (!predecessor.empty() && !reachable.contains(std::string(predecessor)))
                    return;
                if (!requested.empty() && name != requested)
                    return;
                if (!get(uses.get(), name))
                    put(uses.get(), name, array());
                push(get(uses.get(), name), site(label, index, predecessor));
            });
        }
        auto report = field("definitions", std::move(definitions));
        put(report.get(), "uses", std::move(uses));
        put(functions.get(), function_name(function), std::move(report));
    }
    return field("def_use_graph", std::move(functions));
}

Value definite_initialization(Json input, std::string_view operation)
{
    auto functions = object(), diagnostics = array();
    for (const auto *function : items(get(input, "functions"))) {
        const auto graph = make_graph(function);
        const auto order = reverse_postorder(graph);
        const Names reachable(order.begin(), order.end());
        Names initial, universe;
        for (const auto *parameter : items(get(function, "params")))
            initial.emplace(text(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter));
        universe = initial;
        for (const auto &label : order) {
            const auto definitions = block_facts(graph.blocks.at(label).record).definitions;
            join_sets(universe, definitions);
        }

        std::map<std::string, DataflowState<Names>> states;
        for (const auto &label : order)
            states.emplace(label, DataflowState<Names>{universe, universe});
        const auto phi_definite = [&](Json instruction) {
            bool has_live_input = false;
            for (const auto *edge : items(get(instruction, "incoming"))) {
                const auto parent = states.find(name_of(either(edge, "block", "from")));
                if (parent == states.end())
                    continue;
                has_live_input = true;
                const auto *value = either(edge, "value", "arg");
                if (!value || text(value) == "undef" ||
                    (value->kind == MLVM_K_STRING && !one_of(text(value), {"null", "nullptr"}) &&
                     !parent->second.out.contains(name_of(value))))
                    return false;
            }
            return has_live_input;
        };
        const auto apply_definition = [&](Json instruction, Names &definite) {
            if (const auto name = result_name(instruction); !name.empty()) {
                if ((opcode(instruction) == "phi" && !phi_definite(instruction)) ||
                    text(get(instruction, "value")) == "undef")
                    definite.erase(name);
                else
                    definite.insert(name);
            }
        };
        bool changed;
        do {
            changed = false;
            for (const auto &label : order) {
                auto &state = states.at(label);
                Names in = label == graph.entry ? initial : universe;
                for (const auto &parent : graph.blocks.at(label).predecessors) {
                    if (!reachable.contains(parent))
                        continue;
                    Names intersection;
                    const auto &out = states.at(parent).out;
                    std::ranges::set_intersection(in, out, std::inserter(intersection, intersection.end()));
                    in = std::move(intersection);
                }
                auto out = in;
                for (const auto *instruction : items(get(graph.blocks.at(label).record, "instructions")))
                    apply_definition(instruction, out);
                changed |= (state.out != out);
                state = {std::move(in), std::move(out)};
            }
        } while (changed);

        // A phi is definite only if each incoming value is definite on its edge.
        auto report = object();
        for (const auto &label : order) {
            auto &state = states.at(label);
            auto block_report = field("definite_in", strings(state.in));
            put(block_report.get(), "definite_out", strings(state.out));
            put(report.get(), label, std::move(block_report));
            auto initialized = state.in;
            const auto &block = graph.blocks.at(label);
            const auto instructions = items(get(block.record, "instructions"));
            size_t next = 0;
            visit_uses(block, [&](auto value, auto index, auto predecessor) {
                while (next < index)
                    apply_definition(instructions[next++], initialized);
                const Names *available = &initialized;
                if (!predecessor.empty()) {
                    const auto parent = states.find(std::string(predecessor));
                    if (parent == states.end())
                        return;
                    available = &parent->second.out;
                }
                if (available->contains(std::string(value)))
                    return;
                auto warning = site(label, index, predecessor);
                put(warning.get(), "function", string(function_name(function)));
                put(warning.get(), "value", string(value));
                put(warning.get(), "code", string("possibly-uninitialized"));
                put(warning.get(), "severity", string(operation == "warn_uninitialized" ? "warning" : "error"));
                push(diagnostics.get(), std::move(warning));
            });
        }
        put(functions.get(), function_name(function), std::move(report));
    }
    auto result = field("definiteness", std::move(functions));
    verify_phis(input, diagnostics.get());
    put(result.get(), "valid", boolean(diagnostics->as.array.len == 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value reachability_report(Json input, std::string_view operation)
{
    auto functions = object(), diagnostics = array();
    for (const auto *function : items(get(input, "functions"))) {
        auto graph = make_graph(function);
        std::map<std::string, size_t> last_instruction;
        for (auto &[label, block] : graph.blocks) {
            const auto body = items(get(block.record, "instructions"));
            size_t index = 0;
            for (; index < body.size(); ++index)
                if (one_of(opcode(body[index]), {"ret", "return", "throw", "panic", "unreachable",
                                                "br", "branch", "cond_br", "jnz", "jump", "switch",
                                                "break", "continue"}))
                    break;
            if (index + 1 < body.size())
                last_instruction.emplace(label, index);
            const auto *terminator = index < body.size() ? body[index] : get(block.record, "terminator");
            if (terminator && one_of(opcode(terminator), {"ret", "return", "throw", "panic", "unreachable"}))
                block.successors.clear();
        }
        const auto order = reverse_postorder(graph);
        const Names reached(order.begin(), order.end());
        Names dead;
        for (const auto &label : graph.order)
            if (!reached.contains(label))
                dead.insert(label);
        auto report = field("entry", string(graph.entry));
        put(report.get(), "reachable", strings(reached));
        put(report.get(), "dead_blocks", strings(dead));
        put(functions.get(), function_name(function), std::move(report));
        if (operation == "warn_unreachable_code") {
            const auto warn = [&](std::string code, Value location) {
                put(location.get(), "code", string(code));
                put(location.get(), "function", string(function_name(function)));
                put(location.get(), "severity", string("warning"));
                push(diagnostics.get(), std::move(location));
            };
            for (const auto &label : dead)
                warn("unreachable-block", field("block", string(label)));
            for (const auto &[label, terminator] : last_instruction)
                if (reached.contains(label))
                    warn("unreachable-after-terminator", site(label, terminator + 1));
        }
    }
    auto result = field("reachability", std::move(functions));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value check_dominator_tree(Json input, Json claimed)
{
    auto diagnostics = array();
    const auto functions = items(get(input, "functions"));
    if (!claimed || claimed->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("check_dominator_tree requires an idom map or per-function dominators");
    for (const auto *function : functions) {
        const auto name = function_name(function);
        auto candidate = get(claimed, name);
        if (candidate) {
            if (const auto *idom = get(candidate, "idom"))
                candidate = idom;
        } else if (functions.size() == 1) {
            candidate = claimed;
        }
        if (!candidate || candidate->kind != MLVM_K_OBJECT)
            throw std::invalid_argument("expected per-function immediate dominators");
        const auto expected = dominators(make_graph(function));
        for (const auto &[child, parent] : expected)
            if (text(get(candidate, child)) != parent)
                diagnostic(diagnostics.get(), "invalid-idom", name + "/" + child + ": expected " + parent);
        for (size_t i = 0; i < candidate->as.object.len; ++i) {
            const auto child = candidate->as.object.keys[i];
            if (!expected.contains(child))
                diagnostic(diagnostics.get(), "extra-idom", name + "/" + child + ": unexpected immediate dominator");
        }
    }
    auto result = field("valid", boolean(diagnostics->as.array.len == 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value polly_status(Json payload)
{
    auto backend = field("llvm_polly", boolean(false));
    put(backend.get(), "python_polly", boolean(false));
    put(backend.get(), "python_polly_importable", boolean(false));
    put(backend.get(), "islpy", boolean(false));
#ifdef MLVM_HAVE_ISL
    put(backend.get(), "libisl", boolean(true));
    put(backend.get(), "libisl_version", string(isl_version()));
#else
    put(backend.get(), "libisl", boolean(false));
#endif
    auto formats = field("domain", string("ISL union set"));
    put(formats.get(), "accesses", string("list of ISL union maps"));
    put(formats.get(), "dependences", string("ISL union map"));
    put(formats.get(), "schedule", string("ISL union map"));
    auto result = field("backend", std::move(backend));
    put(result.get(), "payload_format", std::move(formats));
    put(result.get(), "pipeline", strings({"scop_detection", "dependence", "schedule",
                                           "schedule_transform", "parallelism", "ast_generation"}));
    put(result.get(), "requested", payload ? clone(payload) : object());
    return result;
}

Value unified_points_to(const ConstraintGraph &graph)
{
    struct Node {
        size_t parent, size = 1;
        std::optional<size_t> pointee;
    };
    std::vector<Node> nodes;
    const auto node = [&]() {
        const auto id = nodes.size();
        nodes.push_back({id, 1, {}});
        return id;
    };
    const auto root = [&](size_t id) {
        while (id != nodes[id].parent) {
            nodes[id].parent = nodes[nodes[id].parent].parent;
            id = nodes[id].parent;
        }
        return id;
    };
    const auto unify = [&](size_t left, size_t right) {
        std::vector<std::pair<size_t, size_t>> pending{{left, right}};
        while (!pending.empty()) {
            auto [a, b] = pending.back();
            pending.pop_back();
            a = root(a);
            b = root(b);
            if (a == b)
                continue;
            if (nodes[a].size < nodes[b].size)
                std::swap(a, b);
            nodes[b].parent = a;
            nodes[a].size += nodes[b].size;
            if (!nodes[a].pointee)
                nodes[a].pointee = nodes[b].pointee;
            else if (nodes[b].pointee)
                pending.emplace_back(*nodes[a].pointee, *nodes[b].pointee);
        }
    };
    const auto target = [&](size_t id) {
        id = root(id);
        if (!nodes[id].pointee) {
            const auto created = node();
            nodes[id].pointee = created;
        }
        return *nodes[id].pointee;
    };
    std::map<std::string, size_t> values, objects;
    for (const auto &name : graph.variables)
        values.emplace(name, node());
    for (const auto &[kind, destination, source] : graph.constraints) {
        const auto dest = values.at(destination);
        switch (kind) {
        case ConstraintKind::address: {
            auto [object, inserted] = objects.try_emplace(source, 0);
            if (inserted)
                object->second = node();
            unify(target(dest), object->second);
            break;
        }
        case ConstraintKind::copy:
            unify(dest, values.at(source));
            break;
        case ConstraintKind::load:
            unify(dest, target(values.at(source)));
            break;
        case ConstraintKind::store:
            unify(target(dest), values.at(source));
            break;
        }
    }
    std::map<size_t, Names> locations;
    for (const auto &[name, index] : objects)
        locations[root(index)].insert(name);
    auto report = object();
    for (const auto &[name, index] : values) {
        const auto pointee = nodes[root(index)].pointee;
        put(report.get(), name, strings(pointee ? locations[root(*pointee)] : Names{}));
    }
    return field("points_to", std::move(report));
}

bool exit_instruction(std::string_view op)
{
    return one_of(op, {"ret", "return", "br", "branch", "jump", "cond_br", "jnz", "switch",
                       "break", "continue", "throw", "panic", "unreachable"});
}

bool plain_pure_instruction(std::string_view op)
{
    return one_of(op, {"const", "constant", "literal", "add", "sub", "mul", "fadd", "fsub", "fmul",
                       "fdiv", "neg", "and", "or", "xor", "not", "shl", "shr", "sar", "eq", "ne",
                       "lt", "le", "gt", "ge", "copy", "mov", "phi", "bitcast", "gep", "select", "nop"});
}

template<class Visitor>
void visit_instructions(Json function, Visitor visit)
{
    for (const auto *block : items(get(function, "blocks"))) {
        const auto body = items(get(block, "instructions"));
        for (size_t i = 0; i < body.size(); ++i)
            visit(body[i], block_name(block), i);
        if (const auto *term = get(block, "terminator"); term && term->kind != MLVM_K_NULL)
            visit(term, block_name(block), body.size());
    }
}

Value effect_summary(Json input, Json payload, std::string_view operation)
{
    struct Effects {
        Names local;
        Names callees;
    };
    std::map<std::string, Effects> effects;
    for (const auto *function : items(get(input, "functions")))
        effects.try_emplace(function_name(function));
    auto details = object();
    for (const auto *function : items(get(input, "functions"))) {
        auto &summary = effects.at(function_name(function));
        auto report = array();
        visit_instructions(function, [&](Json instruction, const auto &block, size_t index) {
            const auto op = opcode(instruction);
            std::string_view effect;
            if (allocation(op)) effect = "allocate";
            else if (one_of(op, {"free", "deallocate", "delete"})) effect = "deallocate";
            else if (op == "fence" || op.starts_with("atomic_") || truth(get(instruction, "volatile")))
                effect = "synchronize";
            else if (op.starts_with("load") || op == "deref") effect = "read";
            else if (op.starts_with("store")) effect = "write";
            else if (one_of(op, {"throw", "panic", "unreachable"})) effect = "may_trap";
            else if (op == "call" || op == "invoke") {
                const auto args = items(either(instruction, "operands", "args"));
                const auto *callee = either(instruction, "callee", "fn");
                const auto target = text(callee ? callee : args.empty() ? nullptr : args.front());
                if (!target.empty() && !target.starts_with("%") && effects.contains(std::string(target))) {
                    summary.callees.emplace(target);
                    effect = "call";
                } else {
                    effect = "unknown";
                }
            } else if (exit_instruction(op) || plain_pure_instruction(op)) effect = "none";
            else effect = "unknown";
            if (effect != "none" && effect != "call")
                summary.local.emplace(effect);
            auto location = site(block, index);
            put(location.get(), "op", string(op));
            put(location.get(), "effect", string(effect));
            push(report.get(), std::move(location));
        });
        put(details.get(), function_name(function), std::move(report));
    }
    std::map<std::string, Names> summaries;
    for (const auto &[function, effect] : effects)
        summaries.emplace(function, effect.local);
    bool changed;
    do {
        changed = false;
        for (const auto &[function, effect] : effects) {
            auto &summary = summaries.at(function);
            const auto previous = summary.size();
            for (const auto &callee : effect.callees)
                join_sets(summary, summaries.at(callee));
            changed |= previous != summary.size();
        }
    } while (changed);
    const auto selected = text(langsys_cfg::argument(payload, "function"));
    if (!selected.empty() && !summaries.contains(std::string(selected)))
        throw std::invalid_argument("unknown function in side-effect query");
    auto functions = object();
    for (const auto &[function, summary] : summaries) {
        if (!selected.empty() && selected != function)
            continue;
        auto report = field("local_effects", strings(effects.at(function).local));
        put(report.get(), "effects", strings(summary));
        put(report.get(), "callees", strings(effects.at(function).callees));
        put(report.get(), "pure", boolean(summary.empty()));
        if (operation == "classify_effects")
            put(report.get(), "instructions", clone(get(details.get(), function)));
        put(functions.get(), function, std::move(report));
    }
    return field("functions", std::move(functions));
}

struct EscapeSummary {
    std::map<std::string, Names> aliases;
    std::map<std::string, Names> reasons;
    std::map<std::string, long long> uses;
    struct Call { std::string argument, callee; size_t position; };
    std::vector<Call> calls;
    std::vector<std::string> params;
    Names allocations;
};

Value language_escape(Json input)
{
    std::map<std::string, EscapeSummary> functions;
    for (const auto *function : items(get(input, "functions"))) {
        auto &summary = functions[function_name(function)];
        for (const auto *parameter : items(get(function, "params")))
            summary.params.emplace_back(text(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter));
        visit_instructions(function, [&](Json instruction, const auto &, size_t) {
            const auto op = opcode(instruction);
            const auto result = result_name(instruction);
            if (allocation(op) && !result.empty())
                summary.allocations.insert(result);
            const auto aliases = one_of(op, {"mov", "copy", "bitcast", "gep", "field_addr", "phi", "select"});
            const auto call = op == "call" || op == "invoke";
            const auto args = items(either(instruction, "operands", "args"));
            const auto *callee = either(instruction, "callee", "fn");
            const size_t first_arg = call && !callee && !args.empty() ? 1 : 0;
            const auto target = text(first_arg ? args.front() : callee);
            const auto *store_pointer = op.starts_with("store") ? either(instruction, "ptr", "address") : nullptr;
            const auto use = [&](Json value, bool alias, std::string_view reason) {
                const std::string id(text(value));
                if (id.empty())
                    return;
                ++summary.uses[id];
                if (alias && !result.empty())
                    summary.aliases[id].insert(result);
                else if (!reason.empty())
                    summary.reasons[id].emplace(reason);
            };
            const auto incoming = items(get(instruction, "incoming"));
            if (op == "phi" && !incoming.empty())
                for (const auto *edge : incoming)
                    use(either(edge, "value", "arg"), true, {});
            for (size_t i = first_arg; i < args.size(); ++i) {
                const auto value = args[i];
                if (call) {
                    use(value, false, {});
                    if (!text(value).empty())
                        summary.calls.push_back({std::string(text(value)), std::string(target), i - first_arg});
                    continue;
                }
                const bool local_use = (i == 0 && op.starts_with("load")) ||
                    one_of(op, {"free", "deallocate", "delete", "eq", "ne", "br", "jump", "cond_br", "branch", "jnz"});
                const bool store_destination = i == 0 && op.starts_with("store") && !store_pointer;
                const bool alias_use = aliases && ((op == "select" && i > 0) || op == "phi" ||
                                                   (op != "select" && i == 0));
                use(value, alias_use, local_use || store_destination ||
                    (op.starts_with("store") && (store_pointer || i > 0)) ||
                    (aliases && !alias_use) ? "" : op);
                if (op.starts_with("store") && !store_pointer && i > 0 && !args.empty() &&
                    !text(value).empty() && !text(args.front()).empty())
                    summary.aliases[std::string(text(value))].insert(std::string(text(args.front())));
            }
            if (op == "return" || op == "ret")
                use(either(instruction, "value", "src"), false, "return");
            if (op.starts_with("load") || op == "deref")
                use(either(instruction, "ptr", "address"), false, {});
            if (op.starts_with("store")) {
                const auto *pointer = store_pointer;
                use(pointer, false, {});
                if (pointer && !text(pointer).empty())
                    for (auto arg : args)
                        if (!text(arg).empty() && text(arg) != text(pointer))
                            summary.aliases[std::string(text(arg))].insert(std::string(text(pointer)));
            }
            if (call && target.starts_with("%"))
                use(first_arg ? args.front() : callee, false, "indirect-callee");
        });
    }
    bool changed;
    do {
        changed = false;
        for (auto &[name, summary] : functions) {
            for (const auto &[source, aliases] : summary.aliases)
                for (const auto &alias : aliases)
                    if (const auto it = summary.reasons.find(alias); it != summary.reasons.end()) {
                        auto &reasons = summary.reasons[source];
                        const auto previous = reasons.size();
                        join_sets(reasons, it->second);
                        changed |= previous != reasons.size();
                    }
            for (const auto &call : summary.calls) {
                const auto target = functions.find(call.callee);
                if (call.callee.starts_with("%") || target == functions.end() ||
                    call.position >= target->second.params.size() ||
                    target->second.reasons.contains(target->second.params[call.position]))
                    changed |= summary.reasons[call.argument].insert("captured-by-call").second;
            }
        }
    } while (changed);
    auto report = object();
    for (const auto &[function, summary] : functions) {
        auto allocations = object(), noescape = array();
        for (const auto &value : summary.allocations) {
            const auto it = summary.reasons.find(value);
            auto fact = field("escapes", boolean(it != summary.reasons.end()));
            put(fact.get(), "storage", string(it == summary.reasons.end() ? "stack-candidate" : "heap-required"));
            const auto uses = summary.uses.find(value);
            put(fact.get(), "direct_uses", integer(uses == summary.uses.end() ? 0 : uses->second));
            put(fact.get(), "reasons", strings(it == summary.reasons.end() ? Names{} : it->second));
            put(allocations.get(), value, std::move(fact));
        }
        for (size_t i = 0; i < summary.params.size(); ++i)
            if (!summary.reasons.contains(summary.params[i]))
                push(noescape.get(), integer(i));
        auto result = field("allocations", std::move(allocations));
        put(result.get(), "noescape_parameter_indices", std::move(noescape));
        put(report.get(), function, std::move(result));
    }
    return field("escape_summary", std::move(report));
}

void require_valid_named_ssa(Json input)
{
    for (const auto *function : items(get(input, "functions")))
        for (const auto *block : items(get(function, "blocks")))
            langsys_cfg::validate_branches(block);
    auto diagnostics = array();
    verify_ssa(input, diagnostics.get());
    verify_phis(input, diagnostics.get());
    if (diagnostics->as.array.len != 0)
        throw std::invalid_argument(std::string(text(get(diagnostics->as.array.items[0], "message"))));
}

template<class Rename>
Value renamed_instruction(Json instruction, const Names &targets, Rename rename)
{
    auto renamed = clone(instruction);
    const auto op = opcode(instruction);
    const auto branch = one_of(op, {"br", "branch", "jump", "cond_br", "jnz", "switch"});
    const auto indirect = one_of(op, {"call", "invoke"});
    const auto argument_key = get(instruction, "operands") ? "operands" : "args";
    if (const auto *arguments = get(instruction, argument_key)) {
        auto values = array();
        size_t ordinal = 0;
        for (auto operand : items(arguments)) {
            const auto preserve = (branch && targets.contains(std::string(text(operand)))) ||
                (indirect && ordinal == 0 && !either(instruction, "callee", "fn") &&
                 !text(operand).starts_with("%"));
            push(values.get(), preserve ? clone(operand) : rename(operand));
            ++ordinal;
        }
        if (get(instruction, "operands") && get(instruction, "args"))
            put(renamed.get(), "args", clone(values.get()));
        put(renamed.get(), argument_key, std::move(values));
    }
    for (const auto key : {"condition", "cond", "ptr", "address"})
        if (const auto *value = get(instruction, key))
            put(renamed.get(), key, rename(value));
    for (const auto key : {"callee", "fn"})
        if (const auto *value = get(instruction, key); text(value).starts_with("%"))
            put(renamed.get(), key, rename(value));
    if (op == "ret" || op == "return")
        for (const auto key : {"value", "src"})
            if (const auto *value = get(instruction, key))
                put(renamed.get(), key, rename(value));
    return renamed;
}

Value build_named_ssa(Value input)
{
    auto inserted = array();
    for (const auto *raw : items(get(input.get(), "functions"))) {
        auto *function = const_cast<mlvm_k_value *>(raw);
        for (const auto *block : items(get(function, "blocks")))
            langsys_cfg::validate_branches(block);
        const auto graph = make_graph(function);
        const auto ordering = reverse_postorder(graph);
        const Names reachable(ordering.begin(), ordering.end());
        if (graph.blocks.size() != reachable.size() || !graph.blocks.at(graph.entry).predecessors.empty())
            throw std::invalid_argument("SSA construction requires reachable blocks and a predecessor-free entry");
        const auto parents = dominators(graph);
        const auto frontiers = dominance_frontiers(graph, parents, reachable);
        auto live = liveness(graph);
        std::map<std::string, Names> declarations;
        std::map<std::string, Json> types;
        std::map<std::string, std::vector<std::string>> versions;
        Names reserved;
        const auto note_definition = [&](const std::string &variable, const std::string &label, Json type) {
            if (variable.empty())
                return;
            declarations[variable].insert(label);
            const auto [it, created] = types.try_emplace(variable, type);
            if (!created && text(it->second) != text(type))
                throw std::invalid_argument("definitions disagree on type of " + variable);
            reserved.insert(variable);
        };
        for (const auto *parameter : items(get(function, "params"))) {
            const std::string name(text(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter));
            if (versions.contains(name))
                throw std::invalid_argument("duplicate function parameter");
            note_definition(name, graph.entry, get(parameter, "type"));
            versions[name].push_back(name);
        }
        for (const auto &[label, block] : graph.blocks) {
            for (const auto *instruction : items(get(block.record, "instructions"))) {
                if (opcode(instruction) == "phi")
                    throw std::invalid_argument("SSA construction expects a CFG before phi insertion");
                note_definition(result_name(instruction), label, either(instruction, "type", "result_type"));
            }
            visit_uses(block, [&](auto name, auto, auto) { reserved.emplace(name); });
            if (const auto *term = get(block.record, "terminator"); !result_name(term).empty())
                throw std::invalid_argument("terminator result definitions are unsupported");
        }

        struct Phi { std::string name; Value incoming; };
        std::map<std::string, std::map<std::string, Phi>> phis;
        size_t serial = 1;
        for (const auto &[variable, definitions] : declarations) {
            Names queued = definitions;
            std::deque<std::string> pending(definitions.begin(), definitions.end());
            while (!pending.empty()) {
                const auto block = pending.front();
                pending.pop_front();
                const auto targets = frontiers.find(block);
                if (targets == frontiers.end())
                    continue;
                for (const auto &label : targets->second) {
                    if (phis[label].contains(variable))
                        continue;
                    const auto live_in = names(get(get(live.get(), label), "live_in"));
                    if (std::ranges::find(live_in, variable) == live_in.end())
                        continue;
                    const auto name = named_ssa::fresh(reserved, variable + ".ssa.", serial);
                    phis[label].emplace(variable, Phi{name, array()});
                    auto info = field("function", string(function_name(function)));
                    put(info.get(), "block", string(label));
                    put(info.get(), "variable", string(variable));
                    put(info.get(), "result", string(name));
                    push(inserted.get(), std::move(info));
                    if (queued.insert(label).second)
                        pending.push_back(label);
                }
            }
        }

        std::map<std::string, Names> children;
        for (const auto &[label, parent] : parents)
            children[parent].insert(label);
        const auto rename = [&](Json value) -> Value {
            if (value && value->kind == MLVM_K_STRING) {
                const auto name = std::string(text(value));
                if (declarations.contains(name)) {
                    const auto &prior = versions[name];
                    if (prior.empty())
                        throw std::invalid_argument("value has no reaching definition: " + name);
                    return string(prior.back());
                }
            }
            return clone(value);
        };
        struct Visit { std::string label; bool enter; };
        std::vector<Visit> traversal{{graph.entry, true}};
        std::map<std::string, Value> rewritten;
        std::map<std::string, std::vector<std::string>> pushes;
        while (!traversal.empty()) {
            const auto [label, enter] = std::move(traversal.back());
            traversal.pop_back();
            if (!enter) {
                for (const auto &variable : pushes.at(label))
                    versions.at(variable).pop_back();
                continue;
            }
            auto &pushed = pushes[label];
            const auto define = [&](const std::string &variable, const std::string &name) {
                pushed.push_back(variable);
                versions[variable].push_back(name);
            };
            const auto &source = graph.blocks.at(label);
            for (const auto &[variable, phi] : phis[label])
                define(variable, phi.name);
            auto block = clone(source.record), instructions = array();
            for (const auto *old : items(get(source.record, "instructions"))) {
                auto instruction = renamed_instruction(old, source.successors, rename);
                if (const auto variable = result_name(old); !variable.empty()) {
                    const auto name = named_ssa::fresh(reserved, variable + ".ssa.", serial);
                    define(variable, name);
                    put(instruction.get(), "result", string(name));
                }
                push(instructions.get(), std::move(instruction));
            }
            put(block.get(), "instructions", std::move(instructions));
            if (const auto *condition = get(source.record, "condition"))
                put(block.get(), "condition", rename(condition));
            if (const auto *term = get(source.record, "terminator"); term && term->kind != MLVM_K_NULL)
                put(block.get(), "terminator", renamed_instruction(term, source.successors, rename));
            for (const auto &target : source.successors)
                for (auto &[variable, phi] : phis[target]) {
                    const auto &prior = versions[variable];
                    if (prior.empty())
                        throw std::invalid_argument("phi input has no reaching definition: " + variable);
                    auto incoming = field("block", string(label));
                    put(incoming.get(), "value", string(prior.back()));
                    push(phi.incoming.get(), std::move(incoming));
                }
            rewritten.emplace(label, std::move(block));
            traversal.push_back({label, false});
            for (const auto &child : children[label])
                traversal.push_back({child, true});
        }

        auto blocks = array();
        for (const auto &label : graph.order) {
            auto &block = rewritten.at(label);
            auto body = array();
            for (auto &[variable, phi] : phis[label]) {
                auto instruction = field("op", string("phi"));
                put(instruction.get(), "result", string(phi.name));
                if (auto *type = types.at(variable))
                    put(instruction.get(), "type", clone(type));
                put(instruction.get(), "incoming", std::move(phi.incoming));
                push(body.get(), std::move(instruction));
            }
            for (const auto *instruction : items(get(block.get(), "instructions")))
                push(body.get(), clone(instruction));
            put(block.get(), "instructions", std::move(body));
            push(blocks.get(), std::move(block));
        }
        put(function, "blocks", std::move(blocks));
    }
    require_valid_named_ssa(input.get());
    auto result = field("module", std::move(input));
    put(result.get(), "inserted_phis", std::move(inserted));
    return result;
}

void remap_phi_edge(mlvm_k_value *block, const std::map<std::string, std::string> &mapping)
{
    auto successors = array();
    const auto substitute = [&](Json target) -> Value {
        const auto it = mapping.find(std::string(text(target)));
        return it == mapping.end() ? clone(target) : string(it->second);
    };
    for (const auto *target : items(get(block, "successors")))
        push(successors.get(), substitute(target));
    put(block, "successors", std::move(successors));
    const auto remap = [&](mlvm_k_value *instruction, bool terminator) {
        const auto op = opcode(instruction);
        if (op == "switch" || op == "invoke" || (terminator && !one_of(op, {"br", "jump", "branch", "cond_br", "jnz"})))
            throw std::invalid_argument("phi elimination supports ordinary direct branch edges");
        if (!one_of(op, {"br", "jump", "branch", "cond_br", "jnz"}))
            return;
        for (const auto *key : {"target", "true_target", "false_target"})
            if (const auto *target = get(instruction, key))
                put(instruction, key, substitute(target));
        const auto *key = get(instruction, "operands") ? "operands" : "args";
        if (const auto *value = get(instruction, key)) {
            auto arguments = array();
            size_t index = 0;
            const bool uses_first_condition = one_of(op, {"branch", "cond_br", "jnz"}) &&
                                               !either(instruction, "condition", "cond") &&
                                               !get(block, "condition");
            for (const auto *operand : items(value)) {
                push(arguments.get(), index == 0 && uses_first_condition ? clone(operand) : substitute(operand));
                ++index;
            }
            put(instruction, key, std::move(arguments));
        }
    };
    if (auto *terminator = get(block, "terminator"); terminator && terminator->kind != MLVM_K_NULL)
        remap(terminator, true);
    for (const auto *instruction : items(get(block, "instructions")))
        remap(const_cast<mlvm_k_value *>(instruction), false);
}

Value eliminate_named_phi(Value input)
{
    require_valid_named_ssa(input.get());
    size_t splits = 0;
    for (const auto *raw : items(get(input.get(), "functions"))) {
        auto *function = const_cast<mlvm_k_value *>(raw);
        const auto graph = make_graph(function);
        Names reserved;
        for (const auto *param : items(get(function, "params")))
            reserved.emplace(text(param->kind == MLVM_K_OBJECT ? get(param, "name") : param));
        std::map<std::pair<std::string, std::string>, std::map<std::string, named_ssa::Copy>> edges;
        for (const auto &label : graph.order) {
            const auto &block = graph.blocks.at(label);
            visit_uses(block, [&](auto name, auto, auto) { reserved.emplace(name); });
            for (const auto *instruction : items(get(block.record, "instructions"))) {
                const auto result = result_name(instruction);
                reserved.insert(result);
                if (opcode(instruction) != "phi")
                    continue;
                const auto incoming = items(get(instruction, "incoming"));
                if (result.empty() || incoming.empty() || label == graph.entry)
                    throw std::invalid_argument("phi elimination requires explicit nonentry phi inputs");
                for (const auto *edge : incoming) {
                    const auto from = name_of(either(edge, "block", "from"));
                    edges[{from, label}].emplace(result, named_ssa::Copy{either(edge, "value", "arg"),
                        either(instruction, "type", "result_type")});
                }
            }
        }
        auto output = array();
        Names labels(graph.order.begin(), graph.order.end());
        std::map<std::string, std::map<std::string, std::string>> branch_targets;
        std::map<std::string, Value> copy_blocks;
        size_t next = 1;
        for (auto &[edge, pending] : edges) {
            const auto &[from, to] = edge;
            const auto label = named_ssa::fresh(labels, "phi.edge.", next);
            branch_targets[from].emplace(to, label);
            auto block = synthetic_block(label, to, "phi-edge");
            auto jump = field("op", string("jump"));
            put(jump.get(), "target", string(to));
            put(block.get(), "terminator", std::move(jump));
            put(block.get(), "instructions", named_ssa::resolve_copies(std::move(pending), reserved));
            copy_blocks.emplace(label, std::move(block));
            ++splits;
        }
        for (const auto &label : graph.order) {
            const auto &original = graph.blocks.at(label);
            auto block = clone(original.record), body = array();
            for (const auto *instruction : items(get(original.record, "instructions")))
                if (opcode(instruction) != "phi")
                    push(body.get(), clone(instruction));
            put(block.get(), "instructions", std::move(body));
            if (const auto targets = branch_targets.find(label); targets != branch_targets.end())
                remap_phi_edge(block.get(), targets->second);
            push(output.get(), std::move(block));
        }
        for (auto &[label, block] : copy_blocks)
            push(output.get(), std::move(block));
        put(function, "blocks", std::move(output));
        const auto updated = make_graph(function);
        for (const auto &[label, block] : updated.blocks)
            put(const_cast<mlvm_k_value *>(block.record), "predecessors", strings(block.predecessors));
    }
    auto result = field("module", std::move(input));
    put(result.get(), "split_edges", integer(splits));
    return result;
}

Value promote_slots(Value input, const std::map<std::string, Names> *only = nullptr)
{
    auto promoted = array();
    for (const auto *raw : items(get(input.get(), "functions"))) {
        auto *function = const_cast<mlvm_k_value *>(raw);
        const auto graph = make_graph(function);
        const auto selected = only ? only->find(function_name(function)) : std::map<std::string, Names>::const_iterator{};
        if (only && selected == only->end())
            continue;
        struct Slot {
            std::string type, variable;
            size_t definitions = 0;
        };
        std::map<std::string, Slot> slots;
        Names reserved;
        for (const auto *param : items(get(function, "params")))
            reserved.emplace(text(param->kind == MLVM_K_OBJECT ? get(param, "name") : param));
        visit_instructions(function, [&](Json instruction, const auto &, auto) {
            const auto result = result_name(instruction);
            if (result.empty())
                return;
            reserved.insert(result);
            const auto type = text(get(instruction, "slot_type"));
            if (opcode(instruction) == "alloca" && one_of(type, {"i64", "f64", "bool"}) &&
                (!only || selected->second.contains(result)) &&
                !truth(get(instruction, "volatile")) && !truth(get(instruction, "atomic")))
                slots.try_emplace(result, Slot{std::string(type), {}, 0});
        });
        for (const auto &[label, block] : graph.blocks) {
            const auto body = items(get(block.record, "instructions"));
            visit_uses(block, [&](auto value, auto ordinal, auto) {
                reserved.emplace(value);
                const auto slot = slots.find(std::string(value));
                if (slot == slots.end())
                    return;
                const auto *instruction = ordinal < body.size() ? body[ordinal] : get(block.record, "terminator");
                const auto op = opcode(instruction);
                const auto operands = items(either(instruction, "operands", "args"));
                const auto type = text(either(instruction, "type", "result_type"));
                const bool direct_load = op == "load" && operands.size() == 1 && !result_name(instruction).empty();
                const bool direct_store = op == "store" && operands.size() == 2 &&
                    text(operands[1]) != value && result_name(instruction).empty();
                if ((!direct_load && !direct_store) || text(operands.front()) != value ||
                    type != slot->second.type || truth(get(instruction, "volatile")) || truth(get(instruction, "atomic")) ||
                    truth(get(instruction, "ptr")) || truth(get(instruction, "address")))
                    slots.erase(slot);
            });
        }
        bool existing_phi = false;
        visit_instructions(function, [&](Json instruction, const auto &, auto) {
            if (auto slot = slots.find(result_name(instruction)); slot != slots.end())
                ++slot->second.definitions;
            existing_phi |= opcode(instruction) == "phi";
        });
        std::erase_if(slots, [](const auto &entry) { return entry.second.definitions != 1; });
        if (slots.empty())
            continue;
        if (existing_phi)
            throw std::invalid_argument("memory promotion expects CFG before SSA construction");
        size_t next = 1;
        for (auto &[slot, info] : slots) {
            info.variable = named_ssa::fresh(reserved, slot + ".slot.", next);
            auto report = field("function", string(function_name(function)));
            put(report.get(), "slot", string(slot));
            push(promoted.get(), std::move(report));
        }
        for (const auto &[label, block] : graph.blocks) {
            auto body = array();
            for (const auto *instruction : items(get(block.record, "instructions"))) {
                const auto destination = result_name(instruction);
                if (slots.contains(destination))
                    continue;
                const auto op = opcode(instruction);
                const auto operands = items(either(instruction, "operands", "args"));
                const auto slot = operands.empty() ? slots.end() : slots.find(std::string(text(operands.front())));
                if (slot != slots.end() && (op == "load" || op == "store")) {
                    if (op == "store") {
                        push(body.get(), named_ssa::copy(slot->second.variable, operands[1],
                                                       either(instruction, "type", "result_type")));
                    } else {
                        const auto source = string(slot->second.variable);
                        push(body.get(), named_ssa::copy(destination, source.get(),
                                                       either(instruction, "type", "result_type")));
                    }
                } else {
                    push(body.get(), clone(instruction));
                }
            }
            put(const_cast<mlvm_k_value *>(block.record), "instructions", std::move(body));
        }
    }

    Value result;
    if (promoted->as.array.len != 0) {
        result = build_named_ssa(std::move(input));
    } else {
        result = field("module", std::move(input));
    }
    put(result.get(), "promoted_slots", std::move(promoted));
    return result;
}

Value replace_aggregates(Value input, std::string_view operation)
{
    require_valid_named_ssa(input.get());
    auto replacements = array();
    const bool analyze_only = operation == "find_aggregate_alloca";
    std::map<std::string, Names> generated;
    for (const auto *raw : items(get(input.get(), "functions"))) {
        auto *function = const_cast<mlvm_k_value *>(raw);
        struct Aggregate {
            std::vector<std::string> types;
            std::map<size_t, std::string> scalars;
            bool eligible = true;
        };
        Names reserved;
        for (const auto *param : items(get(function, "params")))
            reserved.emplace(text(param->kind == MLVM_K_OBJECT ? get(param, "name") : param));
        std::map<std::string, Aggregate> aggregates;
        const auto graph = make_graph(function);
        visit_instructions(function, [&](Json instruction, const auto &, auto) {
            const auto result = result_name(instruction);
            if (result.empty())
                return;
            reserved.insert(result);
            const auto *fields = get(instruction, "field_types");
            if (opcode(instruction) != "alloca" || !fields)
                return;
            const auto types = items(langsys_cfg::require_array(fields, "aggregate field_types"));
            if (types.empty())
                throw std::invalid_argument("aggregate must declare at least one field");
            auto &aggregate = aggregates[result];
            for (const auto *type : types) {
                const auto kind = langsys_cfg::required_name(type, "aggregate field type");
                aggregate.types.emplace_back(kind);
                aggregate.eligible &= one_of(kind, {"i64", "f64", "bool"});
            }
            if (!operands(instruction).empty() || truth(get(instruction, "volatile")) ||
                truth(get(instruction, "atomic")))
                aggregate.eligible = false;
        });
        struct Address { std::string base; size_t index; };
        std::map<std::string, Address> pointers;
        for (const auto &[label, block] : graph.blocks) {
            const auto body = items(get(block.record, "instructions"));
            visit_uses(block, [&](auto value, auto ordinal, auto) {
                reserved.emplace(value);
                const auto aggregate = aggregates.find(std::string(value));
                if (aggregate == aggregates.end())
                    return;
                const auto *instruction = ordinal < body.size() ? body[ordinal] : nullptr;
                const auto args = items(either(instruction, "operands", "args"));
                const auto address = result_name(instruction);
                if (opcode(instruction) != "field_addr" || args.size() != 2 || text(args[0]) != value ||
                    args[1]->kind != MLVM_K_INTEGER || args[1]->as.integer < 0 ||
                    static_cast<unsigned long long>(args[1]->as.integer) >= aggregate->second.types.size() ||
                    address.empty()) {
                    aggregate->second.eligible = false;
                    return;
                }
                pointers.try_emplace(address, Address{std::string(value), size_t(args[1]->as.integer)});
            });
        }
        for (const auto &[label, block] : graph.blocks) {
            const auto body = items(get(block.record, "instructions"));
            visit_uses(block, [&](auto value, auto ordinal, auto) {
                const auto pointer = pointers.find(std::string(value));
                if (pointer == pointers.end())
                    return;
                auto &aggregate = aggregates.at(pointer->second.base);
                const auto *instruction = ordinal < body.size() ? body[ordinal] : nullptr;
            const auto code = opcode(instruction);
            const auto args = items(either(instruction, "operands", "args"));
                const auto type = text(either(instruction, "type", "result_type"));
                const bool direct_load = code == "load" && args.size() == 1 && !result_name(instruction).empty();
                const bool direct_store = code == "store" && args.size() == 2 && text(args[1]) != value &&
                                          result_name(instruction).empty();
                if ((!direct_load && !direct_store) || text(args[0]) != value ||
                    type != aggregate.types[pointer->second.index] ||
                    truth(get(instruction, "volatile")) || truth(get(instruction, "atomic")) ||
                    get(instruction, "ptr") || get(instruction, "address"))
                    aggregate.eligible = false;
            });
        }

        size_t next = 1;
        std::map<std::string, std::string> access;
        for (const auto &[pointer, location] : pointers) {
            auto &aggregate = aggregates.at(location.base);
            if (!aggregate.eligible)
                continue;
            const auto [it, inserted] = aggregate.scalars.try_emplace(location.index);
            if (inserted) {
                it->second = named_ssa::fresh(reserved, location.base + ".field.", next);
                generated[function_name(function)].insert(it->second);
            }
            access.emplace(pointer, it->second);
        }
        for (const auto &[name, aggregate] : aggregates) {
            if (!aggregate.eligible)
                continue;
            auto report = field("function", string(function_name(function)));
            put(report.get(), "allocation", string(name));
            put(report.get(), "fields", integer(aggregate.types.size()));
            put(report.get(), "scalar_slots", integer(aggregate.scalars.size()));
            push(replacements.get(), std::move(report));
        }
        if (analyze_only)
            continue;
        for (const auto &[label, block] : graph.blocks) {
            auto body = array();
            for (const auto *instruction : items(get(block.record, "instructions"))) {
                const auto dest = result_name(instruction);
                const auto allocation = aggregates.find(dest);
                if (allocation != aggregates.end() && allocation->second.eligible) {
                    for (const auto &[index, name] : allocation->second.scalars) {
                        auto slot = field("op", string("alloca"));
                        put(slot.get(), "result", string(name));
                        put(slot.get(), "slot_type", string(allocation->second.types[index]));
                        if (const auto *origin = get(instruction, "origin"))
                            put(slot.get(), "origin", clone(origin));
                        push(body.get(), std::move(slot));
                    }
                    continue;
                }
                if (opcode(instruction) == "field_addr" && access.contains(dest))
                    continue;
                auto updated = renamed_instruction(instruction, block.successors, [&](Json value) {
                    const auto address = access.find(std::string(text(value)));
                    return address == access.end() ? clone(value) : string(address->second);
                });
                push(body.get(), std::move(updated));
            }
            put(const_cast<mlvm_k_value *>(block.record), "instructions", std::move(body));
        }
    }

    auto result = field("aggregate_allocations", std::move(replacements));
    if (!analyze_only) {
        require_valid_named_ssa(input.get());
        if (operation == "promote_fields") {
            auto promotion = promote_slots(std::move(input), &generated);
            put(result.get(), "module", clone(get(promotion.get(), "module")));
            put(result.get(), "promoted_slots", clone(get(promotion.get(), "promoted_slots")));
        } else {
            put(result.get(), "module", std::move(input));
        }
    }
    return result;
}

Value region_plan(Json input, Json payload, std::string_view operation)
{
    const auto *requested = langsys_cfg::argument(payload, "scopes");
    if (requested && requested->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("scopes must map function names to arrays of region scopes");
    auto plan = object();
    for (const auto *function : items(get(input, "functions"))) {
        const auto graph = make_graph(function);
        const auto name = function_name(function);
        const auto ordered = reverse_postorder(graph);
        const auto idom = dominators(graph);
        const auto live = liveness(graph);
        const Names reachable(ordered.begin(), ordered.end());
        struct Scope {
            std::string entry;
            Names blocks;
            std::vector<std::pair<std::string, std::string>> exits;
        };
        std::map<std::string, Scope> scopes;
        scopes.emplace("function", Scope{graph.entry, reachable, {}});
        if (const auto *explicit_scopes = get(requested, name))
            for (const auto *record : items(langsys_cfg::require_array(explicit_scopes, "function scopes"))) {
                const auto label = langsys_cfg::required_name(get(record, "name"), "region name");
                const auto entry = langsys_cfg::required_name(get(record, "entry"), "region entry");
                auto body = names(langsys_cfg::require_array(get(record, "blocks"), "region blocks"));
                if (!scopes.emplace(label, Scope{std::string(entry), Names(body.begin(), body.end()), {}}).second)
                    throw std::invalid_argument("duplicate region name");
            }
        std::map<std::string, std::string> aliases;
        for (auto &[label, scope] : scopes) {
            if (!scope.blocks.contains(scope.entry))
                throw std::invalid_argument("region must contain its entry");
            for (const auto &block : scope.blocks) {
                if (!reachable.contains(block) || !dominates(idom, scope.entry, block))
                    throw std::invalid_argument("region block is unreachable or not dominated by region entry");
                const auto &edges = graph.blocks.at(block);
                for (const auto &predecessor : edges.predecessors)
                    if (block != scope.entry && reachable.contains(predecessor) && !scope.blocks.contains(predecessor))
                        throw std::invalid_argument("region has an entry edge that bypasses its declared entry");
                for (const auto &target : edges.successors)
                    if (!scope.blocks.contains(target))
                        scope.exits.emplace_back(block, target);
                if (edges.successors.empty())
                    scope.exits.emplace_back(block, std::string{});
            }
            if (operation == "coalesce_regions") {
                for (const auto &[prior, other] : scopes) {
                    if (prior == label)
                        break;
                    if (scope.entry == other.entry && scope.blocks == other.blocks) {
                        aliases.emplace(label, prior);
                        break;
                    }
                }
            }
        }
        auto assignments = object();
        Names used_scopes;
        visit_instructions(function, [&](Json instruction, const auto &block, size_t) {
            const auto result = result_name(instruction);
            const auto *marked = get(instruction, "region_eligible");
            if (!allocation(opcode(instruction)) || result.empty() || !marked)
                return;
            if (marked->kind != MLVM_K_BOOL)
                throw std::invalid_argument("region_eligible must be a bool");
            if (!marked->as.boolean || !reachable.contains(block))
                return;
            Names use_blocks;
            bool direct_only = true;
            for (const auto &[label, node] : graph.blocks) {
                if (!reachable.contains(label))
                    continue;
                const auto insns = items(get(node.record, "instructions"));
                visit_uses(node, [&](auto value, auto ordinal, auto) {
                    if (value != result)
                        return;
                    use_blocks.insert(label);
                    const auto *use = ordinal < insns.size() ? insns[ordinal] : nullptr;
                    const auto args = operands(use);
                    direct_only &= one_of(opcode(use), {"load", "store"}) && !args.empty() &&
                                   args.front() == result && (args.size() == 1 || args[1] != result);
                });
            }
            if (!direct_only)
                return;
            const std::string *best = nullptr;
            const Scope *candidate = nullptr;
            for (const auto &[label, scope] : scopes) {
                if (aliases.contains(label) || !scope.blocks.contains(block) ||
                    !std::ranges::includes(scope.blocks, use_blocks))
                    continue;
                const bool outside = std::ranges::any_of(scope.exits, [&](const auto &edge) {
                    const auto live_in = names(get(get(live.get(), edge.second), "live_in"));
                    return std::ranges::find(live_in, result) != live_in.end();
                });
                if (!outside && (!candidate || scope.blocks.size() < candidate->blocks.size())) {
                    best = &label;
                    candidate = &scope;
                }
            }
            if (best) {
                put(assignments.get(), result, string(*best));
                used_scopes.insert(*best);
            }
        });
        auto regions = object(), actions = array(), merged = object();
        for (const auto &[label, scope] : scopes) {
            if (const auto alias = aliases.find(label); alias != aliases.end()) {
                put(merged.get(), label, string(alias->second));
                continue;
            }
            auto region = field("entry", string(scope.entry));
            put(region.get(), "blocks", strings(scope.blocks));
            auto exits = array();
            for (const auto &[from, to] : scope.exits) {
                auto edge = field("from", string(from));
                put(edge.get(), "to", to.empty() ? clone(nullptr) : string(to));
                push(exits.get(), clone(edge.get()));
                if (operation == "insert_region_exit" && used_scopes.contains(label)) {
                    put(edge.get(), "op", string("release_region"));
                    put(edge.get(), "region", string(label));
                    push(actions.get(), std::move(edge));
                }
            }
            put(region.get(), "exits", std::move(exits));
            put(regions.get(), label, std::move(region));
        }
        auto report = field("regions", std::move(regions));
        put(report.get(), "assignments", std::move(assignments));
        put(report.get(), "release_actions", std::move(actions));
        put(report.get(), "merged_regions", std::move(merged));
        put(plan.get(), name, std::move(report));
    }
    return field("region_plan", std::move(plan));
}

Value language_analysis(std::string_view kernel, std::string_view operation, Json payload)
{
    if (kernel == "langsys.polyhedral.polly_bridge")
        return polly_status(payload);
    if (kernel == "langsys.memory.layout")
        return memory_catalog::layout(operation, payload);
    if (kernel == "langsys.memory.allocator")
        return memory_catalog::allocator(operation, payload);
    if (kernel == "langsys.memory.gc_barrier" || kernel == "langsys.memory.sanitizer")
        return memory_catalog::instrument(kernel, operation, payload);
    if (kernel == "langsys.memory.borrow_checker" || kernel == "langsys.validator.ownership" ||
        (kernel == "langsys.memory.lifetime" && operation == "check_use_after_free"))
        return memory_catalog::ownership(payload);
    if (kernel == "langsys.memory.lifetime" && one_of(operation, {"place_drops", "extend_lifetime"}))
        return memory_catalog::lifetime(operation, payload);
    if (kernel == "langsys.ir.phi_elimination") {
        if (operation == "resolve_parallel_copy")
            return named_ssa::resolve_copy_request(langsys_cfg::argument(payload, "copies"));
        return eliminate_named_phi(langsys_cfg::validated_module(data(payload)));
    }
    if (kernel == "langsys.ir.ssa_builder")
        return build_named_ssa(langsys_cfg::validated_module(data(payload)));
    if (kernel == "langsys.ir.mem2reg")
        return promote_slots(langsys_cfg::validated_module(data(payload)));
    if (kernel == "langsys.optimization.scalar_replacement_of_aggregates" ||
        kernel == "langsys.transformer.scalar_replacement")
        return replace_aggregates(langsys_cfg::validated_module(data(payload)), operation);
    if (kernel == "langsys.memory.region") {
        auto input = langsys_cfg::validated_module(data(payload));
        require_valid_named_ssa(input.get());
        return region_plan(input.get(), payload, operation);
    }
    constexpr std::string_view cfg_kernels[] = {
        "langsys.ir.def_use_graph", "langsys.ir.dominator_tree", "langsys.ir.loop_nest",
        "langsys.validator.initialization", "langsys.validator.reachability",
        "langsys.validator.ir_invariants", "langsys.memory.lifetime",
        "langsys.analyzer.points_to", "langsys.analyzer.escape_analysis", "langsys.analyzer.side_effect",
        "langsys.memory.escape_tracking",
    };
    if (std::ranges::find(cfg_kernels, kernel) == std::end(cfg_kernels))
        return {};
    if (kernel == "langsys.memory.escape_tracking" && operation == "summarize")
        return {};
    if (kernel == "langsys.memory.lifetime" && operation != "compute_liveness")
        return {};
    auto input = langsys_cfg::validated_module(data(payload));
    if (kernel == "langsys.analyzer.side_effect") {
        require_valid_named_ssa(input.get());
        return effect_summary(input.get(), payload, operation);
    }
    if (kernel == "langsys.analyzer.escape_analysis" || kernel == "langsys.memory.escape_tracking") {
        require_valid_named_ssa(input.get());
        return language_escape(input.get());
    }
    if (kernel == "langsys.ir.def_use_graph")
        return def_use_graph(input.get(), operation == "track_uses" ? langsys_cfg::argument(payload, "value") : nullptr);
    if (kernel == "langsys.ir.dominator_tree" || kernel == "langsys.ir.loop_nest") {
        auto result = kernel == "langsys.ir.dominator_tree"
            ? dominance(operation, input.get(), payload)
            : loop_nest(operation == "nest_loops" ? "build_loop_forest" : operation, input.get());
        if (!result)
            return {};
        // The existing ILKERN wrappers append a dependency placeholder.
        auto report = object();
        for (size_t i = 0; i < result->as.object.len; ++i)
            if (std::string_view(result->as.object.keys[i]) != "langsys")
                put(report.get(), result->as.object.keys[i], clone(result->as.object.values[i]));
        return report;
    }
    if (kernel == "langsys.validator.reachability")
        return reachability_report(input.get(), operation);
    if (kernel == "langsys.validator.initialization")
        return definite_initialization(input.get(), operation);
    if (kernel == "langsys.memory.lifetime") {
        auto result = object();
        for (const auto *function : items(get(input.get(), "functions")))
            put(result.get(), function_name(function), liveness(make_graph(function)));
        return field("liveness", std::move(result));
    }
    if (kernel == "langsys.analyzer.points_to") {
        require_valid_named_ssa(input.get());
        if (operation == "build_constraint_graph")
            return alias_points_to(operation, input.get(), payload);
        auto graph = constraint_graph(input.get());
        if (operation == "steensgaard_analysis")
            return unified_points_to(graph);
        auto solution = solve_points_to(graph);
        for (const auto &variable : graph.variables)
            solution.locations.try_emplace(variable);
        if (operation == "query_points_to") {
            const auto name = langsys_cfg::required_name(langsys_cfg::argument(payload, "value"), "value");
            const auto qualified = solution.resolve(std::string(name));
            if (!graph.variables.contains(qualified))
                throw std::invalid_argument("unknown or ambiguous points-to value: " + std::string(name));
            auto result = field("value", string(qualified));
            put(result.get(), "points_to", strings(solution.locations[qualified]));
            return result;
        }
        auto report = object();
        for (const auto &variable : graph.variables)
            put(report.get(), variable, strings(solution.locations[variable]));
        return field("points_to", std::move(report));
    }
    if (operation == "check_dominator_tree") {
        auto claimed = langsys_cfg::argument(payload, "dominators");
        return check_dominator_tree(input.get(), claimed ? claimed : langsys_cfg::argument(payload, "idom"));
    }
    auto diagnostics = array();
    if (operation != "check_phi_consistency")
        verify_ssa(input.get(), diagnostics.get());
    if (operation != "check_def_use_wellformedness")
        verify_phis(input.get(), diagnostics.get());
    auto result = field("valid", boolean(diagnostics->as.array.len == 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

} // namespace

Value analysis(std::string_view kernel, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    auto input = data(payload);
    if (kernel.starts_with("langsys."))
        return language_analysis(kernel, operation, payload);
    if (kernel == "ilkern.graphs.dominance")
        return dominance(operation, input, payload);
    if (kernel == "ilkern.graphs.loop_nest")
        return loop_nest(operation, input);
    if (kernel == "ilkern.graphs.sea_of_nodes")
        return sea_of_nodes(operation, input);
    if (kernel == "ilkern.verify.ir_verifier")
        return verify(operation, input);
    if (kernel == "ilkern.analysis.taint_flow")
        return taint_flow(operation, input, payload);
    if (kernel == "ilkern.analysis.escape_nullability")
        return escape_nullability(operation, input);
    if (kernel == "ilkern.analysis.dataflow_facts")
        return dataflow(operation, input);
    if (kernel == "ilkern.analysis.alias_points_to")
        return alias_points_to(operation, input, payload);
    return {};
}

} // namespace mlvm::ilkern::detail
