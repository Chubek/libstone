#include "detail.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace mlvm::bekern::detail {
namespace isel_support {

bool truthy(const mlvm_k_value *value)
{
    if (!value)
        return false;
    switch (value->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_BOOL: return value->as.boolean != 0;
    case MLVM_K_INTEGER: return value->as.integer != 0;
    case MLVM_K_NUMBER: return value->as.number != 0;
    case MLVM_K_STRING: return !text(value).empty();
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    }
    return false;
}

std::string python_string(const mlvm_k_value *value, bool quote)
{
    if (!value || value->kind == MLVM_K_NULL)
        return "None";
    switch (value->kind) {
    case MLVM_K_BOOL: return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        char buffer[128];
        const auto conversion = std::to_chars(buffer, buffer + sizeof(buffer), value->as.number);
        std::string result(buffer, conversion.ptr);
        if (std::isfinite(value->as.number) && result.find_first_of(".eE") == std::string::npos)
            result += ".0";
        return result;
    }
    case MLVM_K_STRING: {
        const auto content = text(value);
        if (!quote)
            return std::string(content);
        const char delimiter = content.find('\'') != content.npos && content.find('"') == content.npos ? '"' : '\'';
        std::string result(1, delimiter);
        for (const unsigned char c : content) {
            if (c == delimiter || c == '\\')
                result += '\\';
            if (c == '\n')
                result += "\\n";
            else if (c == '\r')
                result += "\\r";
            else if (c == '\t')
                result += "\\t";
            else if (c < 32 || c == 127) {
                constexpr char digits[] = "0123456789abcdef";
                result += "\\x";
                result += digits[c >> 4];
                result += digits[c & 15];
            } else
                result += static_cast<char>(c);
        }
        return result + delimiter;
    }
    case MLVM_K_ARRAY: {
        std::string result = "[";
        for (size_t i = 0; i < value->as.array.len; ++i) {
            if (i)
                result += ", ";
            result += python_string(value->as.array.items[i], true);
        }
        return result + "]";
    }
    case MLVM_K_OBJECT: {
        std::string result = "{";
        for (size_t i = 0; i < value->as.object.len; ++i) {
            if (i)
                result += ", ";
            result += python_string(string(value->as.object.keys[i]).get(), true);
            result += ": ";
            result += python_string(value->as.object.values[i], true);
        }
        return result + "}";
    }
    case MLVM_K_NULL: break;
    }
    return "None";
}

double numeric(const mlvm_k_value *value)
{
    if (value) {
        switch (value->kind) {
        case MLVM_K_BOOL: return value->as.boolean;
        case MLVM_K_INTEGER: return static_cast<double>(value->as.integer);
        case MLVM_K_NUMBER: return value->as.number;
        case MLVM_K_STRING: {
            const auto *start = value->as.string;
            char *end = nullptr;
            const double parsed = std::strtod(start, &end);
            if (end != start) {
                while (std::isspace(static_cast<unsigned char>(*end)))
                    ++end;
                if (!*end)
                    return parsed;
            }
            break;
        }
        default: break;
        }
    }
    throw std::invalid_argument("expected a number");
}

long long integral(const mlvm_k_value *value)
{
    if (value && value->kind == MLVM_K_INTEGER)
        return value->as.integer;
    if (value && value->kind == MLVM_K_STRING) {
        const auto *start = value->as.string;
        char *end = nullptr;
        errno = 0;
        const auto parsed = std::strtoll(start, &end, 10);
        if (errno != ERANGE && end != start) {
            while (std::isspace(static_cast<unsigned char>(*end)))
                ++end;
            if (!*end)
                return parsed;
        }
        throw std::invalid_argument("expected an integer");
    }
    const auto parsed = numeric(value);
    if (!std::isfinite(parsed) || parsed < static_cast<double>(std::numeric_limits<long long>::min()) ||
        parsed >= -static_cast<double>(std::numeric_limits<long long>::min()))
        throw std::invalid_argument("integer is out of range");
    return static_cast<long long>(parsed);
}

std::vector<const mlvm_k_value *> sequence(const mlvm_k_value *value, std::string_view key)
{
    if (value && value->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("'" + std::string(key) + "' must be a sequence");
    return items(value);
}

std::vector<const mlvm_k_value *> instructions(const mlvm_k_value *payload)
{
    for (const auto *key : {"instructions", "ops", "machine_ir", "ir"})
        if (const auto *value = get(payload, key))
            return sequence(value, key);
    return {};
}

const mlvm_k_value *field(const mlvm_k_value *value, std::initializer_list<std::string_view> keys)
{
    for (const auto key : keys)
        if (const auto *member = get(value, key))
            return member;
    return nullptr;
}

Value iterable(const mlvm_k_value *value)
{
    if (value && value->kind == MLVM_K_ARRAY)
        return clone(value);
    auto result = array();
    if (!value)
        return result;
    if (value->kind == MLVM_K_OBJECT) {
        for (size_t i = 0; i < value->as.object.len; ++i)
            push(result.get(), string(value->as.object.keys[i]));
    } else if (value->kind == MLVM_K_STRING) {
        const auto content = text(value);
        for (size_t offset = 0; offset < content.size();) {
            size_t end = offset + 1;
            while (end < content.size() && (static_cast<unsigned char>(content[end]) & 0xc0) == 0x80)
                ++end;
            push(result.get(), string(content.substr(offset, end - offset)));
            offset = end;
        }
    } else {
        throw std::invalid_argument("expected an iterable");
    }
    return result;
}

Value instruction_args(const mlvm_k_value *instruction, std::string &opcode)
{
    if (instruction->kind == MLVM_K_STRING) {
        std::istringstream input{std::string(text(instruction))};
        auto args = array();
        input >> opcode;
        for (std::string arg; input >> arg;)
            push(args.get(), string(arg));
        return args;
    }
    if (instruction->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("instructions must contain strings or objects");
    if (const auto *name = field(instruction, {"opcode", "op", "name"}))
        opcode = python_string(name, false);
    return iterable(field(instruction, {"args", "operands"}));
}

bool numeric_kind(const mlvm_k_value *value)
{
    return value->kind == MLVM_K_BOOL || value->kind == MLVM_K_INTEGER || value->kind == MLVM_K_NUMBER;
}

bool equal(const mlvm_k_value *a, const mlvm_k_value *b)
{
    if (!a || !b)
        return a == b;
    if (a->kind != b->kind) {
        if (!numeric_kind(a) || !numeric_kind(b))
            return false;
        const auto wide_number = [](const mlvm_k_value *value) -> long double {
            if (value->kind == MLVM_K_INTEGER)
                return value->as.integer;
            return numeric(value);
        };
        return wide_number(a) == wide_number(b);
    }
    switch (a->kind) {
    case MLVM_K_NULL: return true;
    case MLVM_K_BOOL: return a->as.boolean == b->as.boolean;
    case MLVM_K_INTEGER: return a->as.integer == b->as.integer;
    case MLVM_K_NUMBER: return a->as.number == b->as.number;
    case MLVM_K_STRING: return text(a) == text(b);
    case MLVM_K_ARRAY:
        if (a->as.array.len != b->as.array.len)
            return false;
        for (size_t i = 0; i < a->as.array.len; ++i)
            if (!equal(a->as.array.items[i], b->as.array.items[i]))
                return false;
        return true;
    case MLVM_K_OBJECT:
        if (a->as.object.len != b->as.object.len)
            return false;
        for (size_t i = 0; i < a->as.object.len; ++i)
            if (!equal(a->as.object.values[i], get(b, a->as.object.keys[i])))
                return false;
        return true;
    }
    return false;
}

Value inspect_instructions(std::string_view operation, const mlvm_k_value *payload)
{
    if (operation != "validate_input" && operation != "normalize" && operation != "summarize")
        return {};
    const auto input = sequence(field(payload, {"instructions", "machine_ir"}), "instructions");
    auto result = object();
    if (operation == "validate_input") {
        put(result.get(), "valid", boolean(true));
        put(result.get(), "count", integer(input.size()));
    } else if (operation == "normalize") {
        auto normalized = array();
        bool changed = false;
        for (const auto *instruction : input) {
            auto item = instruction->kind == MLVM_K_OBJECT ? clone(instruction) : object();
            if (!get(item.get(), "opcode")) {
                changed = true;
                const auto *op = get(instruction, "op");
                put(item.get(), "opcode", op ? clone(op) : string(instruction->kind == MLVM_K_OBJECT ?
                                                                 "nop" : python_string(instruction, false)));
            }
            push(normalized.get(), std::move(item));
        }
        put(result.get(), "instructions", std::move(normalized));
        put(result.get(), "changed", boolean(changed));
    } else {
        std::set<std::string> unique;
        for (const auto *instruction : input) {
            if (instruction->kind != MLVM_K_OBJECT)
                continue;
            const auto *opcode = field(instruction, {"opcode", "op"});
            unique.insert(opcode ? python_string(opcode, false) : "");
        }
        auto opcodes = array();
        for (const auto &opcode : unique)
            push(opcodes.get(), string(opcode));
        put(result.get(), "opcodes", std::move(opcodes));
        put(result.get(), "count", integer(input.size()));
        put(result.get(), "unique", integer(unique.size()));
    }
    return result;
}

} // namespace isel_support

namespace {

using namespace isel_support;

std::string opcode(const mlvm_k_value *instruction)
{
    std::string name;
    instruction_args(instruction, name);
    return name;
}

Value simple_select(const mlvm_k_value *payload)
{
    const auto *rules = field(payload, {"patterns", "target_rules"});
    if (rules && rules->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("patterns/target_rules must be a mapping");
    const auto input = instructions(payload);
    auto output = array();
    size_t matched = 0;
    for (const auto *instruction : input) {
        const auto *selected = get(rules, opcode(instruction));
        Value lowered;
        if (selected && instruction->kind == MLVM_K_OBJECT) {
            lowered = clone(instruction);
            if (selected->kind == MLVM_K_STRING) {
                put(lowered.get(), "opcode", clone(selected));
            } else if (selected->kind == MLVM_K_OBJECT) {
                for (size_t i = 0; i < selected->as.object.len; ++i)
                    put(lowered.get(), selected->as.object.keys[i], clone(selected->as.object.values[i]));
            } else {
                throw std::invalid_argument("selection rule must be a string or mapping");
            }
        } else if (selected) {
            if (selected->kind != MLVM_K_STRING && selected->kind != MLVM_K_OBJECT)
                throw std::invalid_argument("selection rule must be a string or mapping");
            lowered = clone(selected);
        } else {
            lowered = clone(instruction);
        }
        if (selected && !equal(instruction, lowered.get()))
            ++matched;
        push(output.get(), std::move(lowered));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "matched", integer(matched));
    put(result.get(), "count", integer(input.size()));
    return result;
}

Value tile(const mlvm_k_value *payload)
{
    auto nodes = instructions(payload);
    if (const auto *provided_nodes = get(payload, "nodes"))
        nodes = sequence(provided_nodes, "nodes");
    const auto *grammar = field(payload, {"tile_grammar", "target_rules"});
    const auto *costs = get(payload, "cost_model");
    if ((grammar && grammar->kind != MLVM_K_OBJECT) || (costs && costs->kind != MLVM_K_OBJECT))
        throw std::invalid_argument("tile grammar and cost model must be mappings");
    auto cover = array();
    double total = 0;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto name = opcode(nodes[i]);
        const auto *rule = get(grammar, name);
        const auto *cost = get(costs, rule ? python_string(rule, false) : name);
        if (!cost)
            cost = get(costs, name);
        const double amount = cost ? numeric(cost) : 1;
        auto item = object();
        put(item.get(), "node", integer(i));
        put(item.get(), "rule", rule ? clone(rule) : string(name));
        put(item.get(), "cost", owned(mlvm_k_number(amount)));
        push(cover.get(), std::move(item));
        total += amount;
    }
    auto result = object();
    put(result.get(), "cover", std::move(cover));
    put(result.get(), "cost", owned(mlvm_k_number(total)));
    return result;
}

Value combine(const mlvm_k_value *payload)
{
    const auto input = instructions(payload);
    const auto *rules = get(payload, "patterns");
    auto output = array();
    size_t combined = 0;
    for (size_t i = 0; i < input.size();) {
        std::string fused;
        bool found = false;
        if (i + 1 < input.size()) {
            const auto left = opcode(input[i]);
            const auto right = opcode(input[i + 1]);
            if (!rules) {
                if (left == "mul" && right == "add")
                    fused = "madd";
                if (left == "cmp" && right == "branch")
                    fused = "cmp_branch";
                found = !fused.empty();
            } else if (left.find('+') == left.npos && right.find('+') == right.npos) {
                if (const auto *rule = get(rules, left + "+" + right); rule && rule->kind != MLVM_K_NULL) {
                    fused = python_string(rule, false);
                    found = true;
                }
            }
        }
        if (!found) {
            push(output.get(), clone(input[i++]));
            continue;
        }
        auto sources = array();
        push(sources.get(), clone(input[i++]));
        push(sources.get(), clone(input[i++]));
        auto item = object();
        put(item.get(), "opcode", string(fused));
        put(item.get(), "fused_from", std::move(sources));
        push(output.get(), std::move(item));
        ++combined;
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "combined", integer(combined));
    return result;
}

constexpr size_t absent = std::numeric_limits<size_t>::max();
using Index = std::map<std::string, size_t>;

std::string value_string(const mlvm_k_value *value, std::string fallback = {})
{
    return value ? python_string(value, false) : std::move(fallback);
}

bool nonnull(const mlvm_k_value *value)
{
    return value && value->kind != MLVM_K_NULL;
}

bool mapping(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_OBJECT;
}

bool is_array(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_ARRAY;
}

void set_default(mlvm_k_value *item, std::string_view key, Value value)
{
    if (!get(item, key))
        put(item, key, std::move(value));
}

std::vector<Value> normalize_rows(const mlvm_k_value *value, std::string_view label,
                                  std::string_view prefix, bool operations)
{
    std::vector<Value> rows;
    if (mapping(value)) {
        for (size_t i = 0; i < value->as.object.len; ++i) {
            const auto *raw = value->as.object.values[i];
            auto row = mapping(raw) ? clone(raw) : object();
            set_default(row.get(), "id", string(value->as.object.keys[i]));
            if (operations && !mapping(raw))
                put(row.get(), "opcode", clone(raw));
            rows.push_back(std::move(row));
        }
    } else if (!value || is_array(value)) {
        for (const auto *raw : items(value)) {
            auto row = mapping(raw) ? clone(raw) : object();
            if (!mapping(raw))
                put(row.get(), operations ? "opcode" : "id", string(python_string(raw, false)));
            set_default(row.get(), "id", string(std::string(prefix) + std::to_string(rows.size())));
            rows.push_back(std::move(row));
        }
    } else {
        throw std::invalid_argument("program " + std::string(label) + " must be a sequence or mapping");
    }
    return rows;
}

struct UniversalProgram {
    std::vector<Value> operations;
    std::vector<std::string> operation_ids;
    std::vector<size_t> operation_blocks;
    std::vector<std::string> block_ids;
    std::vector<double> frequencies;
    std::vector<std::string> locations;
    Index operation_index;
    Index block_index;
    Index location_index;
    size_t entry = absent;
};

std::vector<std::string> string_list(const mlvm_k_value *value)
{
    std::vector<std::string> result;
    for (const auto *item : items(value))
        result.push_back(python_string(item, false));
    return result;
}

double numeric_default(const mlvm_k_value *value, double fallback)
{
    try {
        return value ? numeric(value) : fallback;
    } catch (const std::invalid_argument &) {
        return fallback;
    }
}

UniversalProgram normalize_program(const mlvm_k_value *program, const mlvm_k_value *locations)
{
    if (!mapping(program))
        throw std::invalid_argument("program must be a mapping");
    UniversalProgram result;
    result.operations = normalize_rows(field(program, {"operations", "nodes", "instructions", "ir"}),
                                       "operations/nodes/instructions", "op", true);
    auto blocks = normalize_rows(get(program, "blocks"), "blocks", "bb", false);
    if (blocks.empty()) {
        std::set<std::string> inferred;
        for (const auto &operation : result.operations)
            if (const auto *block = get(operation.get(), "block"); nonnull(block))
                inferred.insert(python_string(block, false));
        if (inferred.empty())
            inferred.insert("entry");
        for (const auto &name : inferred) {
            auto block = object();
            put(block.get(), "id", string(name));
            blocks.push_back(std::move(block));
        }
    }
    for (const auto &block : blocks) {
        const auto id = python_string(get(block.get(), "id"), false);
        if (!result.block_index.emplace(id, result.block_ids.size()).second)
            throw std::invalid_argument("program blocks must have unique ids");
        result.block_ids.push_back(id);
        result.frequencies.push_back(numeric_default(field(block.get(), {"frequency", "freq"}), 1.0));
    }
    for (size_t i = 0; i < result.operations.size(); ++i) {
        auto &operation = result.operations[i];
        const auto id = python_string(get(operation.get(), "id"), false);
        if (!result.operation_index.emplace(id, i).second)
            throw std::invalid_argument("program operations must have unique ids");
        result.operation_ids.push_back(id);
        const auto block = value_string(get(operation.get(), "block"), result.block_ids.front());
        const auto place = result.block_index.find(block);
        if (place == result.block_index.end())
            throw std::invalid_argument("operation '" + id + "' references unknown block '" + block + "'");
        result.operation_blocks.push_back(place->second);
        const auto *opcode = field(operation.get(), {"op", "name"});
        set_default(operation.get(), "opcode", opcode ? clone(opcode) : string("op" + std::to_string(i)));
    }
    const auto entry = result.block_index.find(value_string(get(program, "entry"), result.block_ids.front()));
    if (entry == result.block_index.end())
        throw std::invalid_argument("program entry references unknown block");
    result.entry = entry->second;
    if (is_array(locations) && truthy(locations))
        result.locations = string_list(locations);
    else if (const auto *stored = get(program, "locations"))
        result.locations = string_list(iterable(stored).get());
    else
        result.locations = {"reg", "mem"};
    if (result.locations.empty())
        throw std::invalid_argument("at least one location is required");
    for (size_t i = 0; i < result.locations.size(); ++i)
        result.location_index.emplace(result.locations[i], i);
    return result;
}

std::vector<Value> identify_matches(const UniversalProgram &program, const mlvm_k_value *patterns)
{
    std::vector<Value> entries;
    if (mapping(patterns)) {
        for (size_t i = 0; i < patterns->as.object.len; ++i) {
            const auto *value = patterns->as.object.values[i];
            auto entry = mapping(value) ? clone(value) : object();
            if (!mapping(value))
                put(entry.get(), "machine_opcode", clone(value));
            set_default(entry.get(), "source_opcode", string(patterns->as.object.keys[i]));
            set_default(entry.get(), "name", string(patterns->as.object.keys[i]));
            entries.push_back(std::move(entry));
        }
    } else if (is_array(patterns)) {
        for (const auto *value : items(patterns)) {
            if (!mapping(value))
                throw std::invalid_argument("each pattern must be a mapping");
            entries.push_back(clone(value));
        }
    } else {
        throw std::invalid_argument("either matches or patterns must be supplied");
    }

    std::vector<Value> result;
    for (const auto &pattern : entries) {
        const auto *root = field(pattern.get(), {"source_opcode", "ir_opcode", "opcode", "op", "root"});
        const auto matches_opcode = [&](size_t i) {
            return !nonnull(root) || python_string(root, false) ==
                                     python_string(get(program.operations[i].get(), "opcode"), false);
        };
        const auto append = [&](const std::vector<std::string> &covers) {
            auto item = clone(pattern.get());
            const auto id = value_string(field(item.get(), {"id", "name"}), "match" + std::to_string(result.size()));
            put(item.get(), "id", string(id + "@" + covers.front()));
            auto nodes = array();
            for (const auto &covered : covers)
                push(nodes.get(), string(covered));
            set_default(item.get(), "defines", clone(nodes.get()));
            put(item.get(), "covers", std::move(nodes));
            auto instruction = object();
            const auto *machine_opcode = field(item.get(), {"machine_opcode", "target_opcode", "name"});
            put(instruction.get(), "opcode", clone(machine_opcode ? machine_opcode : root));
            set_default(item.get(), "instruction", std::move(instruction));
            result.push_back(std::move(item));
        };

        const auto *candidates = field(pattern.get(), {"covers", "nodes"});
        if (truthy(candidates)) {
            const auto covers = string_list(candidates);
            for (const auto &name : covers)
                if (!program.operation_index.count(name))
                    throw std::invalid_argument("pattern references unknown operation in covers: " + name);
            if (matches_opcode(program.operation_index.at(covers.front())))
                append(covers);
        } else {
            for (size_t i = 0; i < program.operation_ids.size(); ++i)
                if (matches_opcode(i))
                    append({program.operation_ids[i]});
        }
    }
    return result;
}

long long rounded_cost(double value)
{
    // Both cost conversions use Python's round-to-nearest, ties-to-even rule.
    const double base = std::floor(value);
    const double fraction = value - base;
    const double rounded = base + (fraction > 0.5 || (fraction == 0.5 && std::fmod(base, 2) != 0));
    if (!std::isfinite(rounded) || rounded < static_cast<double>(std::numeric_limits<long long>::min()) ||
        rounded >= -static_cast<double>(std::numeric_limits<long long>::min()))
        throw std::invalid_argument("universal instruction selection cost is out of range");
    return static_cast<long long>(rounded);
}

long long add_cost(long long left, long long right)
{
    if ((right > 0 && left > std::numeric_limits<long long>::max() - right) ||
        (right < 0 && left < std::numeric_limits<long long>::min() - right))
        throw std::invalid_argument("universal instruction selection objective is out of range");
    return left + right;
}

std::vector<size_t> indices(const mlvm_k_value *value, const Index &index, const std::string &error)
{
    std::vector<size_t> result;
    for (const auto &name : string_list(value)) {
        const auto entry = index.find(name);
        if (entry == index.end())
            throw std::invalid_argument(error);
        result.push_back(entry->second);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

struct Match {
    std::string id;
    std::vector<size_t> covers;
    std::vector<size_t> places;
    std::vector<long long> place_cost;
    std::vector<size_t> consumes;
    std::vector<std::pair<size_t, std::vector<size_t>>> stores;
    std::vector<std::vector<std::string>> requirements;
    size_t fallthrough = absent;
    Value instruction;
};

std::vector<Match> normalize_matches(const UniversalProgram &program,
                                     const std::vector<const mlvm_k_value *> &records, bool size_cost)
{
    if (records.empty())
        throw std::invalid_argument("at least one match is required");
    std::vector<Match> result;
    std::set<std::string> ids;
    for (const auto *raw : records) {
        if (!mapping(raw))
            throw std::invalid_argument("each match must be a mapping");
        Match match;
        match.id = value_string(field(raw, {"id", "name"}), "match" + std::to_string(result.size()));
        if (!ids.insert(match.id).second)
            throw std::invalid_argument("match identifiers must be unique: '" + match.id + "'");
        const std::string label = "match '" + match.id + "' ";
        match.covers = indices(field(raw, {"covers", "nodes"}), program.operation_index,
                               label + "must cover known operations");
        if (match.covers.empty())
            throw std::invalid_argument(label + "must cover known operations");
        indices(field(raw, {"defines", "outputs"}), program.operation_index, label + "defines unknown operations");
        for (const auto *requirement : items(field(raw, {"requires", "inputs", "non_leaf_inputs"}))) {
            const auto *producers = mapping(requirement) ?
                field(requirement, {"producers", "matches", "value"}) : requirement;
            auto values = string_list(producers);
            if (!values.empty())
                match.requirements.push_back(std::move(values));
        }
        if (const auto *stores = field(raw, {"stores", "locations"}); mapping(stores)) {
            for (size_t i = 0; i < stores->as.object.len; ++i) {
                auto allowed = indices(stores->as.object.values[i], program.location_index, label + "uses unknown location");
                const auto datum = program.operation_index.find(stores->as.object.keys[i]);
                if (datum != program.operation_index.end())
                    match.stores.emplace_back(datum->second, std::move(allowed));
            }
        }
        if (const auto *allowed = field(raw, {"allowed_places", "places"})) {
            match.places = indices(allowed, program.block_index, label + "uses unknown placement block");
            if (match.places.empty())
                for (size_t i = 0; i < program.block_ids.size(); ++i)
                    match.places.push_back(i);
        } else {
            for (const size_t operation : match.covers)
                match.places.push_back(program.operation_blocks[operation]);
            std::sort(match.places.begin(), match.places.end());
            match.places.erase(std::unique(match.places.begin(), match.places.end()), match.places.end());
        }
        const auto unknown_span = label + "references unknown span/consumed block";
        indices(get(raw, "spans"), program.block_index, unknown_span);
        match.consumes = indices(get(raw, "consumes"), program.block_index, unknown_span);
        if (const auto *value = get(raw, "fallthrough"); nonnull(value)) {
            const auto block = program.block_index.find(python_string(value, false));
            if (block != program.block_index.end())
                match.fallthrough = block->second;
        }
        const auto *instruction = field(raw, {"instruction", "machine_instruction"});
        match.instruction = mapping(instruction) ? clone(instruction) : object();
        if (!mapping(instruction)) {
            const auto *opcode = get(raw, "opcode");
            auto name = instruction ? string(python_string(instruction, false)) :
                (opcode ? clone(opcode) : string(match.id));
            put(match.instruction.get(), "opcode", std::move(name));
        }
        const double cost = numeric_default(get(raw, "cost"), 1.0);
        if (cost < 0)
            throw std::invalid_argument("match costs must be non-negative");
        const auto scaled = rounded_cost(cost * 1000);
        for (const auto frequency : program.frequencies)
            match.place_cost.push_back(size_cost ? scaled : rounded_cost(frequency * scaled));
        result.push_back(std::move(match));
    }
    return result;
}

Value solver_status(std::string_view status, std::string_view message)
{
    auto result = object();
    auto diagnostics = array();
    push(diagnostics.get(), string(message));
    put(result.get(), "status", string(status));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

struct Solution {
    long long cost;
    std::vector<size_t> selected;
    std::vector<size_t> places;
    std::vector<size_t> locations;
    std::vector<size_t> order;
};

class UniversalSolver {
public:
    UniversalSolver(const UniversalProgram &program, const std::vector<Match> &matches,
                    long long timeout_ms)
        : program(program), matches(matches), covering(program.operations.size()),
          covered(program.operations.size()), selected(matches.size())
    {
        if (timeout_ms)
            deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
        for (size_t i = 0; i < matches.size(); ++i) {
            match_index.emplace(matches[i].id, i);
            for (const auto operation : matches[i].covers)
                covering[operation].push_back(i);
            const auto &match = matches[i];
            const auto cheapest = std::min_element(match.places.begin(), match.places.end(),
                [&](size_t a, size_t b) { return match.place_cost[a] < match.place_cost[b]; });
            const auto cost = match.place_cost[*cheapest];
            const auto count = static_cast<long long>(match.covers.size());
            minimum_match_cost.push_back(cost);
            // Charge a conservative share of the match to each operation it covers.
            minimum_unit_cost.push_back(cost / count - (cost % count < 0));
        }
        for (size_t i = 0; i < covering.size(); ++i)
            if (covering[i].empty())
                throw std::invalid_argument("operation '" + program.operation_ids[i] + "' has no covering match");
    }

    Value solve()
    {
        select_cover();
        if (timed_out)
            return solver_status("unknown", "timeout");
        if (!best)
            return solver_status("unsat", "no legal universal instruction cover exists");

        auto result = object();
        auto selected_matches = array();
        auto instructions = array();
        auto placements = object();
        auto locations = object();
        auto order = array();
        for (const auto index : best->selected) {
            push(selected_matches.get(), string(matches[index].id));
            put(placements.get(), matches[index].id, string(program.block_ids[best->places[index]]));
        }
        auto emission_order = best->selected;
        std::vector<size_t> block_rank(program.block_ids.size());
        for (size_t i = 0; i < best->order.size(); ++i)
            block_rank[best->order[i]] = i;
        std::stable_sort(emission_order.begin(), emission_order.end(), [&](size_t a, size_t b) {
            const auto left = block_rank[best->places[a]];
            const auto right = block_rank[best->places[b]];
            if (left != right)
                return left < right;
            return matches[a].covers.front() < matches[b].covers.front();
        });
        for (const auto index : emission_order) {
            const auto &match = matches[index];
            auto instruction = clone(match.instruction.get());
            set_default(instruction.get(), "match", string(match.id));
            set_default(instruction.get(), "block", string(program.block_ids[best->places[index]]));
            push(instructions.get(), std::move(instruction));
        }
        for (size_t i = 0; i < program.operation_ids.size(); ++i)
            put(locations.get(), program.operation_ids[i], string(program.locations[best->locations[i]]));
        for (const auto block : best->order)
            push(order.get(), string(program.block_ids[block]));

        put(result.get(), "status", string("sat"));
        put(result.get(), "selected_matches", std::move(selected_matches));
        put(result.get(), "instructions", std::move(instructions));
        put(result.get(), "placements", std::move(placements));
        put(result.get(), "locations", std::move(locations));
        put(result.get(), "block_order", std::move(order));
        put(result.get(), "cost", owned(mlvm_k_number(static_cast<double>(best->cost) / 1000)));
        put(result.get(), "objective", string(std::to_string(best->cost)));
        put(result.get(), "diagnostics", array());
        return result;
    }

private:
    using Clock = std::chrono::steady_clock;
    const UniversalProgram &program;
    const std::vector<Match> &matches;
    std::vector<std::vector<size_t>> covering;
    std::vector<bool> covered;
    std::vector<bool> selected;
    Index match_index;
    std::optional<Clock::time_point> deadline;
    bool timed_out = false;
    std::optional<Solution> best;
    std::vector<long long> minimum_match_cost;
    std::vector<long long> minimum_unit_cost;

    bool timeout()
    {
        if (!timed_out && deadline && Clock::now() >= *deadline)
            timed_out = true;
        return timed_out;
    }

    bool compatible(size_t index) const
    {
        for (const auto operation : matches[index].covers)
            if (covered[operation])
                return false;
        return true;
    }

    bool requirements_possible() const
    {
        for (size_t index = 0; index < matches.size(); ++index) {
            if (!selected[index])
                continue;
            for (const auto &alternatives : matches[index].requirements) {
                if (std::none_of(alternatives.begin(), alternatives.end(), [&](const std::string &id) {
                        const auto producer = match_index.find(id);
                        return producer != match_index.end() &&
                               (selected[producer->second] || compatible(producer->second));
                    }))
                    return false;
            }
        }
        return true;
    }

    void select_cover(long long selected_cost = 0)
    {
        if (timeout())
            return;
        std::vector<size_t> candidates;
        bool complete = true;
        auto bound = selected_cost;
        for (size_t operation = 0; operation < covered.size(); ++operation) {
            if (covered[operation])
                continue;
            std::vector<size_t> possible;
            auto minimum = std::numeric_limits<long long>::max();
            for (const auto index : covering[operation]) {
                if (compatible(index)) {
                    possible.push_back(index);
                    minimum = std::min(minimum, minimum_unit_cost[index]);
                }
            }
            if (possible.empty())
                return;
            bound = add_cost(bound, minimum);
            if (complete || possible.size() < candidates.size())
                candidates = std::move(possible);
            complete = false;
        }
        if (best && bound >= best->cost)
            return;
        if (complete) {
            place_cover();
            return;
        }
        std::stable_sort(candidates.begin(), candidates.end(), [&](size_t a, size_t b) {
            return minimum_unit_cost[a] < minimum_unit_cost[b];
        });
        for (const auto index : candidates) {
            selected[index] = true;
            for (const auto operation : matches[index].covers)
                covered[operation] = true;
            if (requirements_possible())
                select_cover(add_cost(selected_cost, minimum_match_cost[index]));
            for (const auto operation : matches[index].covers)
                covered[operation] = false;
            selected[index] = false;
            if (timed_out)
                return;
        }
    }

    struct Placement {
        std::vector<size_t> chosen;
        std::vector<size_t> places;
        std::vector<size_t> locations;
        std::vector<size_t> next;
        std::vector<size_t> previous;
        std::vector<std::vector<size_t>> allowed;
        std::vector<long long> remaining_cost;
    };

    void place_cover()
    {
        Placement state;
        const size_t blocks = program.block_ids.size();
        state.places.resize(matches.size(), absent);
        state.next.resize(blocks, absent);
        state.previous.resize(blocks, absent);
        std::vector<bool> consumed(blocks);
        std::vector<std::vector<bool>> locations(program.operation_ids.size(),
                                                 std::vector<bool>(program.locations.size(), true));
        for (size_t index = 0; index < matches.size(); ++index) {
            if (!selected[index])
                continue;
            state.chosen.push_back(index);
            for (const auto block : matches[index].consumes)
                consumed[block] = true;
            for (const auto &[datum, allowed] : matches[index].stores)
                for (size_t location = 0; location < program.locations.size(); ++location)
                    locations[datum][location] = locations[datum][location] &&
                        std::binary_search(allowed.begin(), allowed.end(), location);
        }
        for (const auto &allowed : locations) {
            const auto first = std::find(allowed.begin(), allowed.end(), true);
            if (first == allowed.end())
                return;
            state.locations.push_back(static_cast<size_t>(first - allowed.begin()));
        }
        for (const auto index : state.chosen) {
            const auto &match = matches[index];
            std::vector<size_t> allowed;
            for (const auto block : match.places)
                if (!consumed[block])
                    allowed.push_back(block);
            if (allowed.empty())
                return;
            std::stable_sort(allowed.begin(), allowed.end(), [&](size_t a, size_t b) {
                return match.place_cost[a] < match.place_cost[b];
            });
            state.allowed.push_back(std::move(allowed));
        }
        state.remaining_cost.resize(state.chosen.size() + 1);
        for (size_t i = state.chosen.size(); i-- > 0;)
            state.remaining_cost[i] = add_cost(matches[state.chosen[i]].place_cost[state.allowed[i].front()],
                                               state.remaining_cost[i + 1]);
        place(0, 0, state);
    }

    void place(size_t position, long long cost, Placement &state)
    {
        if (timeout() || (best && add_cost(cost, state.remaining_cost[position]) >= best->cost))
            return;
        if (position == state.chosen.size()) {
            std::vector<size_t> order;
            const auto append_chain = [&](size_t block) {
                while (block != absent) {
                    order.push_back(block);
                    block = state.next[block];
                }
            };
            if (program.entry != absent)
                append_chain(program.entry);
            for (size_t block = 0; block < program.block_ids.size(); ++block)
                if (state.previous[block] == absent && block != program.entry)
                    append_chain(block);
            best = Solution{cost, state.chosen, state.places, state.locations, std::move(order)};
            return;
        }
        const auto index = state.chosen[position];
        const auto &match = matches[index];
        const auto target = match.fallthrough;
        for (const auto block : state.allowed[position]) {
            bool new_edge = false;
            if (target != absent && state.next[block] != target) {
                if (target == program.entry || state.next[block] != absent || state.previous[target] != absent)
                    continue;
                size_t next = target;
                while (next != absent && next != block)
                    next = state.next[next];
                if (next == block)
                    continue;
                state.next[block] = target;
                state.previous[target] = block;
                new_edge = true;
            }
            state.places[index] = block;
            place(position + 1, add_cost(cost, match.place_cost[block]), state);
            if (new_edge) {
                state.next[block] = absent;
                state.previous[target] = absent;
            }
            if (timed_out)
                return;
        }
    }
};

Value universal(const mlvm_k_value *payload, const mlvm_k_value *options)
{
    const auto *program = get(payload, "program");
    auto normalized = normalize_program(program ? program : payload, get(payload, "locations"));
    const auto *raw_matches = get(payload, "matches");
    std::vector<Value> generated;
    std::vector<const mlvm_k_value *> inputs;
    if (is_array(raw_matches)) {
        inputs = items(raw_matches);
    } else {
        generated = identify_matches(normalized, get(payload, "patterns"));
        for (const auto &match : generated)
            inputs.push_back(match.get());
    }
    const auto optimize = value_string(get(options, "optimize"), value_string(get(payload, "optimize"), "execution"));
    const auto *timeout = get(options, "timeout_ms");
    const auto timeout_ms = nonnull(timeout) ? integral(timeout) : 0;
    if (timeout_ms < 0 || timeout_ms > std::numeric_limits<unsigned int>::max())
        throw std::invalid_argument("universal instruction selection timeout is out of range");
    const auto matches = normalize_matches(normalized, inputs, optimize == "size" || optimize == "code_size");
    return UniversalSolver(normalized, matches, timeout_ms).solve();
}

} // namespace

Value lower_immediates(const mlvm_k_value *payload, const mlvm_k_value *options)
{
    const auto *constraints = get(payload, "target_constraints");
    const mlvm_k_value *limit = nullptr;
    if (!constraints || constraints->kind == MLVM_K_OBJECT) {
        limit = get(constraints, "max_immediate");
        if (!limit)
            limit = get(options, "max_immediate");
    }
    const auto maximum = limit ? integral(limit) : 2147483647;
    auto output = array();
    auto diagnostics = array();
    for (const auto *input : instructions(payload)) {
        auto item = clone(input);
        if (const auto *value = get(input, "immediate")) {
            const auto immediate = integral(value);
            if (maximum < 0 || immediate < -maximum || immediate > maximum) {
                put(item.get(), "lowered", boolean(true));
                put(item.get(), "materialized", boolean(true));
                auto diagnostic = object();
                put(diagnostic.get(), "severity", string("note"));
                put(diagnostic.get(), "code", string("large-immediate"));
                put(diagnostic.get(), "instruction", clone(field(input, {"opcode", "op"})));
                push(diagnostics.get(), std::move(diagnostic));
            }
        }
        push(output.get(), std::move(item));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "changed", boolean(diagnostics->as.array.len != 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value isel(std::string_view, std::string_view operation,
           const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (operation == "cover_dag" && (truthy(get(payload, "universal")) ||
                                     get(payload, "matches") || mapping(get(payload, "program"))))
        return universal(payload, options);
    if (operation == "match_patterns" || operation == "cover_dag" ||
        operation == "tree_match" || operation == "apply_rule" || operation == "select_instructions")
        return simple_select(payload);
    if (operation == "tile_dag" || operation == "compute_tile_cost" ||
        operation == "cover_optimally" || operation == "build_tcost")
        return tile(payload);
    if (operation == "combine_ops" || operation == "match_fused_op" || operation == "simplify_sequence")
        return combine(payload);
    if (operation == "legalize_ir" || operation == "expand_pseudo" || operation == "lower_invalid" ||
        operation == "expand_pseudo_inst" || operation == "lower_const_pool" || operation == "materialize_large_imm")
        return lower_immediates(payload, options);
    return inspect_instructions(operation, payload);
}

} // namespace mlvm::bekern::detail
