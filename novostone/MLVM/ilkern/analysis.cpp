#include "detail.hpp"

#include "../analyzer/dataflow.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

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
            std::map<std::string, Names> frontiers;
            for (const auto &[label, block] : graph.blocks) {
                if (!reachable.contains(label))
                    continue;
                auto stop = parents.find(label);
                for (auto predecessor : block.predecessors) {
                    if (!reachable.contains(predecessor))
                        continue;
                    while (stop == parents.end() || predecessor != stop->second) {
                        frontiers[predecessor].insert(label);
                        auto parent = parents.find(predecessor);
                        if (parent == parents.end())
                            break;
                        predecessor = parent->second;
                    }
                }
            }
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
    if (one_of(value, {"null", "nullptr", "true", "false", "none", "nil", "undef"}))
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
                for (const auto &operand : operands(instruction))
                    if (!(branch && cfg_block.successors.contains(operand)))
                        use(operand, &label, ordinal);
                if (condition && branch)
                    use(repr(condition), &label, ordinal);
                if (auto value = either(instruction, "value", "src"); value && one_of(op, {"ret", "return"}))
                    use(repr(value), &label, ordinal);
            };
            const auto body = items(get(block, "instructions"));
            for (size_t ordinal = 0; ordinal < body.size(); ++ordinal) {
                const auto instruction = body[ordinal];
                if (opcode(instruction) != "phi") {
                    check_operands(instruction, ordinal);
                    continue;
                }
                const auto incoming = items(get(instruction, "incoming"));
                // Legacy positional phi operands do not identify their edge.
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
            auto variable = qualify(repr(parameter));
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

} // namespace

Value analysis(std::string_view kernel, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    auto input = data(payload);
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
