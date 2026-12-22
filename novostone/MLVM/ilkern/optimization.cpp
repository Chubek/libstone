#include "detail.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <type_traits>
#include <utility>

namespace mlvm::ilkern::detail {
namespace {

using Json = const mlvm_k_value *;
using Names = std::vector<std::string>;
using NameSet = std::set<std::string>;
using Constants = std::map<std::string, long long>;
using NameMap = std::map<std::string, std::string>;

template<class... Fields>
Value record(Fields &&...fields)
{
    auto result = object();
    (put(result.get(), fields.first, std::move(fields.second)), ...);
    return result;
}

auto field(std::string_view key, Value value)
{
    return std::pair{key, std::move(value)};
}

Json either(Json node, std::string_view key, std::string_view alternate)
{
    if (auto value = get(node, key))
        return value;
    return get(node, alternate);
}

std::string scalar(Json value, std::string_view fallback = {})
{
    if (!value)
        return std::string(fallback);
    switch (value->kind) {
    case MLVM_K_STRING: return value->as.string;
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value->as.number);
        std::string out(buffer, result.ptr);
        if (std::isfinite(value->as.number) && out.find_first_of(".eE") == std::string::npos)
            out += ".0";
        return out;
    }
    case MLVM_K_BOOL: return value->as.boolean ? "True" : "False";
    case MLVM_K_NULL: return "None";
    default: throw std::invalid_argument("expected an IL scalar");
    }
}

std::string name(Json node, std::string_view fallback)
{
    return scalar(get(node, "name"), fallback);
}

std::string_view opcode(Json instruction)
{
    return text(either(instruction, "op", "opcode"), "nop");
}

std::string result_name(Json instruction)
{
    const auto value = get(instruction, "result");
    return value && value->kind != MLVM_K_NULL ? scalar(value) : "";
}

auto operands(Json instruction)
{
    return items(either(instruction, "operands", "args"));
}

Names names(const std::vector<Json> &values)
{
    Names result;
    for (auto value : values)
        result.push_back(scalar(value));
    return result;
}

template<class Range>
Value strings(const Range &values)
{
    auto result = array();
    for (const auto &value : values)
        push(result.get(), string(value));
    return result;
}

auto blocks(Json function) { return items(get(function, "blocks")); }
auto instructions(Json block) { return items(get(block, "instructions")); }
auto successors(Json block) { return names(items(get(block, "successors"))); }

template<class Visitor>
void each_instruction(Json function, Visitor visit)
{
    for (auto block : blocks(function))
        for (auto instruction : instructions(block))
            visit(instruction);
}

Value mapping(Json source)
{
    if (!source || source->kind == MLVM_K_NULL)
        return object();
    if (source->kind == MLVM_K_OBJECT)
        return clone(source);
    return record(field("data", clone(source)));
}

void default_field(mlvm_k_value *node, std::string_view key, Value value)
{
    if (!get(node, key))
        put(node, key, std::move(value));
}

Value normalized(Json source)
{
    auto result = module(source);
    auto functions = array();
    for (auto raw_function : items(get(result.get(), "functions"))) {
        auto function = mapping(raw_function);
        default_field(function.get(), "name", string("anonymous"));
        default_field(function.get(), "entry", string("entry"));
        default_field(function.get(), "locals", array());
        auto new_blocks = array();
        for (auto raw_block : blocks(raw_function)) {
            auto block = mapping(raw_block);
            default_field(block.get(), "name", string("entry"));
            default_field(block.get(), "predecessors", array());
            default_field(block.get(), "successors", array());
            auto new_instructions = array();
            for (auto raw_instruction : instructions(raw_block)) {
                auto instruction = mapping(raw_instruction);
                default_field(instruction.get(), "op", string(opcode(raw_instruction)));
                if (!get(instruction.get(), "operands")) {
                    if (auto args = get(raw_instruction, "args"))
                        put(instruction.get(), "operands", clone(args));
                    else
                        put(instruction.get(), "operands", array());
                }
                default_field(instruction.get(), "result", string(""));
                push(new_instructions.get(), std::move(instruction));
            }
            put(block.get(), "instructions", std::move(new_instructions));
            push(new_blocks.get(), std::move(block));
        }
        put(function.get(), "blocks", std::move(new_blocks));
        push(functions.get(), std::move(function));
    }
    put(result.get(), "functions", std::move(functions));
    return result;
}

Value unavailable_dependency(std::string_view operation)
{
    auto diagnostics = array();
    push(diagnostics.get(), record(field("code", string("unavailable-dependency")),
                                  field("severity", string("error")),
                                  field("message", string("No dependency executor is connected to this pass."))));
    return record(field("status", string("error")), field("operation", string(operation)),
                  field("value", clone(nullptr)), field("diagnostics", std::move(diagnostics)));
}

template<class Table>
Value table_value(const Table &table)
{
    auto result = object();
    for (const auto &[key, value] : table) {
        if constexpr (std::is_integral_v<typename Table::mapped_type>)
            put(result.get(), key, integer(value));
        else
            put(result.get(), key, string(value));
    }
    return result;
}

std::optional<long long> literal(Json value)
{
    if (value && value->kind == MLVM_K_INTEGER)
        return value->as.integer;
    return std::nullopt;
}

std::optional<long long> constant(Json value, const Constants &constants)
{
    if (auto number = literal(value))
        return number;
    if (const auto it = constants.find(scalar(value)); it != constants.end())
        return it->second;
    return std::nullopt;
}

Constants local_constants(Json function)
{
    Constants result;
    each_instruction(function, [&](Json instruction) {
        const auto op = opcode(instruction);
        if (op != "const" && op != "constant" && op != "literal")
            return;
        const auto value = literal(either(instruction, "value", "literal"));
        const auto dest = result_name(instruction);
        if (value && !dest.empty())
            result[dest] = *value;
    });
    return result;
}

const std::set<std::string_view> arithmetic{
    "add", "sub", "mul", "and", "or", "xor", "shl", "shr"};
const std::set<std::string_view> terminators{
    "branch", "cond_br", "br", "jnz", "jump", "ret", "return", "switch"};
const std::set<std::string_view> pure{
    "add", "sub", "mul", "neg", "and", "or", "xor", "not",
    "shl", "shr", "sar", "eq", "ne", "lt", "le", "gt", "ge", "mov", "copy", "const"};

bool has_side_effects(std::string_view op)
{
    static const std::set<std::string_view> effects{
        "store", "call", "invoke", "syscall", "fence", "atomic_rmw", "free"};
    return effects.contains(op) || op.starts_with("store_");
}

std::optional<long long> fold(Json instruction, const Constants &constants)
{
    const auto op = opcode(instruction);
    if (!arithmetic.contains(op))
        return std::nullopt;
    const auto args = operands(instruction);
    if (args.size() != 2)
        return std::nullopt;
    const auto left = constant(args[0], constants);
    const auto right = constant(args[1], constants);
    if (!left || !right)
        return std::nullopt;
    const auto a = *left;
    const auto b = *right;
    if (op == "and") return a & b;
    if (op == "or") return a | b;
    if (op == "xor") return a ^ b;
    long long value = 0;
    if (op == "add" && !__builtin_add_overflow(a, b, &value)) return value;
    if (op == "sub" && !__builtin_sub_overflow(a, b, &value)) return value;
    if (op == "mul" && !__builtin_mul_overflow(a, b, &value)) return value;
    if (op == "shr" && b >= 0)
        return b >= 63 ? (a < 0 ? -1 : 0) : a >> b;
    if (op == "shl" && b >= 0) {
        if (a == 0)
            return 0;
        if (b < 63 && !__builtin_mul_overflow(a, 1LL << b, &value))
            return value;
        if (b == 63 && a == -1)
            return std::numeric_limits<long long>::min();
    }
    return std::nullopt;
}

Value constant_pass(std::string_view op, Json input)
{
    auto mod = normalized(input);
    auto report = object();
    auto edges = array();
    auto states = object();
    long long count = 0;
    for (auto function : items(get(mod.get(), "functions"))) {
        auto constants = local_constants(function);
        const auto function_name = name(function, "anonymous");
        if (op == "propagate_constants")
            put(report.get(), function_name, table_value(constants));
        if (op == "solve_sccp") {
            auto state = object();
            for (int round = 0; round < 16; ++round) {
                bool changed = false;
                each_instruction(function, [&](Json instruction) {
                    const auto dest = result_name(instruction);
                    if (dest.empty())
                        return;
                    const auto code = opcode(instruction);
                    if (code == "const" || code == "constant" || code == "literal") {
                        if (auto value = literal(either(instruction, "value", "literal"))) {
                            put(state.get(), dest, integer(*value));
                            return;
                        }
                    }
                    if (auto value = fold(instruction, constants)) {
                        constants[dest] = *value;
                        if (literal(get(state.get(), dest)) != value)
                            changed = true;
                        put(state.get(), dest, integer(*value));
                    } else if (!get(state.get(), dest))
                        put(state.get(), dest, string("top"));
                });
                if (!changed)
                    break;
            }
            for (size_t i = 0; i < state->as.object.len; ++i)
                put(states.get(), function_name + "::" + state->as.object.keys[i],
                    clone(state->as.object.values[i]));
        }
        Names feasible;
        for (auto block : blocks(function)) {
            if (op == "prune_feasible_edges" || op == "solve_sccp") {
                auto targets = successors(block);
                const auto condition = get(block, "condition");
                if (targets.size() == 2 && condition && condition->kind != MLVM_K_NULL) {
                    if (const auto value = constant(condition, constants)) {
                        auto keep = targets[*value ? 0 : 1];
                        auto drop = targets[*value ? 1 : 0];
                        push(edges.get(), record(field("function", string(function_name)),
                                                field("block", string(name(block, "entry"))),
                                                field("kept", string(keep)),
                                                field("dropped", strings(drop == keep ? Names{} : Names{drop}))));
                        targets = {keep};
                    }
                }
                feasible.insert(feasible.end(), targets.begin(), targets.end());
                if (op == "prune_feasible_edges")
                    put(const_cast<mlvm_k_value *>(block), "successors", strings(targets));
                continue;
            }
            // These passes accept non-SSA input as well as SSA. Facts from a
            // different block or a later definition are not necessarily
            // available here, so only propagate facts established in order.
            constants.clear();
            for (auto instruction : instructions(block)) {
                auto *updated = const_cast<mlvm_k_value *>(instruction);
                const auto code = opcode(instruction);
                const auto dest = result_name(instruction);
                if (code == "const" || code == "constant" || code == "literal") {
                    if (!dest.empty()) {
                        constants.erase(dest);
                        if (auto value = literal(either(instruction, "value", "literal")))
                            constants[dest] = *value;
                    }
                    continue;
                }
                if (op == "fold_constants") {
                    const auto value = fold(instruction, constants);
                    if (!dest.empty())
                        constants.erase(dest);
                    if (!value)
                        continue;
                    if (!dest.empty())
                        constants[dest] = *value;
                    put(updated, "op", string("const"));
                    put(updated, "operands", array());
                    put(updated, "value", integer(*value));
                    ++count;
                    continue;
                }
                bool replaced = false;
                auto args = array();
                for (auto arg : operands(instruction)) {
                    auto it = constants.find(scalar(arg));
                    if (it != constants.end() && literal(arg) != it->second) {
                        push(args.get(), integer(it->second));
                        replaced = true;
                    } else
                        push(args.get(), clone(arg));
                }
                if (replaced) {
                    put(updated, "operands", std::move(args));
                    ++count;
                }
                if (!dest.empty())
                    constants.erase(dest);
            }
        }
        if (op == "solve_sccp")
            put(report.get(), function_name, strings(feasible));
    }
    if (op == "solve_sccp")
        return record(field("states", std::move(states)), field("feasible_edges", std::move(report)),
                      field("langsys", unavailable_dependency("propagate_constants")));
    if (op == "propagate_constants")
        return record(field("module", std::move(mod)), field("replaced", integer(count)),
                      field("constants", std::move(report)));
    if (op == "prune_feasible_edges")
        return record(field("module", std::move(mod)), field("pruned_edges", std::move(edges)));
    return record(field("module", std::move(mod)), field("folded", integer(count)),
                  field("langsys", unavailable_dependency(op)));
}

using BlockMap = std::map<std::string, Json>;

BlockMap block_map(Json function)
{
    BlockMap result;
    for (auto block : blocks(function))
        result.emplace(name(block, "entry"), block);
    return result;
}

std::string entry_name(Json function, const BlockMap &labels)
{
    const auto entry = scalar(get(function, "entry"), "entry");
    if (labels.contains(entry) || labels.empty())
        return entry;
    return name(blocks(function).front(), "entry");
}

NameSet reachable_from(const BlockMap &labels, std::string entry)
{
    Names pending{std::move(entry)};
    NameSet reached;
    while (!pending.empty()) {
        auto label = std::move(pending.back());
        pending.pop_back();
        const auto node = labels.find(label);
        if (node == labels.end() || !reached.insert(label).second)
            continue;
        for (auto &target : successors(node->second))
            pending.push_back(std::move(target));
    }
    return reached;
}

Value prune_unreachable(Value mod)
{
    auto dead = array();
    long long count = 0;
    for (auto function : items(get(mod.get(), "functions"))) {
        const auto labels = block_map(function);
        const auto live = reachable_from(labels, entry_name(function, labels));
        auto kept = array();
        Names removed;
        for (auto block : blocks(function)) {
            auto label = name(block, "entry");
            if (live.contains(label))
                push(kept.get(), clone(block));
            else
                removed.push_back(std::move(label));
        }
        if (!removed.empty()) {
            count += removed.size();
            push(dead.get(), record(field("function", string(name(function, "anonymous"))),
                                    field("blocks", strings(removed))));
        }
        put(const_cast<mlvm_k_value *>(function), "blocks", std::move(kept));
    }
    return record(field("module", std::move(mod)), field("dead_blocks", std::move(dead)),
                  field("pruned", integer(count)));
}

Value classify_effects(Json mod)
{
    std::map<std::string_view, std::map<std::string, long long>> counts;
    for (auto function : items(get(mod, "functions")))
        each_instruction(function, [&](Json instruction) {
            const auto op = opcode(instruction);
            const char *category = "unknown";
            if (terminators.contains(op)) category = "terminator";
            else if (has_side_effects(op)) category = "side_effect";
            else if (pure.contains(op)) category = "pure";
            ++counts[category][std::string(op)];
        });
    auto classification = object();
    auto pure_opcodes = array();
    for (const auto &[category, entries] : counts) {
        put(classification.get(), category, table_value(entries));
        if (category == "pure")
            for (const auto &[op, unused] : entries)
                push(pure_opcodes.get(), string(op));
    }
    return record(field("classification", std::move(classification)),
                  field("pure_opcodes", std::move(pure_opcodes)),
                  field("langsys", unavailable_dependency("classify_effects")),
                  field("fekern", unavailable_dependency("track_effects")));
}

NameSet dead_slots(Json function)
{
    NameSet allocations;
    each_instruction(function, [&](Json instruction) {
        const auto op = opcode(instruction);
        if (auto dest = result_name(instruction); !dest.empty() && (op == "alloca" || op == "alloc"))
            allocations.insert(std::move(dest));
    });
    each_instruction(function, [&](Json instruction) {
        const auto op = opcode(instruction);
        const auto args = names(operands(instruction));
        if (op == "load" || op == "store") {
            if (op == "load" && !args.empty())
                allocations.erase(args[0]);
            if (op == "store" && args.size() > 1)
                allocations.erase(args[1]);
            return;
        }
        for (const auto &arg : args)
            allocations.erase(arg);
    });
    return allocations;
}

NameSet used_values(Json function)
{
    NameSet result;
    const auto add = [&](Json value) {
        if (value && value->kind == MLVM_K_STRING)
            result.insert(scalar(value));
    };
    for (auto param : items(get(function, "params")))
        add(param->kind == MLVM_K_OBJECT ? get(param, "name") : param);
    for (auto block : blocks(function)) {
        add(get(block, "condition"));
        const auto terminator = get(block, "terminator");
        add(either(terminator, "condition", "cond"));
        add(either(terminator, "value", "src"));
        for (auto arg : operands(terminator))
            add(arg);
    }
    each_instruction(function, [&](Json instruction) {
        for (auto arg : operands(instruction))
            add(arg);
        for (auto key : {"callee", "condition", "cond", "ptr", "address"})
            add(get(instruction, key));
        if (opcode(instruction) == "ret" || opcode(instruction) == "return")
            add(either(instruction, "value", "src"));
        for (auto incoming : items(get(instruction, "incoming")))
            add(either(incoming, "value", "arg"));
    });
    return result;
}

std::string resolve(const NameMap &map, std::string key)
{
    NameSet seen{key};
    for (auto it = map.find(key); it != map.end(); it = map.find(key)) {
        if (!seen.insert(it->second).second)
            break;
        key = it->second;
    }
    return key;
}

NameMap copy_table(Json function)
{
    NameMap copies;
    each_instruction(function, [&](Json instruction) {
        const auto op = opcode(instruction);
        const auto args = operands(instruction);
        const auto dest = result_name(instruction);
        if ((op == "copy" || op == "mov") && args.size() == 1 && !dest.empty()) {
            auto source = resolve(copies, scalar(args[0]));
            if (source != dest)
                copies[dest] = std::move(source);
        }
    });
    return copies;
}

void substitute_copy(mlvm_k_value *node, std::string_view key, const NameMap &copies)
{
    const auto value = get(node, key);
    if (!value || value->kind != MLVM_K_STRING)
        return;
    auto source = resolve(copies, scalar(value));
    if (source != scalar(value))
        put(node, key, string(source));
}

Value dead_code_pass(std::string_view op, Json input)
{
    auto mod = normalized(input);
    if (op == "prune_unreachable")
        return prune_unreachable(std::move(mod));
    if (op == "classify_effects")
        return classify_effects(mod.get());
    const bool eliminate = op == "eliminate_dead_code";
    const bool stores = op == "remove_dead_stores";
    auto report = object();
    long long count = 0;
    for (auto function : items(get(mod.get(), "functions"))) {
        auto used = eliminate ? used_values(function) : NameSet{};
        const auto slots = stores ? dead_slots(function) : NameSet{};
        const auto copies = eliminate || stores ? NameMap{} : copy_table(function);
        if (stores)
            put(report.get(), name(function, "anonymous"), strings(slots));
        else if (!eliminate)
            report = table_value(copies);
        for (auto block : blocks(function)) {
            auto kept = array();
            for (auto instruction : instructions(block)) {
                const auto code = opcode(instruction);
                const auto dest = result_name(instruction);
                const auto args = operands(instruction);
                if ((eliminate && !dest.empty() && !used.contains(dest) && pure.contains(code)) ||
                    (stores && code == "store" && !args.empty() && slots.contains(scalar(args[0])))) {
                    ++count;
                    continue;
                }
                auto updated = clone(instruction);
                if (!eliminate && !stores) {
                    auto substitutions = array();
                    bool changed = false;
                    for (auto arg : args) {
                        const auto original = scalar(arg);
                        const auto source = resolve(copies, original);
                        changed |= source != original;
                        push(substitutions.get(), source != original ? string(source) : clone(arg));
                    }
                    if (changed) {
                        ++count;
                        put(updated.get(), "operands", std::move(substitutions));
                    }
                    for (auto key : {"condition", "cond", "ptr", "address"})
                        substitute_copy(updated.get(), key, copies);
                    for (auto incoming : items(get(updated.get(), "incoming"))) {
                        auto *edge = const_cast<mlvm_k_value *>(incoming);
                        substitute_copy(edge, "value", copies);
                        substitute_copy(edge, "arg", copies);
                    }
                    if ((code == "copy" || code == "mov") && copies.contains(dest))
                        continue;
                }
                push(kept.get(), std::move(updated));
            }
            auto *updated = const_cast<mlvm_k_value *>(block);
            put(updated, "instructions", std::move(kept));
            if (!copies.empty()) {
                substitute_copy(updated, "condition", copies);
                if (auto term = get(updated, "terminator"))
                    for (auto key : {"condition", "cond", "value", "src"})
                        substitute_copy(term, key, copies);
            }
        }
        // A single sweep leaves chains of now-unused definitions behind.
        // Iterate because removing one pure instruction can make its inputs dead.
        if (eliminate) {
            long long removed;
            do {
                removed = 0;
                used = used_values(function);
                for (auto block : blocks(function)) {
                    auto kept = array();
                    for (auto instruction : instructions(block)) {
                        const auto dest = result_name(instruction);
                        if (!dest.empty() && !used.contains(dest) && pure.contains(opcode(instruction))) {
                            ++removed;
                            continue;
                        }
                        push(kept.get(), clone(instruction));
                    }
                    put(const_cast<mlvm_k_value *>(block), "instructions", std::move(kept));
                }
                count += removed;
            } while (removed);
        }
    }
    auto result = record(field("module", std::move(mod)),
                         field("langsys", unavailable_dependency(op)));
    if (stores) {
        put(result.get(), "removed_stores", integer(count));
        put(result.get(), "dead_slots", std::move(report));
    } else if (eliminate)
        put(result.get(), "removed", integer(count));
    else {
        put(result.get(), "collapsed", integer(count));
        put(result.get(), "copy_table", std::move(report));
    }
    return result;
}

bool numberable(std::string_view op)
{
    return arithmetic.contains(op) || op == "copy" || op == "mov";
}

std::map<std::string, NameSet> dominators_of(Json function);

Value value_numbering(std::string_view op, Json input)
{
    auto mod = normalized(input);
    auto report = object();
    long long total = 0;
    for (auto function : items(get(mod.get(), "functions"))) {
        using Expression = std::tuple<std::string, bool, Names>;
        if (op == "find_common_subexpressions") {
            std::map<Expression, long long> counts;
            std::vector<Expression> order;
            each_instruction(function, [&](Json instruction) {
                if (!numberable(opcode(instruction)))
                    return;
                Expression key{std::string(opcode(instruction)), false, names(operands(instruction))};
                if (++counts[key] == 1)
                    order.push_back(std::move(key));
            });
            auto repeated = array();
            for (const auto &key : order) {
                if (counts.at(key) == 1)
                    continue;
                auto expression = array();
                push(expression.get(), string(std::get<0>(key)));
                push(expression.get(), strings(std::get<2>(key)));
                push(repeated.get(), record(field("expression", std::move(expression)),
                                            field("count", integer(counts.at(key)))));
                ++total;
            }
            put(report.get(), name(function, "anonymous"), std::move(repeated));
            continue;
        }
        const auto dominators = dominators_of(function);
        Constants table;
        struct Numbered {
            long long number;
            std::vector<std::pair<std::string, std::string>> definitions;
        };
        std::map<Expression, Numbered> seen;
        long long next_number = 0;
        for (auto block : blocks(function)) {
            const auto label = name(block, "entry");
            const auto dom = dominators.find(label);
            auto numbered = array();
            for (auto instruction : instructions(block)) {
                auto updated = clone(instruction);
                const auto dest = result_name(instruction);
                const auto code = opcode(instruction);
                if (!dest.empty() && numberable(code)) {
                    auto args = names(operands(instruction));
                    for (auto &arg : args)
                        if (const auto it = table.find(arg); it != table.end())
                            arg = "vn" + std::to_string(it->second);
                    const auto constant_value = either(instruction, "value", "literal");
                    const bool has_literal = constant_value && constant_value->kind != MLVM_K_NULL;
                    Expression key{std::string(code), has_literal,
                                   has_literal ? Names{scalar(constant_value)} : std::move(args)};
                    auto [it, inserted] = seen.try_emplace(std::move(key), Numbered{next_number, {}});
                    next_number += inserted;
                    auto &definitions = it->second.definitions;
                    const auto available = std::ranges::find_if(definitions, [&](const auto &definition) {
                        return definition.first == label ||
                               (dom != dominators.end() && dom->second.contains(definition.first));
                    });
                    table[dest] = it->second.number;
                    if (available != definitions.end() && available->second != dest) {
                        ++total;
                        updated = record(field("op", string("copy")), field("result", string(dest)),
                                         field("operands", strings(Names{available->second})));
                    } else
                        definitions.emplace_back(label, dest);
                } else if (!dest.empty())
                    table[dest] = next_number++;
                push(numbered.get(), std::move(updated));
            }
            put(const_cast<mlvm_k_value *>(block), "instructions", std::move(numbered));
        }
        put(report.get(), name(function, "anonymous"), table_value(table));
    }
    if (op == "find_common_subexpressions")
        return record(field("common_subexpressions", std::move(report)), field("total", integer(total)),
                      field("langsys", unavailable_dependency(op)));
    if (op == "assign_value_numbers")
        return record(field("value_numbers", std::move(report)),
                      field("langsys", unavailable_dependency("assign_values")));
    if (op == "fold_equivalences")
        return record(field("module", std::move(mod)), field("redundant", integer(total)),
                      field("langsys", unavailable_dependency("merge_equivalences")));
    return record(field("module", std::move(mod)), field("value_table", std::move(report)),
                  field("reused", integer(total)));
}

double number(Json value, double fallback)
{
    if (!value)
        return fallback;
    if (value->kind == MLVM_K_NUMBER)
        return value->as.number;
    if (auto n = literal(value))
        return static_cast<double>(*n);
    if (value->kind == MLVM_K_BOOL)
        return value->as.boolean;
    if (value->kind == MLVM_K_STRING) {
        std::string source(value->as.string);
        size_t used = 0;
        try {
            double result = std::stod(source, &used);
            if (source.find_first_not_of(" \t\r\n", used) == std::string::npos)
                return result;
        } catch (const std::logic_error &) {
        }
    }
    throw std::invalid_argument("expected a number");
}

long long limit(Json value, long long fallback)
{
    if (auto n = literal(value))
        return *n;
    if (value && value->kind == MLVM_K_STRING) {
        std::string source(value->as.string);
        size_t used = 0;
        try {
            const auto result = std::stoll(source, &used);
            if (source.find_first_not_of(" \t\r\n", used) == std::string::npos)
                return result;
        } catch (const std::logic_error &) {
        }
        throw std::invalid_argument("expected an integer limit");
    }
    const auto n = number(value, static_cast<double>(fallback));
    if (!std::isfinite(n) || n < -0x1p63 || n >= 0x1p63)
        throw std::invalid_argument("expected an integer limit");
    return static_cast<long long>(n);
}

std::string callee(Json instruction)
{
    if (const auto target = either(instruction, "callee", "fn"))
        return scalar(target);
    const auto args = operands(instruction);
    return args.empty() ? "unknown" : scalar(args.front());
}

struct Calls {
    BlockMap functions;
    Names order;
    std::map<std::string, Names> targets;
    std::vector<std::pair<std::string, std::string>> edges;
    std::vector<NameSet> components;
    NameSet recursive;
    NameSet leaves;
};

Calls call_graph(Json mod)
{
    Calls graph;
    for (auto function : items(get(mod, "functions"))) {
        const auto label = name(function, "anonymous");
        if (!graph.functions.contains(label))
            graph.order.push_back(label);
        graph.functions[label] = function;
    }
    Names nodes;
    const auto add_node = [&](const std::string &node) {
        if (graph.targets.try_emplace(node).second)
            nodes.push_back(node);
    };
    for (const auto &caller : graph.order) {
        add_node(caller);
        each_instruction(graph.functions.at(caller), [&](Json instruction) {
            if (opcode(instruction) != "call")
                return;
            auto target = callee(instruction);
            graph.edges.emplace_back(caller, target);
            add_node(target);
            auto &outgoing = graph.targets.at(caller);
            if (std::ranges::find(outgoing, target) == outgoing.end())
                outgoing.push_back(std::move(target));
        });
    }
    std::map<std::string, size_t> indices, low;
    Names stack;
    NameSet on_stack;
    std::function<void(const std::string &)> visit = [&](const std::string &node) {
        low[node] = indices.size();
        indices[node] = low[node];
        stack.push_back(node);
        on_stack.insert(node);
        for (const auto &target : graph.targets.at(node)) {
            if (!indices.contains(target)) {
                visit(target);
                low[node] = std::min(low[node], low[target]);
            } else if (on_stack.contains(target))
                low[node] = std::min(low[node], indices[target]);
        }
        if (low[node] != indices[node])
            return;
        auto &component = graph.components.emplace_back();
        for (;;) {
            auto member = std::move(stack.back());
            stack.pop_back();
            on_stack.erase(member);
            component.insert(member);
            if (member == node)
                break;
        }
        if (component.size() > 1 || std::ranges::find(graph.targets.at(node), node) != graph.targets.at(node).end())
            graph.recursive.insert(component.begin(), component.end());
    };
    for (const auto &node : nodes)
        if (!indices.contains(node))
            visit(node);
    for (const auto &node : graph.order)
        if (graph.targets.at(node).empty())
            graph.leaves.insert(node);
    return graph;
}

Value describe_call_graph(Json mod)
{
    const auto graph = call_graph(mod);
    auto edges = array();
    for (const auto &[from, to] : graph.edges)
        push(edges.get(), strings(Names{from, to}));
    auto result = record(field("edges", std::move(edges)));
    if (!graph.functions.empty()) {
        auto components = array();
        for (const auto &component : graph.components)
            push(components.get(), strings(component));
        put(result.get(), "sccs", std::move(components));
        put(result.get(), "recursive", strings(graph.recursive));
        put(result.get(), "leaves", strings(graph.leaves));
    }
    return record(field("call_graph", std::move(result)));
}

Value jump(std::string_view target)
{
    return record(field("op", string("jump")), field("target", string(target)));
}

void remap_names(mlvm_k_value *node, const NameMap &map,
                 std::initializer_list<std::string_view> keys)
{
    for (const auto key : keys) {
        const auto value = get(node, key);
        if (!value || value->kind != MLVM_K_STRING)
            continue;
        if (auto it = map.find(scalar(value)); it != map.end())
            put(node, key, string(it->second));
    }
}

void remap_successors(mlvm_k_value *block, const NameMap &map)
{
    auto targets = successors(block);
    for (auto &target : targets)
        if (auto it = map.find(target); it != map.end())
            target = it->second;
    put(block, "successors", strings(targets));
    if (auto term = get(block, "terminator"))
        remap_names(term, map, {"target", "true_target", "false_target"});
}

void remap_phi(mlvm_k_value *block, const NameMap &map)
{
    for (auto instruction : instructions(block))
        if (opcode(instruction) == "phi")
            for (auto incoming : items(get(instruction, "incoming")))
                remap_names(const_cast<mlvm_k_value *>(incoming), map, {"block", "from"});
}

// Keep explicit predecessor lists consistent when a transform changes edges.
void refresh_predecessors(mlvm_k_value *function)
{
    std::map<std::string, Names> predecessors;
    for (auto block : blocks(function))
        for (const auto &target : successors(block))
            predecessors[target].push_back(name(block, "entry"));
    for (auto block : blocks(function))
        put(const_cast<mlvm_k_value *>(block), "predecessors", strings(predecessors[name(block, "entry")]));
}

Value thread_jumps(Value mod)
{
    auto threaded = array();
    long long total = 0;
    for (auto function : items(get(mod.get(), "functions"))) {
        const auto labels = block_map(function);
        const auto entry = entry_name(function, labels);
        // Removing a forwarding block that feeds a phi requires a corresponding
        // SSA rewrite. Keep such blocks and all cyclic forwarding chains intact.
        NameMap candidates;
        for (auto block : blocks(function)) {
            const auto label = name(block, "entry");
            const auto targets = successors(block);
            if (label == entry || !instructions(block).empty() || targets.size() != 1)
                continue;
            const auto target = labels.find(targets[0]);
            if (target == labels.end())
                continue;
            const auto body = instructions(target->second);
            if (std::ranges::none_of(body, [](Json instruction) { return opcode(instruction) == "phi"; }))
                candidates[label] = targets[0];
        }
        NameMap redirects;
        for (const auto &[label, target] : candidates) {
            const auto destination = resolve(candidates, target);
            if (!candidates.contains(destination))
                redirects[label] = destination;
        }
        if (redirects.empty())
            continue;
        auto kept = array();
        for (auto block : blocks(function)) {
            const auto label = name(block, "entry");
            if (auto it = redirects.find(label); it != redirects.end()) {
                ++total;
                push(threaded.get(), record(field("function", string(name(function, "anonymous"))),
                                            field("through", string(label)), field("to", string(it->second))));
                continue;
            }
            auto updated = clone(block);
            remap_successors(updated.get(), redirects);
            push(kept.get(), std::move(updated));
        }
        auto *updated = const_cast<mlvm_k_value *>(function);
        put(updated, "blocks", std::move(kept));
        refresh_predecessors(updated);
    }
    return record(field("module", std::move(mod)), field("threaded", std::move(threaded)),
                  field("total", integer(total)), field("langsys", unavailable_dependency("validate_input")));
}

Value outline_cold(Value mod, Json payload)
{
    const auto threshold = number(get(payload, "cold_threshold"), 0.1);
    auto cold = array();
    for (auto function : items(get(mod.get(), "functions"))) {
        for (auto block : blocks(function)) {
            const auto frequency = number(get(block, "frequency"), 1.0);
            if (!(frequency < threshold))
                continue;
            const auto label = name(block, "entry");
            push(cold.get(), record(field("function", string(name(function, "anonymous"))),
                                    field("block", string(label)),
                                    field("frequency", owned(mlvm_k_number(frequency)))));
            put(const_cast<mlvm_k_value *>(block), "outlined", boolean(true));
        }
    }
    return record(field("module", std::move(mod)), field("cold_candidates", std::move(cold)),
                  field("threshold", owned(mlvm_k_number(threshold))),
                  field("langsys", unavailable_dependency("find_cold_region")));
}

Value remap_operand(Json operand, const NameMap &variables)
{
    if (operand && operand->kind == MLVM_K_STRING)
        if (auto it = variables.find(scalar(operand)); it != variables.end())
            return string(it->second);
    return clone(operand);
}

bool inline_site(mlvm_k_value *caller, Json site_block, size_t position,
                 Json callee_function, long long serial)
{
    const auto callee_blocks = block_map(callee_function);
    if (callee_blocks.empty())
        return false;
    const auto callee_name = name(callee_function, "anonymous");
    const auto site_label = name(site_block, "entry");
    const auto existing = block_map(caller);
    NameSet caller_values;
    for (auto param : items(get(caller, "params")))
        caller_values.insert(scalar(param->kind == MLVM_K_OBJECT ? get(param, "name") : param));
    each_instruction(caller, [&](Json instruction) {
        if (auto dest = result_name(instruction); !dest.empty())
            caller_values.insert(std::move(dest));
    });
    NameSet callee_values;
    each_instruction(callee_function, [&](Json instruction) {
        if (auto dest = result_name(instruction); !dest.empty())
            callee_values.insert(std::move(dest));
    });
    // An exit without an explicit return may be a trap or an unreachable
    // terminator. Turning it into a return changes program behavior.
    bool has_return = false;
    for (auto block : blocks(callee_function)) {
        const auto body = instructions(block);
        const auto term = get(block, "terminator");
        const bool returns = opcode(term) == "return" || opcode(term) == "ret" ||
            (!body.empty() && (opcode(body.back()) == "return" || opcode(body.back()) == "ret"));
        if (successors(block).empty() && !returns)
            return false;
        has_return |= returns;
    }
    if (!has_return)
        return false;
    NameMap labels;
    std::string post;
    std::string suffix;
    for (;;) {
        suffix = "__in_" + callee_name + "_" + std::to_string(serial);
        post = site_label + "__post_" + std::to_string(serial);
        if (!existing.contains(post) &&
            std::ranges::none_of(callee_values, [&](const auto &value) {
                return caller_values.contains(value + suffix);
            }) &&
            std::ranges::none_of(callee_blocks, [&](const auto &entry) {
                return existing.contains(entry.first + suffix);
            }))
            break;
        ++serial;
    }
    for (const auto &[label, unused] : callee_blocks)
        labels[label] = label + suffix;
    const auto site_instructions = instructions(site_block);
    const auto call = site_instructions[position];
    auto args = operands(call);
    if (!either(call, "callee", "fn") && !args.empty())
        args.erase(args.begin());
    Names params;
    for (auto param : items(get(callee_function, "params")))
        params.push_back(scalar(param->kind == MLVM_K_OBJECT ? get(param, "name") : param));
    if (params.size() != args.size())
        return false;
    NameMap variables;
    each_instruction(callee_function, [&](Json instruction) {
        if (const auto dest = result_name(instruction); !dest.empty())
            variables[dest] = dest + suffix;
    });
    std::map<std::string, Json> actuals;
    for (size_t i = 0; i < params.size(); ++i)
        actuals[params[i]] = args[i];
    const auto rename = [&](Json value) {
        if (value && value->kind == MLVM_K_STRING)
            if (auto it = actuals.find(scalar(value)); it != actuals.end())
                return clone(it->second);
        return remap_operand(value, variables);
    };
    auto cloned = array();
    auto incoming = array();
    Value return_value;
    size_t returns = 0;
    for (auto original : blocks(callee_function)) {
        auto block = clone(original);
        const auto label = labels.at(name(original, "entry"));
        put(block.get(), "name", string(label));
        remap_successors(block.get(), labels);
        remap_phi(block.get(), labels);
        if (auto cond = get(block.get(), "condition"))
            put(block.get(), "condition", rename(cond));
        auto term = get(block.get(), "terminator");
        if (auto cond = either(term, "cond", "condition"))
            put(term, get(term, "cond") ? "cond" : "condition", rename(cond));
        auto body = array();
        auto raw_body = instructions(block.get());
        Json ret = nullptr;
        bool returns_here = opcode(term) == "return" || opcode(term) == "ret";
        if (returns_here)
            ret = either(term, "value", "src");
        for (auto item : raw_body) {
            auto updated = clone(item);
            if (opcode(item) == "return" || opcode(item) == "ret") {
                const auto values = operands(item);
                ret = values.empty() ? get(item, "value") : values.front();
                returns_here = true;
                break;
            }
            auto renamed_args = array();
            for (auto operand : operands(item))
                push(renamed_args.get(), rename(operand));
            put(updated.get(), "operands", std::move(renamed_args));
            remap_names(updated.get(), variables, {"result"});
            for (auto key : {"condition", "ptr", "address"})
                if (auto value = get(item, key))
                    put(updated.get(), key, rename(value));
            for (auto entry : items(get(updated.get(), "incoming"))) {
                if (auto value = either(entry, "value", "arg"))
                    put(const_cast<mlvm_k_value *>(entry), "value", rename(value));
            }
            push(body.get(), std::move(updated));
        }
        if (returns_here) {
            ++returns;
            if (ret) {
                return_value = rename(ret);
                push(incoming.get(), record(field("block", string(label)),
                                            field("value", clone(return_value.get()))));
            }
            put(block.get(), "successors", strings(Names{post}));
            put(block.get(), "terminator", jump(post));
        }
        put(block.get(), "instructions", std::move(body));
        push(cloned.get(), std::move(block));
    }
    const auto dest = result_name(call);
    if (!dest.empty() && incoming->as.array.len != returns)
        return false;
    auto remainder = array();
    if (!dest.empty() && returns == 1) {
        auto args = array();
        push(args.get(), std::move(return_value));
        push(remainder.get(), record(field("op", string("mov")), field("result", string(dest)),
                                     field("operands", std::move(args))));
    } else if (!dest.empty() && returns > 1)
        push(remainder.get(), record(field("op", string("phi")), field("result", string(dest)),
                                     field("incoming", std::move(incoming))));
    for (size_t i = position + 1; i < site_instructions.size(); ++i)
        push(remainder.get(), clone(site_instructions[i]));
    auto post_block = clone(site_block);
    put(post_block.get(), "name", string(post));
    put(post_block.get(), "instructions", std::move(remainder));
    const auto original_targets = successors(site_block);
    auto result = array();
    for (auto original : blocks(caller)) {
        auto block = clone(original);
        const auto label = name(original, "entry");
        if (std::ranges::find(original_targets, label) != original_targets.end())
            remap_phi(block.get(), {{site_label, post}});
        if (original == site_block) {
            auto prefix = array();
            for (size_t i = 0; i < position; ++i)
                push(prefix.get(), clone(instructions(block.get())[i]));
            const auto &entry = labels.at(entry_name(callee_function, callee_blocks));
            put(block.get(), "instructions", std::move(prefix));
            put(block.get(), "successors", strings(Names{entry}));
            put(block.get(), "terminator", jump(entry));
        }
        push(result.get(), std::move(block));
    }
    for (auto block : items(cloned.get()))
        push(result.get(), clone(block));
    push(result.get(), std::move(post_block));
    put(caller, "blocks", std::move(result));
    refresh_predecessors(caller);
    return true;
}

Value inline_calls(Value mod, Json payload)
{
    const auto max_rounds = limit(get(payload, "max_rounds"), 10);
    const auto max_size = limit(get(payload, "max_callee_size"), 40);
    auto diagnostics = array();
    long long inlined = 0, spent = 0, rounds = 0;
    while (rounds < max_rounds && rounds < 6) {
        ++rounds;
        const auto graph = call_graph(mod.get());
        bool progress = false;
        for (const auto &caller_name : graph.order) {
            if (rounds > 5)
                break;
            const auto caller = graph.functions.at(caller_name);
            bool done = false;
            for (auto block : blocks(caller)) {
                const auto body = instructions(block);
                for (size_t index = 0; index < body.size(); ++index) {
                    if (opcode(body[index]) != "call")
                        continue;
                    const auto target = callee(body[index]);
                    const auto it = graph.functions.find(target);
                    if (it == graph.functions.end() || graph.recursive.contains(target))
                        continue;
                    long long cost = 0;
                    each_instruction(it->second, [&](Json instruction) {
                        cost += opcode(instruction) != "phi";
                    });
                    if (cost > 8000 - spent || max_size < 0 ||
                        (graph.leaves.contains(target) ? (cost + 1) / 2 : cost) > max_size)
                        continue;
                    const auto label = name(block, "entry");
                    if (!inline_site(const_cast<mlvm_k_value *>(caller), block, index, it->second, inlined + 1))
                        continue;
                    ++inlined;
                    spent += cost;
                    push(diagnostics.get(), string("[INFO] Inlining " + target + " into " +
                                                  caller_name + "@" + label + ": Successfully inlined callee body"));
                    done = true;
                    break;
                }
                if (done)
                    break;
            }
            progress |= done;
        }
        if (!progress)
            break;
    }
    auto report = record(field("inlined_sites", integer(inlined)), field("eliminated_calls", integer(0)),
                         field("rounds", integer(rounds)), field("ok", boolean(true)),
                         field("diagnostics", std::move(diagnostics)));
    return record(field("module", std::move(mod)), field("report", std::move(report)));
}

struct Loop {
    std::string header;
    NameSet body;
    NameSet exits;
};

struct LoopGraph {
    BlockMap labels;
    std::map<std::string, Names> predecessors;
    std::map<std::string, NameSet> dominators;
    std::vector<Loop> loops;
};

LoopGraph natural_loops(Json function)
{
    LoopGraph graph;
    graph.labels = block_map(function);
    const auto entry = entry_name(function, graph.labels);
    const auto reachable = reachable_from(graph.labels, entry);
    for (auto block : blocks(function)) {
        const auto label = name(block, "entry");
        if (!reachable.contains(label))
            continue;
        graph.dominators[label] = label == entry ? NameSet{label} : reachable;
        for (const auto &target : successors(block))
            if (reachable.contains(target))
                graph.predecessors[target].push_back(label);
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto &[label, dominators] : graph.dominators) {
            if (label == entry)
                continue;
            NameSet intersection = reachable;
            for (const auto &source : graph.predecessors[label]) {
                NameSet common;
                std::ranges::set_intersection(intersection, graph.dominators.at(source),
                                              std::inserter(common, common.end()));
                intersection = std::move(common);
            }
            intersection.insert(label);
            if (dominators != intersection) {
                dominators = std::move(intersection);
                changed = true;
            }
        }
    }
    std::map<std::string, size_t> headers;
    for (auto block : blocks(function)) {
        const auto tail = name(block, "entry");
        if (!reachable.contains(tail))
            continue;
        for (const auto &header : successors(block)) {
            if (!graph.dominators.at(tail).contains(header))
                continue;
            const auto [it, inserted] = headers.try_emplace(header, graph.loops.size());
            if (inserted)
                graph.loops.push_back({header, {header}, {}});
            auto &loop = graph.loops[it->second];
            Names pending{tail};
            while (!pending.empty()) {
                auto label = std::move(pending.back());
                pending.pop_back();
                if (!loop.body.insert(label).second)
                    continue;
                for (const auto &pred : graph.predecessors[label])
                    pending.push_back(pred);
            }
        }
    }
    for (auto &loop : graph.loops)
        for (const auto &label : loop.body)
            for (const auto &target : successors(graph.labels.at(label)))
                if (!loop.body.contains(target))
                    loop.exits.insert(label);
    return graph;
}

std::map<std::string, NameSet> dominators_of(Json function)
{
    return natural_loops(function).dominators;
}

struct Invariant {
    std::string block;
    long long index;
    Json instruction;
};

std::vector<Invariant> invariants(Json function, const Loop &loop)
{
    NameSet definitions;
    for (auto block : blocks(function)) {
        if (!loop.body.contains(name(block, "entry")))
            continue;
        for (auto instruction : instructions(block))
            if (auto dest = result_name(instruction); !dest.empty())
                definitions.insert(std::move(dest));
    }
    std::vector<Invariant> candidates;
    NameSet available;
    size_t previous;
    do {
        previous = candidates.size();
        for (auto block : blocks(function)) {
            const auto label = name(block, "entry");
            if (!loop.body.contains(label))
                continue;
            long long index = -1;
            for (auto instruction : instructions(block)) {
                ++index;
                const auto op = opcode(instruction);
                const auto dest = result_name(instruction);
                // Unknown operations, including loads and calls not listed in
                // the effect table, must never be treated as loop invariant.
                if (dest.empty() || available.contains(dest) || !pure.contains(op))
                    continue;
                const auto args = operands(instruction);
                const auto invariant = [&](Json value) {
                    if (!value || value->kind != MLVM_K_STRING)
                        return true;
                    const auto var = scalar(value);
                    return !definitions.contains(var) || available.contains(var);
                };
                if (!std::ranges::all_of(args, invariant) || !invariant(get(instruction, "ptr")) ||
                    !invariant(get(instruction, "address")))
                    continue;
                available.insert(dest);
                candidates.push_back({label, index, instruction});
            }
        }
    } while (previous != candidates.size());
    return candidates;
}

bool safe_to_speculate(Json instruction)
{
    const auto op = opcode(instruction);
    if (pure.contains(op))
        return true;
    if (op != "div" && op != "mod" && op != "sdiv" && op != "udiv" && op != "srem" && op != "urem")
        return false;
    const auto args = operands(instruction);
    if (args.size() < 2)
        return false;
    return literal(args[1]).value_or(0) > 0;
}

struct Preheader {
    std::string label;
    bool created;
};

Preheader ensure_preheader(mlvm_k_value *function, const Loop &loop, long long &counter)
{
    auto labels = block_map(function);
    const auto entry = entry_name(function, labels);
    NameSet incoming_blocks;
    for (const auto &[label, block] : labels) {
        const auto targets = successors(block);
        if (!loop.body.contains(label) && std::ranges::find(targets, loop.header) != targets.end())
            incoming_blocks.insert(label);
    }
    if (incoming_blocks.size() == 1 && entry != loop.header) {
        const auto &label = *incoming_blocks.begin();
        if (successors(labels.at(label)) == Names{loop.header})
            return {label, false};
    }
    std::string label;
    do {
        label = "__licm_preheader_" + loop.header + "_" + std::to_string(counter++);
    } while (labels.contains(label));
    for (const auto &pred : incoming_blocks)
        remap_successors(const_cast<mlvm_k_value *>(labels.at(pred)), {{loop.header, label}});
    auto preheader_instructions = array();
    for (auto instruction : instructions(labels.at(loop.header))) {
        if (opcode(instruction) != "phi")
            continue;
        auto incoming = array();
        auto from_outside = array();
        NameSet values;
        auto *phi = const_cast<mlvm_k_value *>(instruction);
        for (auto edge : items(get(phi, "incoming"))) {
            if (incoming_blocks.contains(scalar(either(edge, "block", "from")))) {
                values.insert(scalar(either(edge, "value", "arg")));
                push(from_outside.get(), clone(edge));
            } else
                push(incoming.get(), clone(edge));
        }
        if (values.empty())
            continue;
        auto value = clone(either(items(from_outside.get()).front(), "value", "arg"));
        if (values.size() > 1) {
            const auto merged = result_name(instruction) + "__ph_merge";
            value = string(merged);
            push(preheader_instructions.get(), record(field("op", string("phi")),
                 field("result", string(merged)), field("incoming", std::move(from_outside))));
        }
        push(incoming.get(), record(field("block", string(label)), field("value", std::move(value))));
        put(phi, "incoming", std::move(incoming));
    }
    push(get(function, "blocks"), record(field("name", string(label)),
         field("instructions", std::move(preheader_instructions)),
         field("successors", strings(Names{loop.header})), field("terminator", jump(loop.header))));
    if (entry == loop.header)
        put(function, "entry", string(label));
    refresh_predecessors(function);
    return {label, true};
}

void find_unswitch_candidates(Json function, const Loop &loop, mlvm_k_value *report)
{
    NameMap origins;
    for (auto block : blocks(function))
        for (auto instruction : instructions(block))
            if (auto dest = result_name(instruction); !dest.empty())
                origins[dest] = name(block, "entry");
    for (auto block : blocks(function)) {
        const auto label = name(block, "entry");
        if (!loop.body.contains(label))
            continue;
        const auto condition = [&] {
            if (auto value = get(block, "condition"))
                return value;
            return either(get(block, "terminator"), "cond", "condition");
        }();
        NameSet reported;
        const auto append = [&](Json value) {
            if (!value)
                return;
            const auto cond = scalar(value);
            const auto origin = origins.find(cond);
            if (origin != origins.end() && !loop.body.contains(origin->second) && reported.insert(cond).second)
                push(report, record(field("function", string(name(function, "anonymous"))),
                     field("loop_header", string(loop.header)), field("block", string(label)),
                     field("condition", string(cond)), field("defined_outside", string(origin->second))));
        };
        append(condition);
        for (auto instruction : instructions(block)) {
            const auto op = opcode(instruction);
            if (op != "branch" && op != "cond_br" && op != "jnz")
                continue;
            auto cond = either(instruction, "cond", "condition");
            const auto args = operands(instruction);
            append(cond ? cond : (args.empty() ? nullptr : args.front()));
        }
    }
}

Value loop_pass(std::string_view op, Value mod)
{
    auto analysis = object();
    auto report = array();
    long long total = 0, processed = 0, created = 0, hoist_counter = 1;
    for (auto raw_function : items(get(mod.get(), "functions"))) {
        auto *function = const_cast<mlvm_k_value *>(raw_function);
        auto graph = natural_loops(function);
        auto candidates = array();
        const auto function_name = name(function, "anonymous");
        long long header_counter = 0;
        if (op == "hoist_invariants")
            std::ranges::stable_sort(graph.loops, {}, [](const Loop &loop) { return loop.body.size(); });
        for (const auto &loop : graph.loops) {
            if (op == "ensure_preheader") {
                const auto preheader = ensure_preheader(function, loop, header_counter);
                push(report.get(), record(field("function", string(function_name)),
                     field("header", string(loop.header)), field("preheader", string(preheader.label))));
                continue;
            }
            if (op == "unswitch_loop") {
                find_unswitch_candidates(function, loop, report.get());
                continue;
            }
            auto found = invariants(function, loop);
            if (op == "find_invariants") {
                for (const auto &item : found)
                    push(candidates.get(), record(field("block", string(item.block)),
                         field("index", integer(item.index)), field("op", string(opcode(item.instruction))),
                         field("dest", string(result_name(item.instruction))), field("loop_header", string(loop.header))));
                total += found.size();
                continue;
            }
            ++processed;
            std::map<std::string, std::set<long long>> moved;
            NameSet definitions, hoisted;
            auto additions = array();
            for (auto block : blocks(function))
                if (loop.body.contains(name(block, "entry")))
                    for (auto instruction : instructions(block))
                        definitions.insert(result_name(instruction));
            struct Move { std::string result, op; bool speculative; };
            std::vector<Move> moves;
            for (const auto &item : found) {
                const auto instruction = item.instruction;
                const auto code = opcode(instruction);
                const bool speculative = std::ranges::any_of(loop.exits, [&](const auto &exit) {
                    return !graph.dominators.at(exit).contains(item.block);
                });
                if (code == "load" || code == "load_ptr" || code == "deref" ||
                    (speculative && !safe_to_speculate(instruction)))
                    continue;
                if (std::ranges::any_of(operands(instruction), [&](Json arg) {
                    return arg->kind == MLVM_K_STRING && definitions.contains(scalar(arg)) &&
                           !hoisted.contains(scalar(arg));
                }))
                    continue;
                auto dest = result_name(instruction);
                hoisted.insert(dest);
                moves.push_back({std::move(dest), std::string(code), speculative});
                moved[item.block].insert(item.index);
                push(additions.get(), clone(instruction));
            }
            if (moves.empty())
                continue;
            const auto preheader = ensure_preheader(function, loop, hoist_counter);
            created += preheader.created;
            const auto labels = block_map(function);
            for (const auto &[label, indices] : moved) {
                auto *block = const_cast<mlvm_k_value *>(labels.at(label));
                auto kept = array();
                long long index = 0;
                for (auto instruction : instructions(block)) {
                    if (!indices.contains(index++))
                        push(kept.get(), clone(instruction));
                }
                put(block, "instructions", std::move(kept));
            }
            auto *target = const_cast<mlvm_k_value *>(labels.at(preheader.label));
            for (auto instruction : items(additions.get()))
                push(get(target, "instructions"), clone(instruction));
            for (const auto &move : moves)
                push(report.get(), record(field("function", string(function_name)),
                     field("loop_header", string(loop.header)), field("target_preheader", string(preheader.label)),
                     field("var_dest", string(move.result)), field("op", string(move.op)),
                     field("speculative", boolean(move.speculative))));
            total += moves.size();
        }
        if (op == "find_invariants")
            put(analysis.get(), function_name, std::move(candidates));
    }
    if (op == "find_invariants")
        return record(field("invariants", std::move(analysis)), field("total", integer(total)));
    if (op == "ensure_preheader")
        return record(field("module", std::move(mod)), field("preheaders", std::move(report)));
    if (op == "unswitch_loop") {
        auto count = integer(report->as.array.len);
        return record(field("unswitch_candidates", std::move(report)), field("total", std::move(count)),
                      field("langsys", unavailable_dependency("find_invariant_condition")));
    }
    auto stats = record(field("hoisted_count", integer(total)), field("loops_processed", integer(processed)),
                        field("preheaders_created", integer(created)), field("records", std::move(report)));
    return record(field("module", std::move(mod)), field("report", std::move(stats)));
}

enum class ExprKind { variable, constant, binary };

struct Expression {
    ExprKind kind;
    std::string op;
    size_t left = 0;
    size_t right = 0;

    auto operator<=>(const Expression &) const = default;
};

struct EGraph {
    std::vector<Expression> nodes;
    std::vector<size_t> parent;
    std::map<Expression, size_t> lookup;
    std::map<std::string, size_t> roots;
    Names root_order;

    size_t representative(size_t id) const
    {
        while (id != parent[id])
            id = parent[id];
        return id;
    }

    Expression canonical(Expression expression) const
    {
        if (expression.kind == ExprKind::binary) {
            expression.left = representative(expression.left);
            expression.right = representative(expression.right);
        }
        return expression;
    }

    size_t add(Expression expression)
    {
        expression = canonical(std::move(expression));
        const auto [it, inserted] = lookup.try_emplace(expression, nodes.size());
        if (inserted) {
            parent.push_back(nodes.size());
            nodes.push_back(std::move(expression));
        }
        return representative(it->second);
    }

    bool merge(size_t a, size_t b)
    {
        a = representative(a);
        b = representative(b);
        if (a == b)
            return false;
        parent[std::max(a, b)] = std::min(a, b);
        return true;
    }

    void rebuild()
    {
        bool changed;
        do {
            lookup.clear();
            changed = false;
            for (size_t i = 0; i < nodes.size(); ++i) {
                const auto [it, inserted] = lookup.try_emplace(canonical(nodes[i]), i);
                if (!inserted)
                    changed |= merge(it->second, i);
            }
        } while (changed);
    }

    long long class_count() const
    {
        long long count = 0;
        for (size_t i = 0; i < parent.size(); ++i)
            count += i == parent[i];
        return count;
    }

    size_t operand(Json value)
    {
        if (const auto n = literal(value))
            return add({ExprKind::constant, std::to_string(*n)});
        const auto label = scalar(value);
        const auto var = add({ExprKind::variable, label});
        if (const auto it = roots.find(label); it != roots.end())
            return it->second;
        return var;
    }
};

EGraph expression_graph(Json function)
{
    EGraph graph;
    static const std::map<std::string_view, std::string> symbols{
        {"add", "+"}, {"sub", "-"}, {"mul", "*"}, {"shl", "<<"}};
    each_instruction(function, [&](Json instruction) {
        const auto op = opcode(instruction);
        const auto dest = result_name(instruction);
        const auto symbol = symbols.find(op);
        const auto args = operands(instruction);
        size_t id;
        if (symbol != symbols.end() && args.size() == 2) {
            const auto left = graph.operand(args[0]);
            const auto right = graph.operand(args[1]);
            id = graph.add({ExprKind::binary, symbol->second, left, right});
        } else if (op == "const") {
            const auto value = either(instruction, "value", "literal");
            if (!value || value->kind == MLVM_K_INTEGER || value->kind == MLVM_K_BOOL)
                id = graph.add({ExprKind::constant, std::to_string(value ? limit(value, 0) : 0)});
            else
                id = graph.add({ExprKind::variable, scalar(value)});
        } else
            id = graph.add({ExprKind::variable, dest.empty() ? "anon" : dest});
        if (!dest.empty()) {
            if (!graph.roots.contains(dest))
                graph.root_order.push_back(dest);
            graph.roots[dest] = id;
        }
    });
    graph.rebuild();
    return graph;
}

Value saturate(EGraph &graph, const NameSet &selected, long long iteration_limit)
{
    static constexpr std::string_view rules[]{
        "commute-add", "commute-mul", "add-zero", "mul-one", "mul-by-two", "add-same"
    };
    Constants applied;
    long long iterations = 0;
    bool saturated = false;
    while (iterations < iteration_limit) {
        ++iterations;
        bool changed = false;
        for (const auto rule : rules) {
            if (!selected.empty() && !selected.contains(std::string(rule)))
                continue;
            // Match on a stable set of congruence classes for this rule.
            const auto snapshot = graph.lookup;
            const auto is_constant = [&](size_t id, const char *literal) {
                const auto it = snapshot.find({ExprKind::constant, literal});
                return it != snapshot.end() && graph.representative(it->second) == graph.representative(id);
            };
            const auto count = graph.nodes.size();
            for (const auto &[node, id] : snapshot) {
                if (node.kind != ExprKind::binary)
                    continue;
                const auto lhs = node.left;
                const auto rhs = node.right;
                std::optional<size_t> target;
                if ((rule == "commute-add" && node.op == "+") ||
                    (rule == "commute-mul" && node.op == "*"))
                    target = graph.add({ExprKind::binary, node.op, rhs, lhs});
                else if (rule == "add-zero" && node.op == "+" && is_constant(rhs, "0"))
                    target = lhs;
                else if (rule == "mul-one" && node.op == "*" && is_constant(rhs, "1"))
                    target = lhs;
                else if (rule == "mul-by-two" && node.op == "*" && is_constant(rhs, "2"))
                    target = graph.add({ExprKind::binary, "<<", lhs, graph.add({ExprKind::constant, "1"})});
                else if (rule == "add-same" && node.op == "+" &&
                         graph.representative(lhs) == graph.representative(rhs))
                    target = graph.add({ExprKind::binary, "*", lhs, graph.add({ExprKind::constant, "2"})});
                if (target && graph.merge(id, *target)) {
                    ++applied[std::string(rule)];
                    changed = true;
                }
            }
            if (graph.nodes.size() != count)
                changed = true;
            graph.rebuild();
        }
        if (!changed) {
            saturated = true;
            break;
        }
    }
    return record(field("iterations", integer(iterations)), field("saturated", boolean(saturated)),
                  field("total_nodes", integer(graph.lookup.size())),
                  field("total_classes", integer(graph.class_count())),
                  field("applied_rules", table_value(applied)));
}

double expression_cost(const Expression &node)
{
    if (node.kind != ExprKind::binary)
        return 0.1;
    if (node.op == "*")
        return 5.0;
    if (node.op == "<<")
        return 0.5;
    return 1.0;
}

Value extract(const EGraph &graph, std::string_view requested)
{
    if (graph.roots.empty())
        return {};
    auto root = graph.roots.find(std::string(requested));
    if (root == graph.roots.end())
        root = graph.roots.find(graph.root_order.back());
    const auto id = graph.representative(root->second);
    const auto infinity = std::numeric_limits<double>::infinity();
    std::vector<double> cost(graph.nodes.size(), infinity);
    std::vector<std::optional<Expression>> best(graph.nodes.size());
    bool changed;
    do {
        changed = false;
        for (size_t i = 0; i < graph.nodes.size(); ++i) {
            auto node = graph.canonical(graph.nodes[i]);
            double candidate = expression_cost(node);
            if (node.kind == ExprKind::binary)
                candidate += cost[node.left] + cost[node.right];
            const auto group = graph.representative(i);
            if (candidate < cost[group]) {
                cost[group] = candidate;
                best[group] = std::move(node);
                changed = true;
            }
        }
    } while (changed);
    std::function<Value(size_t)> render = [&](size_t group) {
        const auto &node = *best[group];
        if (node.kind != ExprKind::binary)
            return string(node.op);
        auto children = array();
        push(children.get(), render(node.left));
        push(children.get(), render(node.right));
        return record(field("op", string(node.op)), field("children", std::move(children)));
    };
    return record(field("root", string(requested.empty() ? std::string_view(best[id]->op) : requested)),
                  field("expression", render(id)), field("cost", owned(mlvm_k_number(cost[id]))));
}

bool truth(Json value, bool fallback)
{
    if (!value) return fallback;
    switch (value->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_STRING: return *value->as.string != '\0';
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    default: return number(value, 0) != 0;
    }
}

Value rewrite_pass(std::string_view op, Json payload, Json options)
{
    auto mod = normalized(data(payload));
    auto reports = object();
    NameSet selected;
    if (op == "saturate")
        for (auto rule : items(get(payload, "rules")))
            selected.insert(scalar(rule));
    const auto requested = scalar(get(payload, "root"));
    const auto iterate = op == "saturate" || (op == "extract_best" && truth(get(payload, "saturate"), true));
    auto iteration_option = get(options, "iter_limit");
    if (!iteration_option && op == "saturate")
        iteration_option = get(payload, "iter_limit");
    const auto iterations = iterate ? limit(iteration_option, 10) : 0;
    for (auto function : items(get(mod.get(), "functions"))) {
        auto graph = expression_graph(function);
        const auto function_name = name(function, "anonymous");
        if (op == "build_egraph") {
            NameSet roots(graph.root_order.begin(), graph.root_order.end());
            put(reports.get(), function_name, record(field("classes", integer(graph.class_count())),
                field("nodes", integer(graph.lookup.size())), field("roots", strings(roots))));
        } else if (op == "saturate")
            put(reports.get(), function_name, saturate(graph, selected, iterations));
        else {
            if (iterate)
                saturate(graph, {}, iterations);
            if (auto result = extract(graph, requested))
                put(reports.get(), function_name, std::move(result));
        }
    }
    if (op == "build_egraph")
        return record(field("egraphs", std::move(reports)),
                      field("fekern", unavailable_dependency("validate_input")));
    return record(field(op == "saturate" ? "saturation" : "extractions", std::move(reports)));
}

bool is_one_of(std::string_view operation, std::initializer_list<std::string_view> operations)
{
    return std::ranges::find(operations, operation) != operations.end();
}

} // namespace

Value optimization(std::string_view kernel, std::string_view operation,
                   const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (kernel == "ilkern.opt.constant_sccp" &&
        is_one_of(operation, {"fold_constants", "propagate_constants", "prune_feasible_edges", "solve_sccp"}))
        return constant_pass(operation, data(payload));
    if (kernel == "ilkern.opt.dead_code" &&
        is_one_of(operation, {"classify_effects", "eliminate_dead_code", "remove_dead_stores",
                              "prune_unreachable", "propagate_copies"}))
        return dead_code_pass(operation, data(payload));
    if (kernel == "ilkern.opt.value_numbering" &&
        is_one_of(operation, {"assign_value_numbers", "fold_equivalences", "find_common_subexpressions", "reuse_values"}))
        return value_numbering(operation, data(payload));
    if (kernel == "ilkern.transform.loop_hoist" &&
        is_one_of(operation, {"find_invariants", "hoist_invariants", "ensure_preheader", "unswitch_loop"}))
        return loop_pass(operation, normalized(data(payload)));
    if (kernel == "ilkern.transform.call_thread") {
        if (operation == "inline_calls") return inline_calls(normalized(data(payload)), payload);
        if (operation == "thread_jumps") return thread_jumps(normalized(data(payload)));
        if (operation == "outline_cold_region") return outline_cold(normalized(data(payload)), payload);
        if (operation == "describe_call_graph") return describe_call_graph(normalized(data(payload)).get());
    }
    if (kernel == "ilkern.rewrite.egraph_saturation" &&
        is_one_of(operation, {"build_egraph", "saturate", "extract_best"}))
        return rewrite_pass(operation, payload, options);
    return {};
}

} // namespace mlvm::ilkern::detail
