#include "detail.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace mlvm::bekern::detail {
namespace machine {

std::string value_string(const mlvm_k_value *value)
{
    if (!value || value->kind == MLVM_K_NULL)
        return "None";
    switch (value->kind) {
    case MLVM_K_STRING:
        return value->as.string;
    case MLVM_K_BOOL:
        return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER:
        return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        char buffer[64];
        const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value->as.number);
        std::string result(buffer, converted.ptr);
        if (std::isfinite(value->as.number) && result.find_first_of(".e") == std::string::npos)
            result += ".0";
        return result;
    }
    case MLVM_K_ARRAY:
    case MLVM_K_OBJECT: {
        const bool mapping = value->kind == MLVM_K_OBJECT;
        std::string result = mapping ? "{" : "[";
        const auto repr = [](const mlvm_k_value *item) {
            if (item->kind != MLVM_K_STRING)
                return value_string(item);
            const std::string_view input = item->as.string;
            const char quote = input.find('\'') != input.npos && input.find('"') == input.npos
                ? '"' : '\'';
            std::string output(1, quote);
            for (char c : input) {
                if (c == quote || c == '\\')
                    output += '\\';
                switch (c) {
                case '\n': output += "\\n"; break;
                case '\r': output += "\\r"; break;
                case '\t': output += "\\t"; break;
                default: output += c;
                }
            }
            return output + quote;
        };
        const auto length = mapping ? value->as.object.len : value->as.array.len;
        for (size_t i = 0; i < length; ++i) {
            if (i)
                result += ", ";
            if (mapping) {
                mlvm_k_value key{};
                key.kind = MLVM_K_STRING;
                key.as.string = value->as.object.keys[i];
                result += repr(&key) + ": " + repr(value->as.object.values[i]);
            } else {
                result += repr(value->as.array.items[i]);
            }
        }
        return result + (mapping ? '}' : ']');
    }
    default:
        return "None";
    }
}

const mlvm_k_value *field(const mlvm_k_value *value, std::string_view key,
                          std::string_view alternate)
{
    if (const auto *primary = get(value, key))
        return primary;
    return get(value, alternate);
}

std::vector<const mlvm_k_value *> sequence(const mlvm_k_value *value, std::string_view key)
{
    if (!value)
        return {};
    if (value->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("'" + std::string(key) + "' must be a sequence");
    return items(value);
}

std::vector<const mlvm_k_value *> instructions(const mlvm_k_value *payload)
{
    for (const auto key : {"instructions", "ops", "machine_ir", "ir"})
        if (const auto *value = get(payload, key))
            return sequence(value, key);
    return {};
}

bool truth(const mlvm_k_value *value)
{
    if (!value)
        return false;
    switch (value->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_BOOL: return value->as.boolean;
    case MLVM_K_STRING: return *value->as.string;
    case MLVM_K_INTEGER: return value->as.integer != 0;
    case MLVM_K_NUMBER: return value->as.number != 0;
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    }
    return false;
}

long long as_integer(const mlvm_k_value *value, long long fallback)
{
    if (!value)
        return fallback;
    if (value->kind == MLVM_K_INTEGER)
        return value->as.integer;
    if (value->kind == MLVM_K_BOOL)
        return value->as.boolean;
    if (value->kind == MLVM_K_NUMBER &&
        value->as.number >= -0x1p63 && value->as.number < 0x1p63)
        return static_cast<long long>(value->as.number);
    if (value->kind == MLVM_K_STRING) {
        const std::string source(value->as.string);
        size_t end = 0;
        const auto result = std::stoll(source, &end, 10);
        if (source.find_first_not_of(" \t\r\n\v\f", end) == std::string::npos)
            return result;
    }
    throw std::invalid_argument("expected an integer");
}

std::string opcode(const mlvm_k_value *instruction)
{
    if (instruction->kind == MLVM_K_STRING) {
        std::istringstream input(instruction->as.string);
        std::string op;
        input >> op;
        return op;
    }
    if (instruction->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("instructions must contain strings or objects");
    if (const auto *op = field(instruction, "opcode", "op"))
        return value_string(op);
    if (const auto *name = get(instruction, "name"))
        return value_string(name);
    return {};
}

static std::optional<std::string> operand_name(std::string_view name)
{
    if (name.starts_with("%") || name.starts_with("v") || name.starts_with("tmp") ||
        name.starts_with("r") || name.starts_with("x"))
        return std::string(name);
    return std::nullopt;
}

static std::optional<std::string> operand_name(const mlvm_k_value *operand)
{
    if (operand->kind == MLVM_K_OBJECT) {
        for (const auto key : {"value", "name", "virtual", "reg"}) {
            const auto *candidate = get(operand, key);
            if (candidate && candidate->kind == MLVM_K_STRING)
                return candidate->as.string;
        }
    }
    return operand_name(text(operand));
}

static std::set<std::string> explicit_names(const mlvm_k_value *value)
{
    std::set<std::string> names;
    if (!value || value->kind == MLVM_K_NULL)
        return names;
    if (value->kind == MLVM_K_STRING)
        names.insert(value->as.string);
    else if (value->kind == MLVM_K_OBJECT)
        for (size_t i = 0; i < value->as.object.len; ++i)
            names.insert(value->as.object.keys[i]);
    else
        for (const auto *item : sequence(value, "uses/defs"))
            if (item->kind != MLVM_K_NULL)
                names.insert(value_string(item));
    return names;
}

std::pair<std::set<std::string>, std::set<std::string>> uses_defs(const mlvm_k_value *instruction)
{
    const auto op = opcode(instruction);
    auto defs = explicit_names(field(instruction, "def", "defs"));
    auto uses = explicit_names(field(instruction, "use", "uses"));
    std::vector<std::optional<std::string>> arguments;
    const auto add_string_operand = [&](std::string_view operand) {
        arguments.push_back(operand_name(operand));
    };
    if (instruction->kind == MLVM_K_STRING) {
        std::istringstream input(instruction->as.string);
        std::string argument;
        input >> argument;
        while (input >> argument)
            add_string_operand(argument);
    } else if (const auto *args = field(instruction, "args", "operands")) {
        if (args->kind == MLVM_K_STRING) {
            for (char c : text(args))
                add_string_operand(std::string_view(&c, 1));
        } else if (args->kind == MLVM_K_OBJECT) {
            for (size_t i = 0; i < args->as.object.len; ++i)
                add_string_operand(args->as.object.keys[i]);
        } else {
            for (const auto *arg : sequence(args, "args/operands"))
                arguments.push_back(operand_name(arg));
        }
    }
    size_t first_use = 0;
    if (defs.empty() && !arguments.empty() && arguments.front() && !arguments.front()->empty()) {
        const auto *result = get(instruction, "result");
        if ((result && result->kind != MLVM_K_NULL) || op.starts_with("mov") ||
            op.starts_with("copy") || op.starts_with("add") || op.starts_with("sub") ||
            op.starts_with("mul") || op.starts_with("load") || op.starts_with("const")) {
            defs.insert(*arguments.front());
            first_use = 1;
        }
    }
    for (size_t i = first_use; i < arguments.size(); ++i)
        if (arguments[i] && !defs.contains(*arguments[i]))
            uses.insert(*arguments[i]);
    return {std::move(uses), std::move(defs)};
}

Value utility(std::string_view operation, const mlvm_k_value *payload)
{
    if (operation != "validate_input" && operation != "normalize" && operation != "summarize")
        return {};
    const auto *input = field(payload, "instructions", "machine_ir");
    if (input && input->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("instructions must be a list");
    const auto entries = items(input);
    auto result = object();
    if (operation == "validate_input") {
        put(result.get(), "valid", boolean(true));
        put(result.get(), "count", integer(entries.size()));
    } else if (operation == "normalize") {
        bool changed = false;
        auto output = array();
        for (const auto *entry : entries) {
            const bool mapping = entry->kind == MLVM_K_OBJECT;
            auto item = mapping ? clone(entry) : object();
            if (!get(item.get(), "opcode")) {
                changed = true;
                const auto *op = get(entry, "op");
                put(item.get(), "opcode", mapping && op ? clone(op) :
                    string(mapping ? "nop" : value_string(entry)));
            }
            push(output.get(), std::move(item));
        }
        put(result.get(), "instructions", std::move(output));
        put(result.get(), "changed", boolean(changed));
    } else {
        std::set<std::string> opcodes;
        for (const auto *entry : entries)
            if (entry->kind == MLVM_K_OBJECT) {
                const auto *op = field(entry, "opcode", "op");
                opcodes.insert(op ? value_string(op) : "");
            }
        auto unique = array();
        for (const auto &op : opcodes)
            push(unique.get(), string(op));
        put(result.get(), "count", integer(entries.size()));
        put(result.get(), "opcodes", std::move(unique));
        put(result.get(), "unique", integer(opcodes.size()));
    }
    return result;
}

} // namespace machine

namespace {

using namespace machine;

struct LiveInterval {
    std::string name;
    long long start;
    long long end;
    std::vector<long long> uses;
};

std::vector<Value> live_intervals(const std::vector<const mlvm_k_value *> &input)
{
    std::map<std::string, size_t> by_name;
    std::vector<LiveInterval> ranges;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto position = static_cast<long long>(i);
        const auto [uses, defs] = uses_defs(input[i]);
        auto names = defs;
        names.insert(uses.begin(), uses.end());
        for (const auto &name : names) {
            const auto [where, inserted] = by_name.try_emplace(name, ranges.size());
            if (inserted)
                ranges.push_back({name, position, position, {}});
            auto &range = ranges[where->second];
            range.end = position;
            if (uses.contains(name))
                range.uses.push_back(position);
        }
    }
    std::vector<Value> result;
    for (const auto &range : ranges) {
        auto item = object();
        auto uses = array();
        for (auto position : range.uses)
            push(uses.get(), integer(position));
        put(item.get(), "name", string(range.name));
        put(item.get(), "start", integer(range.start));
        put(item.get(), "end", integer(range.end));
        put(item.get(), "uses", std::move(uses));
        result.push_back(std::move(item));
    }
    return result;
}

std::vector<Value> interval_list(const mlvm_k_value *payload)
{
    const auto *source = field(payload, "live_ranges", "intervals");
    if (!source || source->kind == MLVM_K_NULL)
        return live_intervals(instructions(payload));
    std::vector<Value> result;
    if (source->kind == MLVM_K_OBJECT) {
        for (size_t i = 0; i < source->as.object.len; ++i) {
            const auto *interval = source->as.object.values[i];
            if (interval->kind != MLVM_K_OBJECT)
                throw std::invalid_argument("live range values must be objects");
            auto item = clone(interval);
            if (!get(item.get(), "name"))
                put(item.get(), "name", string(source->as.object.keys[i]));
            result.push_back(std::move(item));
        }
    } else if (source->kind == MLVM_K_ARRAY) {
        for (const auto *interval : items(source)) {
            if (interval->kind != MLVM_K_OBJECT)
                throw std::invalid_argument("live ranges must contain objects");
            result.push_back(clone(interval));
        }
    } else {
        throw std::invalid_argument("live_ranges must be a mapping or sequence");
    }
    return result;
}

const mlvm_k_value *required(const mlvm_k_value *value, std::string_view key)
{
    if (const auto *item = get(value, key))
        return item;
    throw std::invalid_argument("'" + std::string(key) + "'");
}

long long endpoint(const mlvm_k_value *interval, std::string_view key)
{
    return as_integer(get(interval, key), 0);
}

void sort_intervals(std::vector<Value> &intervals)
{
    const auto endpoints = [](const Value &interval) {
        return std::pair(endpoint(interval.get(), "start"), endpoint(interval.get(), "end"));
    };
    std::stable_sort(intervals.begin(), intervals.end(), [&](const Value &a, const Value &b) {
        return endpoints(a) < endpoints(b);
    });
}

template<typename Range>
Value strings(const Range &values)
{
    auto result = array();
    for (const auto &value : values)
        push(result.get(), string(value));
    return result;
}

Value take_array(std::vector<Value> &values)
{
    auto result = array();
    for (auto &value : values)
        push(result.get(), std::move(value));
    return result;
}

struct Interference {
    std::map<std::string, std::set<std::string>> neighbors;
    std::vector<std::string> nodes;
    size_t edges = 0;

    void add(const std::string &left, const std::string &right)
    {
        const auto [where, inserted] = neighbors.try_emplace(left);
        if (inserted)
            nodes.push_back(left);
        where->second.insert(right);
    }
};

Interference interference_graph(const std::vector<Value> &intervals)
{
    std::map<std::string, std::pair<long long, long long>> bounds;
    for (size_t i = 0; i < intervals.size(); ++i) {
        const auto *interval = intervals[i].get();
        const auto *name = get(interval, "name");
        bounds[name ? value_string(name) : std::to_string(i)] =
            {endpoint(interval, "start"), endpoint(interval, "end")};
    }
    Interference graph;
    for (auto left = bounds.begin(); left != bounds.end(); ++left)
        for (auto right = std::next(left); right != bounds.end(); ++right)
            if (left->second.first <= right->second.second &&
                right->second.first <= left->second.second) {
                graph.add(left->first, right->first);
                graph.add(right->first, left->first);
                ++graph.edges;
            }
    return graph;
}

std::vector<std::string> registers(const mlvm_k_value *payload)
{
    std::vector<std::string> result;
    const auto *supplied = field(payload, "registers", "regclass");
    if (supplied && supplied->kind == MLVM_K_ARRAY) {
        for (const auto *reg : items(supplied))
            result.push_back(value_string(reg));
    } else {
        const auto count = as_integer(get(payload, "register_count"), 4);
        for (long long i = 0; i < count; ++i)
            result.push_back("r" + std::to_string(i));
    }
    return result;
}

Value allocate(const mlvm_k_value *payload, bool graph_coloring)
{
    auto intervals = interval_list(payload);
    auto result = object();
    auto assignment = object();
    std::vector<std::string> spills, active_names;
    if (!intervals.empty()) {
        sort_intervals(intervals);
        const auto available = registers(payload);
        if (graph_coloring) {
            auto graph = interference_graph(intervals);
            std::stable_sort(graph.nodes.begin(), graph.nodes.end(), [&](const auto &a, const auto &b) {
                return graph.neighbors.at(a).size() > graph.neighbors.at(b).size();
            });
            std::map<std::string, std::string> colors;
            for (const auto &name : graph.nodes) {
                std::set<std::string> forbidden;
                for (const auto &neighbor : graph.neighbors.at(name))
                    if (const auto color = colors.find(neighbor); color != colors.end())
                        forbidden.insert(color->second);
                const auto candidate = std::find_if(available.begin(), available.end(),
                    [&](const auto &reg) { return !forbidden.contains(reg); });
                colors[name] = candidate == available.end() ? "spill" : *candidate;
            }
            auto replacements = available;
            std::sort(replacements.rbegin(), replacements.rend());
            for (const auto &interval : intervals) {
                const auto *name = get(interval.get(), "name");
                const auto mapped = colors.find(name ? value_string(name) : "");
                if (mapped == colors.end() || mapped->second != "spill")
                    continue;
                const auto replacement = std::find_if(replacements.begin(), replacements.end(),
                    [&](const auto &reg) {
                        return std::none_of(colors.begin(), colors.end(),
                            [&](const auto &item) { return item.second == reg; });
                    });
                if (replacement != replacements.end())
                    mapped->second = *replacement;
            }
            // The original graph result omits uncolored nodes from both fields.
            for (const auto &name : graph.nodes)
                if (colors.at(name) != "spill")
                    put(assignment.get(), name, string(colors.at(name)));
            active_names = available;
        } else {
            std::vector<const mlvm_k_value *> active;
            for (const auto &interval : intervals) {
                const auto start = endpoint(interval.get(), "start");
                std::erase_if(active, [&](const auto *item) {
                    return as_integer(required(item, "end"), 0) < start;
                });
                auto name = value_string(required(interval.get(), "name"));
                if (active.size() < available.size()) {
                    put(assignment.get(), name, string(available[active.size()]));
                    active.push_back(interval.get());
                } else {
                    spills.push_back(std::move(name));
                }
            }
            for (const auto *interval : active)
                active_names.push_back(value_string(required(interval, "name")));
        }
    }
    put(result.get(), "assignment", std::move(assignment));
    put(result.get(), "spills", strings(spills));
    put(result.get(), "active", strings(active_names));
    return result;
}

double as_number(const mlvm_k_value *value)
{
    if (value->kind == MLVM_K_NUMBER)
        return value->as.number;
    if (value->kind == MLVM_K_INTEGER || value->kind == MLVM_K_BOOL)
        return static_cast<double>(as_integer(value, 0));
    if (value->kind == MLVM_K_STRING) {
        const std::string source(value->as.string);
        size_t end = 0;
        const auto result = std::stod(source, &end);
        if (source.find_first_not_of(" \t\r\n\v\f", end) == std::string::npos)
            return result;
    }
    throw std::invalid_argument("expected a number");
}

bool numeric(const mlvm_k_value *value)
{
    return value->kind == MLVM_K_INTEGER || value->kind == MLVM_K_NUMBER ||
           value->kind == MLVM_K_BOOL;
}

long double precise_number(const mlvm_k_value *value)
{
    if (value->kind == MLVM_K_NUMBER)
        return value->as.number;
    return as_integer(value, 0);
}

std::vector<Value> interval_uses(const mlvm_k_value *value)
{
    std::vector<Value> result;
    if (!value)
        return result;
    if (value->kind == MLVM_K_STRING) {
        for (const char c : text(value))
            result.push_back(string(std::string_view(&c, 1)));
    } else if (value->kind == MLVM_K_OBJECT) {
        for (size_t i = 0; i < value->as.object.len; ++i)
            result.push_back(string(value->as.object.keys[i]));
    } else {
        for (const auto *item : sequence(value, "uses"))
            result.push_back(clone(item));
    }
    return result;
}

void merge_uses(std::vector<Value> &left, std::vector<Value> right)
{
    const bool all_numeric = [&] {
        const auto is_numeric = [](const Value &value) { return numeric(value.get()); };
        return std::all_of(left.begin(), left.end(), is_numeric) &&
               std::all_of(right.begin(), right.end(), is_numeric);
    }();
    for (auto &value : right)
        left.push_back(std::move(value));
    if (!all_numeric) {
        if (!std::all_of(left.begin(), left.end(), [&](const auto &value) {
                return value->kind == left.front()->kind &&
                    (value->kind == MLVM_K_STRING || value->kind == MLVM_K_NULL);
            }))
            throw std::invalid_argument("interval uses must be mutually comparable");
    }
    const auto less = [&](const Value &a, const Value &b) {
        return all_numeric ? precise_number(a.get()) < precise_number(b.get()) : text(a.get()) < text(b.get());
    };
    std::stable_sort(left.begin(), left.end(), less);
    left.erase(std::unique(left.begin(), left.end(), [&](const auto &a, const auto &b) {
        return !less(a, b) && !less(b, a);
    }), left.end());
}

Value union_intervals(const mlvm_k_value *payload)
{
    auto intervals = interval_list(payload);
    sort_intervals(intervals);
    struct Group {
        long long start;
        long long end;
        std::vector<Value> uses;
    };
    std::vector<Group> groups;
    for (const auto &interval : intervals) {
        const auto start = endpoint(interval.get(), "start");
        const auto end = endpoint(interval.get(), "end");
        auto uses = interval_uses(get(interval.get(), "uses"));
        if (!groups.empty() && (start <= groups.back().end ||
                               (start != std::numeric_limits<long long>::min() &&
                                start - 1 == groups.back().end))) {
            auto &current = groups.back();
            current.end = std::max(current.end, end);
            merge_uses(current.uses, std::move(uses));
        } else {
            groups.push_back({start, end, std::move(uses)});
        }
    }
    auto result = object();
    auto output = array();
    for (auto &group : groups) {
        auto interval = object();
        put(interval.get(), "start", integer(group.start));
        put(interval.get(), "end", integer(group.end));
        put(interval.get(), "uses", take_array(group.uses));
        push(output.get(), std::move(interval));
    }
    put(result.get(), "intervals", std::move(output));
    put(result.get(), "count", integer(groups.size()));
    return result;
}

Value split_intervals(const mlvm_k_value *payload)
{
    const auto intervals = interval_list(payload);
    std::vector<const mlvm_k_value *> points =
        sequence(field(payload, "split_points", "calls"), "split_points");
    for (const auto *point : points)
        if (!numeric(point))
            throw std::invalid_argument("split points must be numbers");
    std::stable_sort(points.begin(), points.end(), [](const auto *left, const auto *right) {
        return precise_number(left) < precise_number(right);
    });
    points.erase(std::unique(points.begin(), points.end(), [](const auto *left, const auto *right) {
        return precise_number(left) == precise_number(right);
    }), points.end());
    auto output = array();
    long long count = 0;
    for (const auto &interval : intervals) {
        const auto start = endpoint(interval.get(), "start");
        const auto end = endpoint(interval.get(), "end");
        const auto *name = get(interval.get(), "name");
        const auto base = name ? value_string(name) : "range";
        size_t suffix = 0;
        const auto append_piece = [&](Value first, Value last) {
            auto piece = clone(interval.get());
            put(piece.get(), "name", string(base + "." + std::to_string(suffix++)));
            put(piece.get(), "start", std::move(first));
            put(piece.get(), "end", std::move(last));
            push(output.get(), std::move(piece));
        };
        auto first = integer(start);
        for (const auto *point : points) {
            const auto position = precise_number(point);
            if (position <= start || position > end)
                continue;
            auto last = point->kind == MLVM_K_NUMBER ? owned(mlvm_k_number(point->as.number - 1))
                                                     : integer(as_integer(point, 0) - 1);
            append_piece(std::move(first), std::move(last));
            first = clone(point);
            ++count;
        }
        append_piece(std::move(first), integer(end));
    }
    auto result = object();
    put(result.get(), "live_ranges", std::move(output));
    put(result.get(), "split_count", integer(count));
    return result;
}

Value affinity_graph(const mlvm_k_value *payload)
{
    const auto copies = sequence(field(payload, "copy_set", "copies"), "copy_set");
    std::map<std::string, std::set<std::string>> affinity;
    auto saved_copies = array();
    for (const auto *copy : copies) {
        std::string src, dst;
        if (copy->kind == MLVM_K_OBJECT) {
            src = value_string(get(copy, "src"));
            dst = value_string(get(copy, "dst"));
        } else if (copy->kind == MLVM_K_ARRAY && copy->as.array.len == 2) {
            src = value_string(copy->as.array.items[0]);
            dst = value_string(copy->as.array.items[1]);
        } else if (copy->kind == MLVM_K_STRING && text(copy).size() == 2) {
            src = text(copy).substr(0, 1);
            dst = text(copy).substr(1, 1);
        } else {
            throw std::invalid_argument("copies must be pairs or src/dst objects");
        }
        affinity[src].insert(dst);
        affinity[dst].insert(src);
        push(saved_copies.get(), clone(copy));
    }
    auto graph = object();
    for (const auto &[name, adjacent] : affinity)
        put(graph.get(), name, strings(adjacent));
    auto result = object();
    put(result.get(), "affinity_graph", std::move(graph));
    put(result.get(), "copies", std::move(saved_copies));
    return result;
}

Value pbqp(const mlvm_k_value *payload)
{
    const auto *costs = get(payload, "cost_vector");
    if (costs && costs->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("cost_vector must be a mapping");
    auto assignment = object();
    double total = 0;
    for (size_t i = 0; costs && i < costs->as.object.len; ++i) {
        const auto *choices = costs->as.object.values[i];
        if (choices->kind != MLVM_K_OBJECT || !choices->as.object.len)
            throw std::invalid_argument("each PBQP node needs a non-empty choice-cost mapping");
        std::pair<double, std::string_view> best;
        for (size_t j = 0; j < choices->as.object.len; ++j) {
            const std::pair<double, std::string_view> candidate{
                as_number(choices->as.object.values[j]), choices->as.object.keys[j]};
            if (j == 0 || candidate < best)
                best = candidate;
        }
        put(assignment.get(), costs->as.object.keys[i], string(best.second));
        total += best.first;
    }
    auto result = object();
    put(result.get(), "assignment", std::move(assignment));
    put(result.get(), "cost", owned(mlvm_k_number(total)));
    put(result.get(), "matrix", costs ? clone(costs) : object());
    return result;
}

Value spill_ranking(const mlvm_k_value *payload)
{
    const auto intervals = interval_list(payload);
    std::vector<std::pair<double, std::string>> entries;
    for (const auto &interval : intervals) {
        const auto *name = get(interval.get(), "name");
        const auto depth = endpoint(interval.get(), "loop_depth");
        const auto length = std::max(1.0L, static_cast<long double>(endpoint(interval.get(), "end")) -
                                           endpoint(interval.get(), "start") + 1);
        const auto uses = interval_uses(get(interval.get(), "uses")).size();
        const auto cost = uses == 0 ? 0 : uses * std::pow(10.0, depth) / static_cast<double>(length);
        if (!std::isfinite(cost))
            throw std::invalid_argument("spill cost is outside the numeric range");
        entries.emplace_back(cost, name ? value_string(name) : "");
    }
    std::sort(entries.begin(), entries.end());
    auto ranking = array();
    for (const auto &[cost, name] : entries) {
        auto item = object();
        put(item.get(), "name", string(name));
        put(item.get(), "cost", owned(mlvm_k_number(cost)));
        push(ranking.get(), std::move(item));
    }
    auto result = object();
    put(result.get(), "ranking", std::move(ranking));
    put(result.get(), "best_spill", entries.empty() ? clone(nullptr) : string(entries.front().second));
    return result;
}

Value rematerialization(const mlvm_k_value *payload)
{
    const auto input = instructions(payload);
    auto output = array();
    auto candidates = array();
    long long count = 0;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto op = opcode(input[i]);
        if (op == "const" || op == "lea" || op == "frame_index") {
            push(candidates.get(), integer(i));
            ++count;
        }
        push(output.get(), clone(input[i]));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "candidates", std::move(candidates));
    put(result.get(), "count", integer(count));
    return result;
}

} // namespace

Value regalloc(std::string_view name, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    if (name == "bekern.regalloc.spill_placement" || name == "bekern.regalloc.coalescing_cost")
        return machine::utility(operation, payload);
    if (operation == "compute_intervals" || operation == "compute_live_intervals" ||
        operation == "recompute_liveness") {
        auto ranges = live_intervals(instructions(payload));
        auto result = object();
        if (operation == "compute_intervals")
            put(result.get(), "count", integer(ranges.size()));
        put(result.get(), operation == "compute_intervals" ? "intervals" : "live_intervals",
            take_array(ranges));
        return result;
    }
    if (operation == "union_intervals" || operation == "interval_overlap") {
        // Both operations validate the instruction stream before considering explicit ranges.
        const auto input = instructions(payload);
        for (const auto *instruction : input)
            uses_defs(instruction);
        if (operation == "union_intervals")
            return union_intervals(payload);
        const auto *left = field(payload, "left", "a");
        const auto *right = field(payload, "right", "b");
        if (!left || !right || left->kind != MLVM_K_OBJECT || right->kind != MLVM_K_OBJECT)
            throw std::invalid_argument("interval_overlap requires left and right interval objects");
        const auto left_start = as_integer(required(left, "start"), 0);
        const auto right_end = as_integer(required(right, "end"), 0);
        const bool overlap = left_start <= right_end &&
            as_integer(required(right, "start"), 0) <= as_integer(required(left, "end"), 0);
        auto result = object();
        put(result.get(), "overlap", boolean(overlap));
        return result;
    }
    if (operation == "build_interference") {
        const auto graph = interference_graph(interval_list(payload));
        auto serialized = object();
        for (const auto &node : graph.nodes)
            put(serialized.get(), node, strings(graph.neighbors.at(node)));
        auto result = object();
        put(result.get(), "graph", std::move(serialized));
        put(result.get(), "nodes", integer(graph.nodes.size()));
        put(result.get(), "edges", integer(graph.edges));
        return result;
    }
    if (operation == "scan_allocate" || operation == "spill_active")
        return allocate(payload, false);
    if (operation == "color_graph" || operation == "assign_registers")
        return allocate(payload, true);
    if (operation == "split_at_calls" || operation == "split_at_loop_bounds")
        return split_intervals(payload);
    if (operation == "build_affinity_graph" || operation == "coalesce_copies" ||
        operation == "conservative_merge")
        return affinity_graph(payload);
    if (operation == "build_pbqp_matrix" || operation == "solve_pbqp" ||
        operation == "extract_assignment")
        return pbqp(payload);
    if (operation == "compute_cost" || operation == "rank_spill_candidates" ||
        operation == "estimate_savings")
        return spill_ranking(payload);
    if (operation == "find_remat_candidates" || operation == "remat_instead_of_spill" ||
        operation == "insert_remat")
        return rematerialization(payload);
    return {};
}

} // namespace mlvm::bekern::detail
