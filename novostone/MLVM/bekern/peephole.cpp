#include "detail.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace mlvm::bekern::detail {
namespace isel_support {
std::string python_string(const mlvm_k_value *, bool quote = false);
std::vector<const mlvm_k_value *> instructions(const mlvm_k_value *);
const mlvm_k_value *field(const mlvm_k_value *, std::initializer_list<std::string_view>);
Value iterable(const mlvm_k_value *);
Value instruction_args(const mlvm_k_value *, std::string &);
Value inspect_instructions(std::string_view, const mlvm_k_value *);
}

Value fold_branches(std::string_view, const mlvm_k_value *);

namespace {

using namespace isel_support;

constexpr std::string_view operand_keys[] = {"value", "name", "virtual", "reg"};
using Names = std::set<std::string>;

std::optional<std::string> operand_name(const mlvm_k_value *argument)
{
    if (argument->kind == MLVM_K_STRING) {
        const auto name = text(argument);
        for (const auto *prefix : {"%", "v", "tmp", "r", "x"})
            if (name.starts_with(prefix))
                return std::string(name);
    } else {
        for (const auto key : operand_keys)
            if (const auto *value = get(argument, key); value && value->kind == MLVM_K_STRING)
                return std::string(text(value));
    }
    return std::nullopt;
}

void add_names(Names &names, const mlvm_k_value *value)
{
    if (!value || value->kind == MLVM_K_NULL)
        return;
    if (value->kind == MLVM_K_STRING) {
        names.emplace(text(value));
    } else {
        const auto entries = iterable(value);
        for (const auto *entry : items(entries.get()))
            if (entry->kind != MLVM_K_NULL)
                names.insert(python_string(entry));
    }
}

struct LiveInstruction {
    std::string opcode;
    Names uses;
    Names defs;
};

LiveInstruction liveness(const mlvm_k_value *instruction)
{
    LiveInstruction result;
    auto args = instruction_args(instruction, result.opcode);
    add_names(result.defs, field(instruction, {"def", "defs"}));
    add_names(result.uses, field(instruction, {"use", "uses"}));
    const auto operands = items(args.get());
    size_t start = 0;
    if (result.defs.empty() && !operands.empty()) {
        const auto first = operand_name(operands.front());
        const auto *produced = get(instruction, "result");
        const std::string_view opcode = result.opcode;
        if (first && !first->empty() &&
            ((produced && produced->kind != MLVM_K_NULL) ||
             opcode.starts_with("mov") || opcode.starts_with("copy") ||
             opcode.starts_with("add") || opcode.starts_with("sub") ||
             opcode.starts_with("mul") || opcode.starts_with("load") ||
             opcode.starts_with("const"))) {
            result.defs.insert(*first);
            start = 1;
        }
    }
    for (size_t i = start; i < operands.size(); ++i)
        if (const auto name = operand_name(operands[i]); name && !result.defs.count(*name))
            result.uses.insert(*name);
    return result;
}

Value propagate(const mlvm_k_value *payload)
{
    std::map<std::string, std::string, std::less<>> replacements;
    auto output = array();
    for (const auto *instruction : instructions(payload)) {
        std::string opcode;
        auto args = instruction_args(instruction, opcode);
        for (size_t i = 0; i < args->as.array.len; ++i) {
            auto *argument = args->as.array.items[i];
            if (argument->kind == MLVM_K_STRING) {
                if (const auto it = replacements.find(text(argument)); it != replacements.end()) {
                    auto replacement = string(it->second);
                    mlvm_k_free(argument);
                    args->as.array.items[i] = replacement.release();
                }
            } else if (argument->kind == MLVM_K_OBJECT) {
                for (const auto key : operand_keys) {
                    const auto *value = get(argument, key);
                    if (value && value->kind == MLVM_K_STRING) {
                        if (const auto it = replacements.find(text(value)); it != replacements.end())
                            put(argument, key, string(it->second));
                    }
                }
            }
        }
        if ((opcode == "copy" || opcode == "mov") && args->as.array.len >= 2) {
            const auto source = operand_name(args->as.array.items[0]);
            const auto destination = operand_name(args->as.array.items[1]);
            if (source && destination) {
                replacements[*destination] = *source;
                continue;
            }
        }
        auto item = instruction->kind == MLVM_K_OBJECT ? clone(instruction) : object();
        put(item.get(), "opcode", string(opcode));
        put(item.get(), "args", std::move(args));
        push(output.get(), std::move(item));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "replaced", integer(replacements.size()));
    return result;
}

Value eliminate_dead_copies(const mlvm_k_value *payload)
{
    const auto input = instructions(payload);
    Names used;
    std::vector<bool> live(input.size(), true);
    size_t removed = 0;
    for (size_t i = input.size(); i-- > 0;) {
        const auto info = liveness(input[i]);
        used.insert(info.uses.begin(), info.uses.end());
        if ((info.opcode == "copy" || info.opcode == "mov") &&
            !info.defs.empty() && !used.count(*info.defs.begin())) {
            live[i] = false;
            ++removed;
        }
    }
    auto output = array();
    for (size_t i = 0; i < input.size(); ++i)
        if (live[i])
            push(output.get(), clone(input[i]));
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "removed", integer(removed));
    return result;
}

Value available_expressions(const mlvm_k_value *payload)
{
    auto output = array();
    const auto input = instructions(payload);
    std::map<std::string, std::vector<size_t>> occurrences;
    for (size_t i = 0; i < input.size(); ++i) {
        std::string opcode;
        const auto args = instruction_args(input[i], opcode);
        std::string expression = opcode + "(";
        for (size_t j = 0; j < args->as.array.len; ++j) {
            if (j)
                expression += ',';
            expression += python_string(args->as.array.items[j]);
        }
        occurrences[expression + ")"].push_back(i);
        push(output.get(), clone(input[i]));
    }
    auto available = object();
    for (const auto &[expression, indices] : occurrences) {
        if (indices.size() <= 1)
            continue;
        auto sites = array();
        for (const auto index : indices)
            push(sites.get(), integer(index));
        put(available.get(), expression, std::move(sites));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "count", integer(available->as.object.len));
    put(result.get(), "avail", std::move(available));
    return result;
}

Value delay_slots(std::string_view operation, const mlvm_k_value *payload)
{
    auto input = instructions(payload);
    auto sites = array();
    std::optional<size_t> first;
    for (size_t i = 0; i < input.size(); ++i) {
        std::string opcode;
        instruction_args(input[i], opcode);
        if (opcode == "branch" || opcode == "jmp" || opcode == "call" || opcode == "ret") {
            if (!first)
                first = i;
            push(sites.get(), integer(i));
        }
    }
    const bool filled = operation == "fill_delay_slot" && first && *first > 0;
    if (filled) {
        // The source uses the original branch position when inserting into the shortened list.
        const auto last = std::min(*first + 2, input.size());
        std::rotate(input.begin() + *first - 1, input.begin() + *first, input.begin() + last);
    }
    auto output = array();
    for (const auto *item : input)
        push(output.get(), clone(item));
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "candidates", std::move(sites));
    put(result.get(), "filled", boolean(filled));
    return result;
}

} // namespace

Value peephole(std::string_view, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    if (operation == "propagate_copies" || operation == "fold_in_place" ||
        operation == "replace_cse" || operation == "apply_rules" ||
        operation == "slide_window" || operation == "match_replace")
        return propagate(payload);
    if (operation == "eliminate_dead_copy")
        return eliminate_dead_copies(payload);
    if (operation == "avail_expr" || operation == "invalidate_kill")
        return available_expressions(payload);
    if (operation == "fold_branch" || operation == "redirect_jump" || operation == "eliminate_unreachable")
        return fold_branches(operation, payload);
    if (operation == "find_fill_candidates" || operation == "fill_delay_slot" || operation == "annul_if_needed")
        return delay_slots(operation, payload);
    return inspect_instructions(operation, payload);
}

} // namespace mlvm::bekern::detail
