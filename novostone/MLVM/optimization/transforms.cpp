#include "../ir/compiler_detail.hpp"
#include "../ir/langsys_cfg.hpp"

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
#include <variant>

namespace mlvm::ilkern::detail {
#ifdef MLVM_HAVE_ISL
void require_interchange_legal(std::string_view, const mlvm_k_value *);
#endif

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
        if (returns_here) {
            ret = either(term, "value", "src");
            const auto term_operands = operands(term);
            if (!ret && !term_operands.empty())
                ret = term_operands.front();
        }
        for (auto item : raw_body) {
            auto updated = clone(item);
            if (opcode(item) == "return" || opcode(item) == "ret") {
                const auto values = operands(item);
                ret = values.empty() ? get(item, "value") : values.front();
                returns_here = true;
                break;
            }
            auto renamed_args = array();
            const auto op = opcode(item);
            const bool branch = terminators.contains(op);
            const bool conditional = op == "branch" || op == "cond_br" || op == "jnz";
            size_t arg_index = 0;
            for (auto operand : operands(item)) {
                const auto target = labels.find(scalar(operand));
                const bool label_position = branch && (!conditional || arg_index != 0 ||
                                                      either(item, "cond", "condition"));
                push(renamed_args.get(), label_position && target != labels.end()
                    ? string(target->second) : rename(operand));
                ++arg_index;
            }
            put(updated.get(), "operands", std::move(renamed_args));
            remap_names(updated.get(), variables, {"result"});
            if (branch)
                remap_names(updated.get(), labels, {"target", "true_target", "false_target"});
            for (auto key : {"condition", "cond", "ptr", "address"})
                if (auto value = get(item, key))
                    put(updated.get(), key, rename(value));
            if (op == "call" || op == "invoke")
                for (auto key : {"callee", "fn"})
                    if (auto value = get(item, key); text(value).starts_with("%"))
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
    const auto preserve_return_type = [&](Value instruction) {
        for (auto key : {"type", "result_type"})
            if (const auto *type = get(call, key))
                put(instruction.get(), key, clone(type));
        push(remainder.get(), std::move(instruction));
    };
    if (!dest.empty() && returns == 1) {
        auto args = array();
        push(args.get(), std::move(return_value));
        preserve_return_type(record(field("op", string("mov")), field("result", string(dest)),
                                    field("operands", std::move(args))));
    } else if (!dest.empty() && returns > 1)
        preserve_return_type(record(field("op", string("phi")), field("result", string(dest)),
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
            if (get(block.get(), "condition")) {
                auto unconditional = object();
                for (size_t i = 0; i < block->as.object.len; ++i)
                    if (std::string_view(block->as.object.keys[i]) != "condition")
                        put(unconditional.get(), block->as.object.keys[i], clone(block->as.object.values[i]));
                block = std::move(unconditional);
            }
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
    for (auto parameter : items(get(function, "params"))) {
        const auto *label = parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter;
        origins.emplace(scalar(label), "<parameter>");
    }
    for (auto block : blocks(function))
        for (auto instruction : instructions(block))
            if (auto dest = result_name(instruction); !dest.empty())
                origins[dest] = name(block, "entry");
    for (auto block : blocks(function)) {
        const auto label = name(block, "entry");
        if (!loop.body.contains(label))
            continue;
        const auto targets = successors(block);
        if (targets.size() != 2 || targets[0] == targets[1])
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

Value language_transform(std::string_view kernel, std::string_view operation, Json input)
{
    using Pass = Value (*)(std::string_view, Json);
    constexpr struct {
        std::string_view kernel, advertised, implemented;
        Pass pass;
    } routes[] = {
        {"constant_folding", "fold_constants", "fold_constants", constant_pass},
        {"constant_folding", "propagate_literals", "propagate_constants", constant_pass},
        {"copy_propagation", "propagate_copies", "propagate_copies", dead_code_pass},
        {"copy_propagation", "collapse_moves", "propagate_copies", dead_code_pass},
        {"dead_code_elimination", "eliminate_dead_code", "eliminate_dead_code", dead_code_pass},
        {"dead_code_elimination", "prune_unreachable", "prune_unreachable", dead_code_pass},
        {"dead_store_elimination", "remove_dead_stores", "remove_dead_stores", dead_code_pass},
        {"dead_store_elimination", "trim_memory_writes", "remove_dead_stores", dead_code_pass},
    };
    const auto route = std::ranges::find_if(routes, [&](const auto& entry) {
        return entry.kernel == kernel && entry.advertised == operation;
    });
    if (route == std::end(routes))
        return {};
    if (const auto *module = get(input, "module"))
        input = module;
    const auto *functions = get(input, "functions");
    if (!functions || functions->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("optimization requires a module with a functions array");

    auto transformed = route->pass(route->implemented, input);
    auto result = object();
    for (size_t i = 0; i < transformed->as.object.len; ++i) {
        const std::string_view key = transformed->as.object.keys[i];
        if (key != "langsys")
            put(result.get(), key, clone(transformed->as.object.values[i]));
    }
    return result;
}

void require_ssa(Json input)
{
    for (const auto *function : items(get(input, "functions")))
        for (const auto *block : blocks(function))
            langsys_cfg::validate_branches(block);
    auto payload = record(field("data", clone(input)));
    auto verified = analysis("langsys.validator.ir_invariants", "check_ssa_properties", payload.get(), nullptr);
    const auto *valid = get(verified.get(), "valid");
    if (!valid || !valid->as.boolean)
        throw std::invalid_argument("operation requires well-formed named SSA with explicit phi inputs");
}

bool recognized_expression(Json instruction)
{
    const auto op = opcode(instruction);
    if ((!numberable(op) && op != "const") || result_name(instruction).empty())
        return false;
    for (const auto key : {"type", "result_type"})
        if (const auto *type = get(instruction, key); type && type->kind != MLVM_K_STRING)
            return false;
    if (get(instruction, "type") && get(instruction, "result_type") &&
        text(get(instruction, "type")) != text(get(instruction, "result_type")))
        return false;
    for (size_t i = 0; i < instruction->as.object.len; ++i)
        if (!is_one_of(instruction->as.object.keys[i], {"op", "opcode", "result", "type", "result_type",
                                                       "operands", "args", "value", "literal",
                                                       "origin", "span", "source"}))
            return false;
    return true;
}

Value rewrite_scalar(Json instruction, std::string_view op, Value operands, Value literal_value = {})
{
    auto replacement = object();
    for (size_t i = 0; i < instruction->as.object.len; ++i) {
        const auto key = std::string_view(instruction->as.object.keys[i]);
        if (!is_one_of(key, {"op", "opcode", "operands", "args", "value", "literal", "incoming"}))
            put(replacement.get(), key, clone(instruction->as.object.values[i]));
    }
    put(replacement.get(), "op", string(op));
    put(replacement.get(), "operands", std::move(operands));
    if (literal_value)
        put(replacement.get(), "value", std::move(literal_value));
    return replacement;
}

std::pair<mlvm_k_kind, std::string> expression_operand(Json value)
{
    if (!value)
        return {MLVM_K_NULL, {}};
    return {value->kind, scalar(value)};
}

Value language_value_numbering(std::string_view operation, Value module)
{
    require_ssa(module.get());
    const bool report_only = is_one_of(operation, {"assign_values", "number_values", "find_common_subexpressions"});
    const bool local = is_one_of(operation, {"find_common_subexpressions", "reuse_values"});
    using Operand = std::pair<mlvm_k_kind, std::string>;
    using Expression = std::tuple<std::string, std::string, Operand, std::vector<Operand>>;
    auto reports = object(), matches = object();
    long long reused = 0;
    for (const auto *function : items(get(module.get(), "functions"))) {
        struct Class {
            long long number;
            std::vector<std::pair<std::string, std::string>> definitions;
        };
        const auto dominance = dominators_of(function);
        std::map<Expression, Class> expressions;
        Constants numbers;
        std::map<std::string, Constants> local_numbers;
        auto found = array();
        long long next = 0;
        for (auto block : blocks(function)) {
            const auto label = name(block, "entry");
            auto rewritten = array();
            for (const auto *instruction : instructions(block)) {
                auto result = clone(instruction);
                const auto destination = result_name(instruction);
                if (recognized_expression(instruction)) {
                    std::vector<Operand> arguments;
                    for (const auto *operand : operands(instruction)) {
                        // Only propagate value numbers from earlier definitions
                        // in this block. A name defined in a sibling branch is
                        // not available merely because it was visited first.
                        const auto value = operand->kind == MLVM_K_STRING
                            ? local_numbers[label].find(scalar(operand)) : local_numbers[label].end();
                        // Object kind is reserved here for value-number keys;
                        // validated scalar input cannot contain objects.
                        arguments.push_back(value == local_numbers[label].end() ? expression_operand(operand)
                                             : Operand{MLVM_K_OBJECT, std::to_string(value->second)});
                    }
                    const auto type_field = text(either(instruction, "type", "result_type"));
                    auto key = Expression{std::string(opcode(instruction)), std::string(type_field),
                                          expression_operand(either(instruction, "value", "literal")),
                                          std::move(arguments)};
                    auto [it, inserted] = expressions.try_emplace(std::move(key), Class{next, {}});
                    next += inserted;
                    numbers[destination] = it->second.number;
                    local_numbers[label][destination] = it->second.number;
                    const auto &definitions = it->second.definitions;
                    const auto dominators = dominance.find(label);
                    const auto available = std::ranges::find_if(definitions, [&](const auto &definition) {
                        return definition.first == label ||
                            (!local && dominators != dominance.end() && dominators->second.contains(definition.first));
                    });
                    if (available == definitions.end() || *available == std::pair{label, destination}) {
                        it->second.definitions.emplace_back(label, destination);
                    } else {
                        ++reused;
                        push(found.get(), record(field("block", string(label)), field("result", string(destination)),
                                                 field("leader", string(available->second))));
                        if (!report_only)
                            result = rewrite_scalar(instruction, "copy", strings(Names{available->second}));
                    }
                } else if (!destination.empty()) {
                    numbers[destination] = next;
                    local_numbers[label][destination] = next++;
                }
                if (!report_only)
                    push(rewritten.get(), std::move(result));
            }
            if (!report_only)
                put(const_cast<mlvm_k_value *>(block), "instructions", std::move(rewritten));
        }
        put(reports.get(), name(function, "anonymous"), table_value(numbers));
        put(matches.get(), name(function, "anonymous"), std::move(found));
    }
    auto result = record(field("value_numbers", std::move(reports)),
                         field("common_subexpressions", std::move(matches)), field("reused", integer(reused)));
    if (!report_only)
        put(result.get(), "module", std::move(module));
    return result;
}

std::map<std::string, NameSet> induction_uses(Json function)
{
    const auto graph = natural_loops(function);
    std::map<std::string, NameSet> result;
    for (const auto &loop : graph.loops) {
        std::map<std::string, Json> definitions;
        for (const auto &label : loop.body)
            for (const auto *instruction : instructions(graph.labels.at(label)))
                if (auto dest = result_name(instruction); !dest.empty())
                    definitions.emplace(std::move(dest), instruction);
        for (const auto *phi : instructions(graph.labels.at(loop.header))) {
            if (opcode(phi) != "phi")
                continue;
            const auto induction = result_name(phi);
            bool loop_input = false, regular = true;
            for (const auto *edge : items(get(phi, "incoming"))) {
                if (!loop.body.contains(std::string(text(either(edge, "block", "from")))))
                    continue;
                loop_input = true;
                const auto update = definitions.find(scalar(either(edge, "value", "arg")));
                if (update == definitions.end()) {
                    regular = false;
                    continue;
                }
                const auto args = operands(update->second);
                const auto op = opcode(update->second);
                regular &= (op == "add" || op == "sub") && args.size() == 2 &&
                    text(args[0]) == induction && literal(args[1]).has_value();
            }
            if (loop_input && regular)
                for (const auto &label : loop.body)
                    result[label].insert(induction);
        }
    }
    return result;
}

Value strength_reduce(Value module, bool induction_only)
{
    require_ssa(module.get());
    long long count = 0;
    for (const auto *function : items(get(module.get(), "functions"))) {
        const auto inductions = induction_only ? induction_uses(function) : std::map<std::string, NameSet>{};
        for (const auto *block : blocks(function)) {
            auto body = array();
            const auto relevant = inductions.find(name(block, "entry"));
            for (const auto *instruction : instructions(block)) {
                const auto args = operands(instruction);
                const auto type = text(either(instruction, "type", "result_type"));
                if (opcode(instruction) != "mul" || args.size() != 2 || !recognized_expression(instruction) ||
                    (!type.empty() && type != "i64")) {
                    push(body.get(), clone(instruction));
                    continue;
                }
                const bool right_literal = literal(args[1]).has_value();
                const auto factor = literal(args[right_literal ? 1 : 0]);
                if (!factor || (*factor != 1 && *factor != 2)) {
                    push(body.get(), clone(instruction));
                    continue;
                }
                const auto value = args[right_literal ? 0 : 1];
                if (induction_only && (relevant == inductions.end() ||
                    !relevant->second.contains(std::string(text(value))))) {
                    push(body.get(), clone(instruction));
                    continue;
                }
                auto replacement = array();
                push(replacement.get(), clone(value));
                if (*factor == 2)
                    push(replacement.get(), clone(value));
                push(body.get(), rewrite_scalar(instruction, *factor == 1 ? "copy" : "add", std::move(replacement)));
                ++count;
            }
            put(const_cast<mlvm_k_value *>(block), "instructions", std::move(body));
        }
    }
    return record(field("module", std::move(module)), field("rewritten", integer(count)));
}

Value clone_function(Value module, Json payload)
{
    auto functions = get(module.get(), "functions");
    const auto selected = langsys_cfg::required_name(langsys_cfg::argument(payload, "function"), "function");
    const auto destination = langsys_cfg::required_name(langsys_cfg::argument(payload, "new_name"), "new_name");
    const auto list = items(functions);
    Json original = nullptr;
    for (const auto *function : list) {
        auto label = name(function, "anonymous");
        if (label == destination)
            throw std::invalid_argument("cloned function name is already in use");
        if (label == selected)
            original = function;
    }
    if (!original)
        throw std::invalid_argument("function to clone does not exist");
    for (const auto *declaration : items(get(module.get(), "declarations")))
        if (text(get(declaration, "name"), text(declaration)) == destination)
            throw std::invalid_argument("cloned function name conflicts with a declaration");
    auto copied = clone(original);
    put(copied.get(), "name", string(destination));
    push(functions, std::move(copied));
    return record(field("module", std::move(module)), field("cloned_function", string(destination)));
}

using SccpLiteral = std::variant<bool, long long>;
struct SccpFact {
    std::optional<SccpLiteral> value;
    bool varying = false;
    bool operator==(const SccpFact &) const = default;
};

SccpFact join_fact(SccpFact left, SccpFact right)
{
    if (left.varying || right.varying || (left.value && right.value && left.value != right.value))
        return {std::nullopt, true};
    return left.value ? left : right;
}

SccpFact known_fact(Json value)
{
    if (value) {
        if (value->kind == MLVM_K_INTEGER)
            return {SccpLiteral{value->as.integer}, false};
        if (value->kind == MLVM_K_BOOL)
            return {SccpLiteral{value->as.boolean != 0}, false};
    }
    return {std::nullopt, true};
}

Value fact_value(const SccpLiteral &value)
{
    if (const auto *flag = std::get_if<bool>(&value))
        return boolean(*flag);
    return integer(std::get<long long>(value));
}

SccpFact typed_fact(SccpFact fact, std::string_view type)
{
    if (fact.value && !type.empty() &&
        type != (std::holds_alternative<bool>(*fact.value) ? "bool" : "i64"))
        return {std::nullopt, true};
    return fact;
}

bool conditional_branch(std::string_view op)
{
    return op == "branch" || op == "cond_br" || op == "jnz";
}

Json branch_condition(Json block)
{
    const auto body = instructions(block);
    const auto *term = get(block, "terminator");
    const auto *last = body.empty() ? nullptr : body.back();
    const auto *branch = term && term->kind != MLVM_K_NULL ? term : last;
    if (conditional_branch(opcode(branch))) {
        if (const auto *condition = either(branch, "condition", "cond"))
            return condition;
        if (const auto *condition = get(block, "condition"))
            return condition;
        if (const auto args = operands(branch); !args.empty())
            return args.front();
    }
    if ((!branch || !terminators.contains(opcode(branch))) && get(block, "condition"))
        return get(block, "condition");
    return nullptr;
}

Value sparse_constant_propagation(Value module, bool prune)
{
    require_ssa(module.get());
    auto states = object(), changes = array();
    long long folded = 0;
    for (const auto *raw : items(get(module.get(), "functions"))) {
        auto *function = const_cast<mlvm_k_value *>(raw);
        const auto labels = block_map(function);
        if (labels.empty())
            continue;
        NameSet live{entry_name(function, labels)};
        std::set<std::pair<std::string, std::string>> feasible;
        std::map<std::string, SccpFact> facts;
        for (const auto *parameter : items(get(function, "params")))
            facts.emplace(scalar(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter),
                          SccpFact{std::nullopt, true});
        for (const auto *block : blocks(function))
            for (const auto *instruction : instructions(block))
                if (auto result = result_name(instruction); !result.empty())
                    facts.try_emplace(result);

        const auto read = [&](Json value) -> SccpFact {
            if (value && value->kind == MLVM_K_STRING)
                if (const auto fact = facts.find(scalar(value)); fact != facts.end())
                    return fact->second;
            return known_fact(value);
        };
        const auto evaluate = [&](Json instruction, const auto &label) -> SccpFact {
            const auto op = opcode(instruction);
            const auto type = text(either(instruction, "type", "result_type"));
            if (op == "phi") {
                SccpFact joined;
                for (const auto *edge : items(get(instruction, "incoming"))) {
                    if (feasible.contains({scalar(either(edge, "block", "from")), label}))
                        joined = join_fact(joined, read(either(edge, "value", "arg")));
                }
                return typed_fact(joined, type);
            }
            if (!recognized_expression(instruction))
                return {std::nullopt, true};
            const auto args = operands(instruction);
            if (op == "const" && args.empty())
                return typed_fact(known_fact(either(instruction, "value", "literal")), type);
            if ((op == "copy" || op == "mov") && args.size() == 1)
                return typed_fact(read(args[0]), type);
            if (!arithmetic.contains(op) || args.size() != 2)
                return {std::nullopt, true};
            const auto a = read(args[0]), b = read(args[1]);
            if (a.varying || b.varying)
                return {std::nullopt, true};
            if (!a.value || !b.value)
                return {};
            if (auto left = std::get_if<long long>(&*a.value))
                if (auto right = std::get_if<long long>(&*b.value)) {
                    if (!type.empty() && type != "i64")
                        return {std::nullopt, true};
                    auto arguments = array();
                    push(arguments.get(), integer(*left));
                    push(arguments.get(), integer(*right));
                    auto expression = record(field("op", string(op)), field("operands", std::move(arguments)));
                    const auto value = fold(expression.get(), {});
                    if (value)
                        return {SccpLiteral{*value}, false};
                }
            if (auto left = std::get_if<bool>(&*a.value))
                if (auto right = std::get_if<bool>(&*b.value)) {
                    if (!type.empty() && type != "bool")
                        return {std::nullopt, true};
                    if (op == "and") return {SccpLiteral{*left && *right}, false};
                    if (op == "or") return {SccpLiteral{*left || *right}, false};
                    if (op == "xor") return {SccpLiteral{*left != *right}, false};
                }
            return {std::nullopt, true};
        };

        bool changed;
        do {
            changed = false;
            for (const auto &[label, block] : labels) {
                if (!live.contains(label))
                    continue;
                for (const auto *instruction : instructions(block)) {
                    const auto dest = result_name(instruction);
                    if (dest.empty())
                        continue;
                    auto &previous = facts.at(dest);
                    const auto next = join_fact(previous, evaluate(instruction, label));
                    changed |= next != previous;
                    previous = next;
                }
                const auto targets = successors(block);
                const auto *condition = targets.size() == 2 ? branch_condition(block) : nullptr;
                const auto branch = read(condition);
                for (size_t i = 0; i < targets.size(); ++i) {
                    if (condition && !branch.varying) {
                        if (!branch.value)
                            continue;
                        const auto truth = std::visit([](auto value) { return value != 0; }, *branch.value);
                        if (i != (truth ? 0u : 1u))
                            continue;
                    }
                    changed |= feasible.emplace(label, targets[i]).second;
                    changed |= live.insert(targets[i]).second;
                }
            }
        } while (changed);

        auto output = array();
        for (const auto *block : blocks(function)) {
            const auto label = name(block, "entry");
            auto updated = clone(block);
            if (prune && !live.contains(label))
                continue;
            Names targets;
            for (auto target : successors(block))
                if (feasible.contains({label, target}))
                    targets.push_back(std::move(target));
            const bool cut = prune && targets.size() == 1 && successors(block).size() == 2 &&
                             branch_condition(block);
            if (prune && targets.empty() && !successors(block).empty())
                throw std::invalid_argument("executable SCCP branch has no defined condition");
            if (cut) {
                auto unconditional = object();
                for (size_t i = 0; i < block->as.object.len; ++i)
                    if (std::string_view(block->as.object.keys[i]) != "condition")
                        put(unconditional.get(), block->as.object.keys[i], clone(block->as.object.values[i]));
                updated = std::move(unconditional);
                put(updated.get(), "successors", strings(targets));
                put(updated.get(), "terminator", jump(targets.front()));
                push(changes.get(), record(field("function", string(name(function, "anonymous"))),
                                           field("block", string(label)), field("kept", string(targets.front()))));
            }
            const auto old_body = instructions(block);
            auto body = array();
            for (size_t i = 0; i < old_body.size(); ++i) {
                const auto *instruction = old_body[i];
                const auto op = opcode(instruction);
                auto replacement = clone(instruction);
                if (cut && i + 1 == old_body.size() && conditional_branch(op))
                    continue;
                if (prune && op == "phi") {
                    auto incoming = array();
                    for (auto edge : items(get(instruction, "incoming")))
                        if (feasible.contains({scalar(either(edge, "block", "from")), label}))
                            push(incoming.get(), clone(edge));
                    put(replacement.get(), "incoming", std::move(incoming));
                }
                const auto fact = facts.find(result_name(instruction));
                if (!prune && op != "const" && live.contains(label) && recognized_expression(instruction) &&
                    fact != facts.end() && fact->second.value) {
                    replacement = rewrite_scalar(instruction, "const", array(), fact_value(*fact->second.value));
                    ++folded;
                }
                push(body.get(), std::move(replacement));
            }
            put(updated.get(), "instructions", std::move(body));
            push(output.get(), std::move(updated));
        }
        put(function, "blocks", std::move(output));
        if (prune)
            refresh_predecessors(function);
        auto report = object();
        for (const auto &[name, value] : facts)
            put(report.get(), name, value.value ? fact_value(*value.value) : string(value.varying ? "varying" : "unknown"));
        put(states.get(), name(function, "anonymous"), std::move(report));
    }
    require_ssa(module.get());
    return record(field("module", std::move(module)), field("states", std::move(states)),
                  field("propagated", integer(folded)), field("pruned_edges", std::move(changes)));
}

NameSet uses_in_block(Json block)
{
    auto one = array();
    push(one.get(), clone(block));
    auto function = record(field("blocks", std::move(one)));
    return used_values(function.get());
}

Value outline_block(Value module, Json payload)
{
    require_ssa(module.get());
    const auto selected_function = langsys_cfg::required_name(langsys_cfg::argument(payload, "function"), "function");
    const auto selected_block = langsys_cfg::required_name(langsys_cfg::argument(payload, "block"), "block");
    auto *functions = get(module.get(), "functions");
    Names function_names;
    mlvm_k_value *owner = nullptr;
    for (const auto *candidate : items(functions)) {
        const auto label = name(candidate, "anonymous");
        function_names.push_back(label);
        if (label == selected_function)
            owner = const_cast<mlvm_k_value *>(candidate);
    }
    if (!owner)
        throw std::invalid_argument("outlining function does not exist");
    for (const auto *declaration : items(get(module.get(), "declarations")))
        function_names.emplace_back(text(get(declaration, "name"), text(declaration)));
    const auto supplied = langsys_cfg::argument(payload, "new_name");
    std::string worker = supplied ? std::string(langsys_cfg::required_name(supplied, "new_name")) :
                                    std::string(selected_function) + ".cold." + std::string(selected_block);
    if (std::ranges::find(function_names, worker) != function_names.end())
        throw std::invalid_argument("outlined helper symbol already exists");
    const auto labels = block_map(owner);
    const auto it = labels.find(std::string(selected_block));
    if (it == labels.end())
        throw std::invalid_argument("outlining block does not exist");
    const auto *selected = it->second;
    const auto targets = successors(selected);
    if (targets.size() > 1 || (!targets.empty() && targets.front() == selected_block))
        throw std::invalid_argument("outlining supports a single returning block or an unconditional exit");

    const auto insns = instructions(selected);
    const auto *last = insns.empty() ? nullptr : insns.back();
    const auto *terminator = get(selected, "terminator");
    if (!terminator || terminator->kind == MLVM_K_NULL)
        terminator = last && terminators.contains(opcode(last)) ? last : nullptr;
    const bool returns = targets.empty();
    if (returns && (!terminator || !is_one_of(opcode(terminator), {"ret", "return"})))
        throw std::invalid_argument("outlining a terminal block requires an ordinary return");
    if (!returns && terminator && !is_one_of(opcode(terminator), {"br", "jump"}))
        throw std::invalid_argument("outlined block must have a direct exit");

    std::map<std::string, Json> definitions, local;
    for (const auto *parameter : items(get(owner, "params"))) {
        const auto label = scalar(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter);
        definitions.emplace(label, get(parameter, "type"));
    }
    for (const auto *block : blocks(owner))
        for (const auto *instruction : instructions(block))
            if (const auto result = result_name(instruction); !result.empty()) {
                const auto *type = either(instruction, "type", "result_type");
                definitions.emplace(result, type);
                if (block == selected)
                    local.emplace(result, type);
            }
    auto transferred = array();
    for (const auto *instruction : insns) {
        if (instruction == terminator)
            continue;
        const auto op = opcode(instruction);
        if (!pure.contains(op) && !arithmetic.contains(op) &&
            !is_one_of(op, {"fadd", "fsub", "fmul", "fdiv", "load", "store", "field_addr", "gep", "nop"}) &&
            !(op == "call" && truth(get(instruction, "nounwind"), false)))
            throw std::invalid_argument("cannot move an exceptional, stack-owning, or opaque operation into an outlined helper");
        push(transferred.get(), clone(instruction));
    }
    auto actuals = array(), params = array();
    for (const auto &used : uses_in_block(selected)) {
        if (local.contains(used))
            continue;
        if (const auto def = definitions.find(used); def != definitions.end()) {
            auto param = record(field("name", string(used)));
            if (def->second)
                put(param.get(), "type", clone(def->second));
            push(params.get(), std::move(param));
            push(actuals.get(), string(used));
        }
    }
    NameSet live_out, used_elsewhere;
    for (const auto *block : blocks(owner))
        if (block != selected) {
            const auto used = uses_in_block(block);
            used_elsewhere.insert(used.begin(), used.end());
        }
    for (const auto &[variable, type] : local)
        if (used_elsewhere.contains(variable))
            live_out.insert(variable);
    if (live_out.size() > 1 || (returns && !live_out.empty()))
        throw std::invalid_argument("outlining supports at most one live-out value");

    std::string destination;
    Json type = nullptr;
    auto result_args = array();
    if (returns) {
        auto args = operands(terminator);
        const auto *value = either(terminator, "value", "src");
        if (args.size() > 1 || (value && !args.empty()))
            throw std::invalid_argument("outlined return must have a single unambiguous value");
        if (!value && !args.empty())
            value = args.front();
        if (value) {
            type = either(terminator, "type", "result_type");
            if (!type && value->kind == MLVM_K_STRING)
                if (const auto def = definitions.find(scalar(value)); def != definitions.end())
                    type = def->second;
            push(result_args.get(), clone(value));
            for (size_t serial = 1; destination.empty(); ++serial) {
                const auto fresh = "%outlined.ret." + std::to_string(serial);
                if (!definitions.contains(fresh))
                    destination = fresh;
            }
        }
    } else if (!live_out.empty()) {
        destination = *live_out.begin();
        type = local.at(destination);
        push(result_args.get(), string(destination));
    }

    auto helper_return = record(field("op", string("ret")), field("operands", std::move(result_args)));
    auto helper_entry = record(field("name", string("entry")), field("instructions", std::move(transferred)),
                               field("successors", array()), field("terminator", std::move(helper_return)));
    auto helper_blocks = array();
    push(helper_blocks.get(), std::move(helper_entry));
    auto helper = record(field("name", string(worker)), field("linkage", string("internal")),
                         field("params", std::move(params)), field("entry", string("entry")),
                         field("blocks", std::move(helper_blocks)));
    if (type)
        put(helper.get(), "return_type", clone(type));

    auto call = record(field("op", string("call")), field("callee", string(worker)),
                       field("operands", std::move(actuals)));
    if (!destination.empty())
        put(call.get(), "result", string(destination));
    if (type)
        put(call.get(), "type", clone(type));
    auto replacement = array();
    push(replacement.get(), std::move(call));
    auto *updated = const_cast<mlvm_k_value *>(selected);
    if (returns) {
        auto args = array();
        if (!destination.empty())
            push(args.get(), string(destination));
        put(updated, "terminator", record(field("op", string("ret")), field("operands", std::move(args))));
    } else {
        put(updated, "terminator", jump(targets.front()));
    }
    put(updated, "instructions", std::move(replacement));
    push(functions, std::move(helper));
    require_ssa(module.get());
    return record(field("module", std::move(module)), field("outlined_function", string(worker)),
                  field("outlined_block", string(selected_block)));
}

struct SingleLoop {
    mlvm_k_value *function = nullptr;
    Json block = nullptr;
    std::string header, exit;
    Names targets;
    NameSet local, reserved;
};

SingleLoop single_loop(Json payload, const Value &module)
{
    const auto selected = langsys_cfg::required_name(langsys_cfg::argument(payload, "function"), "function");
    const auto header = langsys_cfg::required_name(langsys_cfg::argument(payload, "header"), "loop header");
    SingleLoop loop;
    for (const auto *function : items(get(module.get(), "functions")))
        if (name(function, "anonymous") == selected)
            loop.function = const_cast<mlvm_k_value *>(function);
    if (!loop.function)
        throw std::invalid_argument("loop function does not exist");
    const auto graph = natural_loops(loop.function);
    const auto found = std::ranges::find(graph.loops, header, &Loop::header);
    if (found == graph.loops.end() || found->body.size() != 1)
        throw std::invalid_argument("transform requires a single-block natural loop");
    loop.header = header;
    loop.block = graph.labels.at(loop.header);
    loop.targets = successors(loop.block);
    if (loop.targets.size() != 2 || loop.targets.front() == loop.targets.back() ||
        !branch_condition(loop.block))
        throw std::invalid_argument("loop must have two distinct, conditional successors");
    loop.exit = loop.targets.front() == loop.header ? loop.targets.back() : loop.targets.front();
    const auto *term = get(loop.block, "terminator");
    if (term && term->kind != MLVM_K_NULL &&
        (!conditional_branch(opcode(term)) || !operands(term).empty()))
        throw std::invalid_argument("loop must use a block condition or explicit branch fields");
    for (const auto *instruction : instructions(loop.block)) {
        const auto op = opcode(instruction);
        if (terminators.contains(op) || is_one_of(op, {"invoke", "throw", "panic", "unreachable"}))
            throw std::invalid_argument("loop body must use a separate ordinary conditional terminator");
        if (op == "phi" && loop.header == entry_name(loop.function, graph.labels))
            throw std::invalid_argument("loop entry phis require an explicit preheader");
            const auto destination = result_name(instruction);
            if (!destination.empty()) {
            if (graph.labels.contains(destination))
                throw std::invalid_argument("loop definition names must be distinct from block labels");
            loop.local.insert(destination);
        }
    }
    for (const auto *parameter : items(get(loop.function, "params")))
        loop.reserved.insert(scalar(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter));
    for (const auto *block : blocks(loop.function)) {
        loop.reserved.insert(name(block, "entry"));
        for (const auto *instruction : instructions(block))
            loop.reserved.insert(result_name(instruction));
    }
    return loop;
}

std::string fresh_loop_name(NameSet &reserved, std::string_view stem, size_t &serial)
{
    for (;;) {
        auto candidate = std::string(stem) + "." + std::to_string(serial++);
        if (reserved.insert(candidate).second)
            return candidate;
    }
}

NameMap loop_names(const NameSet &locals, NameSet &reserved, size_t &serial)
{
    NameMap renamed;
    for (const auto &local : locals)
        renamed.emplace(local, fresh_loop_name(reserved, local + ".loop", serial));
    return renamed;
}

Value cloned_loop_block(const SingleLoop &loop, const std::string &label, const NameMap &variables,
                        const std::string &latch, const NameMap &latch_values,
                        const std::map<std::string, std::string> &entries)
{
    auto cloned = clone(loop.block);
    put(cloned.get(), "name", string(label));
    const auto rename_condition = [&](mlvm_k_value *record) {
        remap_names(record, variables, {"condition", "cond"});
    };
    rename_condition(cloned.get());
    if (auto *term = get(cloned.get(), "terminator"))
        rename_condition(term);
    auto body = array();
    for (auto instruction : instructions(loop.block)) {
        auto copy = clone(instruction);
        remap_names(copy.get(), variables, {"result", "condition", "cond", "address", "ptr"});
        if (const auto *callee = either(instruction, "callee", "fn"); text(callee).starts_with("%"))
            remap_names(copy.get(), variables, {"callee", "fn"});
        const auto *key = get(instruction, "operands") ? "operands" : "args";
        if (auto args = get(instruction, key)) {
            auto rewritten = array();
            size_t index = 0;
            for (const auto *arg : items(args)) {
                const bool direct_callee = index++ == 0 && opcode(instruction) == "call" &&
                    !either(instruction, "callee", "fn") && !text(arg).starts_with("%");
                push(rewritten.get(), direct_callee ? clone(arg) : remap_operand(arg, variables));
            }
            if (get(copy.get(), "args") && get(copy.get(), "operands"))
                put(copy.get(), "args", clone(rewritten.get()));
            put(copy.get(), key, std::move(rewritten));
        }
        if (opcode(instruction) == "phi") {
            auto incoming = array();
            for (const auto *edge : items(get(instruction, "incoming"))) {
                const auto from = scalar(either(edge, "block", "from"));
                if (from != loop.header && !entries.contains(from))
                    continue;
                if (from == loop.header && latch.empty())
                    continue;
                auto input = record(field("block", string(from == loop.header ? latch : entries.at(from))),
                                    field("value", from == loop.header ? remap_operand(either(edge, "value", "arg"),
                                                                                      latch_values)
                                                                    : clone(either(edge, "value", "arg"))));
                push(incoming.get(), std::move(input));
            }
            put(copy.get(), "incoming", std::move(incoming));
        }
        push(body.get(), std::move(copy));
    }
    put(cloned.get(), "instructions", std::move(body));
    return cloned;
}

Value unconditional_loop_block(Value block, std::string_view target)
{
    auto output = object();
    for (size_t i = 0; i < block->as.object.len; ++i) {
        const auto key = std::string_view(block->as.object.keys[i]);
        if (!is_one_of(key, {"condition", "successors", "terminator"}))
            put(output.get(), key, clone(block->as.object.values[i]));
    }
    put(output.get(), "successors", strings(Names{std::string(target)}));
    put(output.get(), "terminator", jump(target));
    return output;
}

Value unroll_single_loop(Value module, Json payload, Json options)
{
    require_ssa(module.get());
    auto loop = single_loop(payload, module);
    const auto *payload_factor = langsys_cfg::argument(payload, "factor");
    const auto *factor_value = payload_factor ? payload_factor : get(options, "factor");
    const auto factor = literal(factor_value);
    if (!factor || *factor < 2 || *factor > 16)
        throw std::invalid_argument("loop unroll factor must be an integer from 2 through 16");

    // Outside uses of loop-local values must already arrive through exit phis
    // so that each clone can supply its own value on its exiting edge.
    for (const auto *block : blocks(loop.function)) {
        if (block == loop.block)
            continue;
        auto probe = clone(block), body = array();
        for (const auto *instruction : instructions(block)) {
            auto copy = clone(instruction);
            if (opcode(instruction) == "phi" && name(block, "entry") == loop.exit) {
                auto retained = array();
                for (auto edge : items(get(instruction, "incoming")))
                    if (text(either(edge, "block", "from")) != loop.header)
                        push(retained.get(), clone(edge));
                put(copy.get(), "incoming", std::move(retained));
            }
            push(body.get(), std::move(copy));
        }
        put(probe.get(), "instructions", std::move(body));
        const auto used = uses_in_block(probe.get());
        if (std::ranges::any_of(used, [&](const auto &value) { return loop.local.contains(value); }))
            throw std::invalid_argument("loop unrolling requires live-outs to use exit phis");
    }

    std::vector<std::string> labels{loop.header};
    std::vector<NameMap> values(1);
    size_t serial = 1;
    for (long long i = 1; i < *factor; ++i) {
        labels.push_back(fresh_loop_name(loop.reserved, loop.header + ".unrolled", serial));
        values.push_back(loop_names(loop.local, loop.reserved, serial));
    }
    std::map<std::string, std::string> outside;
    for (const auto *block : blocks(loop.function)) {
        const auto label = name(block, "entry");
        if (block != loop.block) {
            const auto targets = successors(block);
            if (std::ranges::find(targets, loop.header) != targets.end())
                outside.emplace(label, label);
        }
    }
    auto rewritten = array();
    for (const auto *block : blocks(loop.function)) {
        const auto label = name(block, "entry");
        if (block == loop.block) {
            for (size_t i = 0; i < labels.size(); ++i) {
                const auto prev = i == 0 ? labels.size() - 1 : i - 1;
                auto copy = cloned_loop_block(loop, labels[i], values[i], labels[prev], values[prev],
                                              i == 0 ? outside : std::map<std::string, std::string>{});
                remap_successors(copy.get(), {{loop.header, labels[(i + 1) % labels.size()]}});
                push(rewritten.get(), std::move(copy));
            }
            continue;
        }
        auto updated = clone(block);
        if (label == loop.exit) {
            for (const auto *instruction : instructions(updated.get())) {
                if (opcode(instruction) != "phi")
                    continue;
                auto *phi = const_cast<mlvm_k_value *>(instruction);
                auto *incoming = get(phi, "incoming");
                for (const auto *edge : items(incoming))
                    if (text(either(edge, "block", "from")) == loop.header)
                        for (size_t i = 1; i < labels.size(); ++i)
                            push(incoming, record(field("block", string(labels[i])),
                                                  field("value", remap_operand(either(edge, "value", "arg"), values[i]))));
            }
        }
        push(rewritten.get(), std::move(updated));
    }
    put(loop.function, "blocks", std::move(rewritten));
    refresh_predecessors(loop.function);
    require_ssa(module.get());
    return record(field("module", std::move(module)), field("copies", integer(*factor)),
                  field("headers", strings(labels)));
}

Value unswitch_single_loop(Value module, Json payload)
{
    require_ssa(module.get());
    auto loop = single_loop(payload, module);
    const auto *condition = branch_condition(loop.block);
    if (loop.local.contains(std::string(text(condition))))
        throw std::invalid_argument("unswitch condition is defined inside the loop");
    const auto labels = block_map(loop.function);
    Names external;
    for (const auto &[label, block] : labels) {
        if (label == loop.header)
            continue;
        const auto targets = successors(block);
        if (std::ranges::find(targets, loop.header) != targets.end())
            external.push_back(label);
    }
    const bool entry = entry_name(loop.function, labels) == loop.header;
    if ((!entry && external.size() != 1) || (entry && !external.empty()))
        throw std::invalid_argument("unswitching a self-loop requires a unique entry edge");

    size_t serial = 1;
    const auto dispatch = fresh_loop_name(loop.reserved, loop.header + ".unswitch", serial);
    const auto repeated = fresh_loop_name(loop.reserved, loop.header + ".repeat", serial);
    const auto names = loop_names(loop.local, loop.reserved, serial);
    const auto until_exit = loop.targets.front() == loop.header ? Names{repeated, loop.header} : Names{loop.header, repeated};
    std::map<std::string, std::string> entries;
    if (!external.empty())
        entries.emplace(external.front(), dispatch);
    auto decision = record(field("name", string(dispatch)), field("instructions", array()),
                           field("condition", clone(condition)), field("successors", strings(until_exit)),
                           field("terminator", record(field("op", string("cond_br")),
                                                       field("cond", clone(condition)),
                                                       field("true_target", string(until_exit.front())),
                                                       field("false_target", string(until_exit.back())))));
    auto once = unconditional_loop_block(cloned_loop_block(loop, loop.header, {}, {}, {}, entries), loop.exit);
    auto repeat = unconditional_loop_block(cloned_loop_block(loop, repeated, names, repeated, names, entries), repeated);
    auto output = array();
    for (const auto *original : blocks(loop.function)) {
        if (original == loop.block) {
            push(output.get(), std::move(decision));
            push(output.get(), std::move(once));
            push(output.get(), std::move(repeat));
            continue;
        }
        auto block = clone(original);
        const auto label = name(original, "entry");
        if (entries.contains(label)) {
            const auto *term = get(original, "terminator");
            if (term && term->kind != MLVM_K_NULL &&
                (!is_one_of(opcode(term), {"jump", "br", "branch", "cond_br", "jnz"}) ||
                 !operands(term).empty()))
                throw std::invalid_argument("unswitch preheader requires an ordinary direct branch");
            for (const auto *instruction : instructions(original))
                if (terminators.contains(opcode(instruction)))
                    throw std::invalid_argument("unswitch preheader requires a separate terminator");
            remap_successors(block.get(), {{loop.header, dispatch}});
        }
        push(output.get(), std::move(block));
    }
    put(loop.function, "blocks", std::move(output));
    if (entry)
        put(loop.function, "entry", string(dispatch));
    refresh_predecessors(loop.function);
    require_ssa(module.get());
    return record(field("module", std::move(module)), field("dispatch", string(dispatch)),
                  field("cloned_header", string(repeated)));
}

#ifdef MLVM_HAVE_ISL
struct RectangularAxis {
    std::string header, preheader, latch, guard;
    Json phi, comparison, update;
    long long lower, upper, stride;
};

RectangularAxis rectangular_axis(const BlockMap &labels, std::string_view header)
{
    const auto candidate = labels.find(std::string(header));
    if (candidate == labels.end())
        throw std::invalid_argument("rectangular loop header does not exist");
    const auto *block = candidate->second;
    const auto body = instructions(block);
    if (body.size() != 2 || opcode(body.front()) != "phi" || opcode(body.back()) != "lt" ||
        successors(block).size() != 2)
        throw std::invalid_argument("rectangular loop header requires one induction phi and one strict upper-bound guard");
    const auto phi = body.front(), comparison = body.back();
    const auto variable = result_name(phi), guard = result_name(comparison);
    const auto conditions = operands(comparison);
    const auto upper = conditions.size() == 2 ? literal(conditions.back()) : std::nullopt;
    if (variable.empty() || guard.empty() || !upper || text(conditions.front()) != variable ||
        text(branch_condition(block)) != guard)
        throw std::invalid_argument("rectangular loop guard must compare its induction against a literal bound");
    const auto *term = get(block, "terminator");
    if (term && term->kind != MLVM_K_NULL && (!conditional_branch(opcode(term)) || !operands(term).empty()))
        throw std::invalid_argument("rectangular loop guard requires explicit branch fields");
    const auto targets = successors(block);
    if ((get(term, "true_target") && text(get(term, "true_target")) != targets[0]) ||
        (get(term, "false_target") && text(get(term, "false_target")) != targets[1]))
        throw std::invalid_argument("rectangular loop terminator disagrees with its CFG edges");
    RectangularAxis axis{std::string(header), {}, {}, guard, phi, comparison, nullptr, 0, *upper, 0};
    for (const auto *incoming : items(get(phi, "incoming"))) {
        const auto predecessor = scalar(either(incoming, "block", "from"));
        const auto *value = either(incoming, "value", "arg");
        if (const auto lower = literal(value)) {
            if (!axis.preheader.empty())
                throw std::invalid_argument("rectangular loop requires one preheader");
            axis.lower = *lower;
            axis.preheader = predecessor;
            continue;
        }
        if (!axis.latch.empty())
            throw std::invalid_argument("rectangular loop requires one latch");
        const auto latch = labels.find(predecessor);
        if (latch == labels.end() || successors(latch->second) != Names{std::string(header)})
            throw std::invalid_argument("rectangular loop latch must jump directly to its header");
        const auto inc = instructions(latch->second);
        if (inc.size() != 1 || opcode(inc.front()) != "add" || result_name(inc.front()) != text(value))
            throw std::invalid_argument("rectangular loop latch requires one induction increment");
        const auto args = operands(inc.front());
        const auto step = args.size() == 2 ? literal(args.back()) : std::nullopt;
        if (!step || *step <= 0 || text(args.front()) != variable)
            throw std::invalid_argument("rectangular loop stride must be a positive literal");
        axis.latch = predecessor;
        axis.update = inc.front();
        axis.stride = *step;
    }
    if (axis.preheader.empty() || axis.latch.empty() || axis.lower >= axis.upper ||
        axis.upper > std::numeric_limits<long long>::max() - axis.stride + 1)
        throw std::invalid_argument("rectangular iteration bounds must be nonempty and cannot overflow at the latch");
    return axis;
}

Value interchange_rectangular(Value module, Json payload, std::string_view operation)
{
    require_ssa(module.get());
    const auto selected = langsys_cfg::required_name(langsys_cfg::argument(payload, "function"), "function");
    const auto outer = langsys_cfg::required_name(langsys_cfg::argument(payload, "outer"), "outer header");
    const auto inner = langsys_cfg::required_name(langsys_cfg::argument(payload, "inner"), "inner header");
    mlvm_k_value *owner = nullptr;
    for (const auto *function : items(get(module.get(), "functions")))
        if (name(function, "anonymous") == selected)
            owner = const_cast<mlvm_k_value *>(function);
    if (!owner || outer == inner)
        throw std::invalid_argument("interchange requires two different headers in the selected function");
    const auto labels = block_map(owner);
    const auto a = rectangular_axis(labels, outer), b = rectangular_axis(labels, inner);
    const auto outer_edges = successors(labels.at(a.header)), inner_edges = successors(labels.at(b.header));
    const auto body = inner_edges.front();
    if (outer_edges.front() != b.preheader || inner_edges.back() != a.latch ||
        successors(labels.at(b.preheader)) != Names{b.header} || !instructions(labels.at(b.preheader)).empty() ||
        successors(labels.at(body)) != Names{b.latch})
        throw std::invalid_argument("loop interchange requires an isolated, perfectly nested two-axis CFG");
    const NameSet region{a.header, a.latch, b.preheader, b.header, b.latch, body};
    if (region.size() != 6 || region.contains(a.preheader) || region.contains(outer_edges.back()))
        throw std::invalid_argument("rectangular loop roles must refer to six distinct internal blocks");
    std::map<std::string, NameSet> predecessors;
    for (const auto &[label, node] : labels)
        for (const auto &target : successors(node))
            predecessors[target].insert(label);
    if (predecessors[a.header] != NameSet{a.preheader, a.latch} ||
        predecessors[b.header] != NameSet{b.preheader, b.latch} ||
        predecessors[b.preheader] != NameSet{a.header} || predecessors[a.latch] != NameSet{b.header} ||
        predecessors[body] != NameSet{b.header} || predecessors[b.latch] != NameSet{body})
        throw std::invalid_argument("rectangular loop contains an additional internal entry edge");
    for (const auto &label : {a.latch, b.preheader, b.latch, body}) {
        const auto *node = labels.at(label);
        const auto *term = get(node, "terminator");
        if ((term && term->kind != MLVM_K_NULL && !is_one_of(opcode(term), {"br", "jump"})) ||
            get(node, "condition"))
            throw std::invalid_argument("rectangular loop path requires ordinary unconditional edges");
    }

    NameSet local;
    for (const auto &label : region)
        for (const auto *instruction : instructions(labels.at(label)))
            if (const auto result = result_name(instruction); !result.empty())
                local.insert(result);
    for (const auto &[label, node] : labels)
        if (!region.contains(label) &&
            std::ranges::any_of(uses_in_block(node), [&](const auto &value) { return local.contains(value); }))
            throw std::invalid_argument("rectangular loop interchange does not support live-outs");
    const auto first_induction = result_name(a.phi), second_induction = result_name(b.phi);
    const NameSet controls{a.guard, b.guard, result_name(a.update), result_name(b.update)};
    if (std::ranges::any_of(uses_in_block(labels.at(body)), [&](const auto &value) { return controls.contains(value); }))
        throw std::invalid_argument("loop body can depend on induction values but not control or latch temporaries");

    auto reads = array(), writes = array();
    const auto *verified = langsys_cfg::argument(payload, "verified_accesses");
    for (const auto *instruction : instructions(labels.at(body))) {
        const auto op = opcode(instruction);
        if (op == "load" || op == "store") {
            const auto *access = get(instruction, "access");
            if (truth(get(instruction, "volatile"), false) || truth(get(instruction, "atomic"), false) ||
                !verified || verified->kind != MLVM_K_BOOL || !verified->as.boolean ||
                text(access).empty())
                throw std::invalid_argument("interchange requires complete, nontrapping affine access annotations");
            push(op == "load" ? reads.get() : writes.get(), clone(access));
        } else if (!is_one_of(op, {"const", "copy", "mov", "field_addr", "gep", "nop"})) {
            throw std::invalid_argument("interchange rejects opaque or potentially trapping loop body operations");
        }
    }
    const auto bounds = [](const RectangularAxis &axis, std::string_view variable) {
        const auto v = std::string(variable), lower = std::to_string(axis.lower);
        return lower + " <= " + v + " < " + std::to_string(axis.upper) +
            " and (" + v + " - (" + lower + ")) mod " + std::to_string(axis.stride) + " = 0";
    };
    const auto domain = "{ S[i,j] : " + bounds(a, "i") + " and " + bounds(b, "j") + " }";
    auto accesses = record(field("reads", std::move(reads)), field("writes", std::move(writes)));
    require_interchange_legal(domain, accesses.get());

    const auto header = [&](const RectangularAxis &destination, const RectangularAxis &source) {
        auto block = clone(labels.at(destination.header));
        auto phi = clone(source.phi), incoming = array();
        for (const auto *edge : items(get(source.phi, "incoming"))) {
            const auto from = text(either(edge, "block", "from"));
            push(incoming.get(), record(field("block", string(from == source.preheader ? destination.preheader
                                                                                       : destination.latch)),
                                        field("value", clone(either(edge, "value", "arg")))));
        }
        put(phi.get(), "incoming", std::move(incoming));
        auto body = array();
        push(body.get(), std::move(phi));
        push(body.get(), clone(source.comparison));
        put(block.get(), "instructions", std::move(body));
        if (get(block.get(), "condition"))
            put(block.get(), "condition", string(source.guard));
        if (auto *term = get(block.get(), "terminator")) {
            for (const auto key : {"cond", "condition"})
                if (get(term, key))
                    put(term, key, string(source.guard));
        }
        return block;
    };
    auto output = array();
    for (const auto *block : blocks(owner)) {
        const auto label = name(block, "entry");
        if (label == a.header || label == b.header) {
            push(output.get(), label == a.header ? header(a, b) : header(b, a));
        } else {
            auto updated = clone(block);
            if (label == a.latch || label == b.latch) {
                auto body = array();
                push(body.get(), clone(label == a.latch ? b.update : a.update));
                put(updated.get(), "instructions", std::move(body));
            }
            push(output.get(), std::move(updated));
        }
    }
    put(owner, "blocks", std::move(output));
    require_ssa(module.get());
    return record(field("module", std::move(module)), field("operation", string(operation)),
                  field("outer_induction", string(second_induction)),
                  field("inner_induction", string(first_induction)));
}
#endif

Value native_optimization(std::string_view kernel, std::string_view operation, Json payload)
{
    if (is_one_of(kernel, {"langsys.optimization.common_subexpression_elimination",
                           "langsys.optimization.global_value_numbering", "langsys.ir.value_numbering"}))
        return language_value_numbering(operation, langsys_cfg::validated_module(data(payload)));
    if (kernel == "langsys.optimization.inlining" && operation == "clone_function_body")
        return clone_function(langsys_cfg::validated_module(data(payload)), payload);
    if (kernel == "langsys.optimization.inlining" && operation == "inline_calls") {
        auto module = langsys_cfg::validated_module(data(payload));
        require_ssa(module.get());
        auto result = inline_calls(normalized(module.get()), payload);
        require_ssa(get(result.get(), "module"));
        return result;
    }
    if (kernel == "langsys.optimization.strength_reduction")
        return strength_reduce(langsys_cfg::validated_module(data(payload)), operation == "rewrite_inductions");
    if (kernel == "langsys.optimization.sparse_conditional_constant_propagation")
        return sparse_constant_propagation(langsys_cfg::validated_module(data(payload)),
                                           operation == "prune_feasible_edges");
    if (kernel == "langsys.transformer.outlining" && operation == "find_cold_region") {
        auto module = langsys_cfg::validated_module(data(payload));
        auto result = outline_cold(std::move(module), payload);
        return record(field("cold_candidates", clone(get(result.get(), "cold_candidates"))),
                      field("threshold", clone(get(result.get(), "threshold"))));
    }
    if (kernel == "langsys.transformer.outlining")
        return outline_block(langsys_cfg::validated_module(data(payload)), payload);
    if (kernel == "langsys.transformer.loop_unswitch" && operation == "find_invariant_condition") {
        auto module = langsys_cfg::validated_module(data(payload));
        require_ssa(module.get());
        auto result = loop_pass("unswitch_loop", normalized(module.get()));
        return record(field("unswitch_candidates", clone(get(result.get(), "unswitch_candidates"))),
                      field("total", clone(get(result.get(), "total"))));
    }
    if (kernel == "langsys.transformer.loop_unswitch")
        return unswitch_single_loop(langsys_cfg::validated_module(data(payload)), payload);
    if (kernel == "langsys.optimization.loop_interchange") {
#ifdef MLVM_HAVE_ISL
        return interchange_rectangular(langsys_cfg::validated_module(data(payload)), payload, operation);
#else
        throw Unavailable("loop interchange requires libisl dependence checking");
#endif
    }
    return {};
}

} // namespace

Value optimization(std::string_view kernel, std::string_view operation,
                   const mlvm_k_value *payload, const mlvm_k_value *options)
{
    constexpr std::string_view prefix = "langsys.optimization.";
    if (kernel == "langsys.optimization.loop_unrolling")
        return unroll_single_loop(langsys_cfg::validated_module(data(payload)), payload, options);
    if (kernel.starts_with("langsys."))
        if (auto result = native_optimization(kernel, operation, payload))
            return result;
    if (kernel.starts_with(prefix))
        return language_transform(kernel.substr(prefix.size()), operation, data(payload));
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
