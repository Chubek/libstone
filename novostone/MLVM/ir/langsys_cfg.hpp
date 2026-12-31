#ifndef MLVM_LANGSYS_CFG_HPP
#define MLVM_LANGSYS_CFG_HPP

#include "compiler_detail.hpp"

#include <set>

namespace mlvm::ilkern::detail::langsys_cfg {

inline const mlvm_k_value *first(const mlvm_k_value *record, std::string_view key,
                                std::string_view fallback)
{
    const auto *value = get(record, key);
    return value ? value : get(record, fallback);
}

inline const mlvm_k_value *argument(const mlvm_k_value *payload, std::string_view key)
{
    const auto *value = get(payload, key);
    return value ? value : get(data(payload), key);
}

inline std::string_view required_name(const mlvm_k_value *value, std::string_view field)
{
    auto label = text(value);
    if (label.empty())
        throw std::invalid_argument(std::string(field) + " must be a nonempty string");
    return label;
}

inline const mlvm_k_value *require_array(const mlvm_k_value *value, std::string_view field)
{
    if (!value || value->kind != MLVM_K_ARRAY)
        throw std::invalid_argument(std::string(field) + " must be an array");
    return value;
}

inline void validate_branches(const mlvm_k_value *block)
{
    const auto *successor_value = get(block, "successors");
    const auto successors = successor_value ? items(require_array(successor_value, "block successors"))
                                            : std::vector<const mlvm_k_value *>{};
    const auto *body = get(block, "instructions");
    const auto instructions = body ? items(require_array(body, "block instructions"))
                                   : std::vector<const mlvm_k_value *>{};
    const auto *last = instructions.empty() ? nullptr : instructions.back();
    const auto *explicit_terminator = get(block, "terminator");
    const auto *term = explicit_terminator && explicit_terminator->kind != MLVM_K_NULL
        ? explicit_terminator : last;
    const auto op = text(first(term, "op", "opcode"));
    const bool jump = op == "jump" || op == "br";
    const bool branch = op == "branch" || op == "cond_br" || op == "jnz";
    const bool exit = op == "ret" || op == "return" || op == "throw" || op == "panic" ||
                      op == "unreachable";
    if (exit && !successors.empty())
        throw std::invalid_argument("return or terminal instruction cannot have CFG successors");
    if (jump && successors.size() != 1)
        throw std::invalid_argument("unconditional branch requires one CFG successor");
    if (branch && successors.size() != 2)
        throw std::invalid_argument("conditional branch requires two CFG successors");
    const auto agree = [&](std::string_view key, size_t index) {
        if (const auto *value = get(term, key);
            value && (index >= successors.size() || text(value) != text(successors[index])))
            throw std::invalid_argument("branch target disagrees with CFG successor: " + std::string(key));
    };
    if (jump)
        agree("target", 0);
    if (jump && first(term, "operands", "args")) {
        const auto args = items(require_array(first(term, "operands", "args"), "branch operands"));
        if ((!args.empty() && (args.size() != 1 || text(args.front()) != text(successors.front()))) ||
            (args.empty() && !get(term, "target")))
            throw std::invalid_argument("unconditional branch operand disagrees with CFG successor");
    }
    if (jump && !get(term, "target") && !first(term, "operands", "args"))
        throw std::invalid_argument("unconditional branch requires an explicit target");
    if (branch) {
        agree("true_target", 0);
        agree("false_target", 1);
        const auto *explicit_condition = first(term, "condition", "cond");
        const auto *block_condition = get(block, "condition");
        const auto *argument_value = first(term, "operands", "args");
        const auto arguments = argument_value ? items(require_array(argument_value, "branch operands"))
                                              : std::vector<const mlvm_k_value *>{};
        if (!arguments.empty()) {
            const size_t first_target = explicit_condition ? 0 : 1;
            if (arguments.size() != first_target && arguments.size() != first_target + 2)
                throw std::invalid_argument("conditional branch operands must identify its two CFG successors");
            if (first_target && block_condition &&
                ((block_condition->kind != MLVM_K_STRING && block_condition->kind != MLVM_K_BOOL &&
                  block_condition->kind != MLVM_K_INTEGER) || arguments.front()->kind != block_condition->kind ||
                 (block_condition->kind == MLVM_K_STRING && text(arguments.front()) != text(block_condition)) ||
                 (block_condition->kind == MLVM_K_BOOL && arguments.front()->as.boolean != block_condition->as.boolean) ||
                 (block_condition->kind == MLVM_K_INTEGER && arguments.front()->as.integer != block_condition->as.integer)))
                throw std::invalid_argument("branch operand disagrees with block condition");
            if (arguments.size() == first_target + 2 &&
                (text(arguments[first_target]) != text(successors[0]) ||
                 text(arguments[first_target + 1]) != text(successors[1])))
                throw std::invalid_argument("conditional branch operands disagree with CFG successors");
        }
        if ((!get(term, "true_target") || !get(term, "false_target")) &&
            arguments.size() != (explicit_condition ? 2u : 3u))
            throw std::invalid_argument("conditional branch requires explicit CFG targets");
        const auto *condition = explicit_condition ? explicit_condition
            : block_condition ? block_condition : arguments.empty() ? nullptr : arguments.front();
        if (!condition || condition->kind == MLVM_K_NULL || condition->kind == MLVM_K_OBJECT ||
            condition->kind == MLVM_K_ARRAY)
            throw std::invalid_argument("conditional branch requires a scalar condition");
        if (explicit_condition && block_condition &&
            ((block_condition->kind != MLVM_K_STRING && block_condition->kind != MLVM_K_BOOL &&
              block_condition->kind != MLVM_K_INTEGER) || explicit_condition->kind != block_condition->kind ||
             (explicit_condition->kind == MLVM_K_STRING && text(explicit_condition) != text(block_condition)) ||
             (explicit_condition->kind == MLVM_K_BOOL && explicit_condition->as.boolean != block_condition->as.boolean) ||
             (explicit_condition->kind == MLVM_K_INTEGER && explicit_condition->as.integer != block_condition->as.integer)))
            throw std::invalid_argument("branch condition disagrees with block condition");
    }
    if (!jump && !branch && !exit && op != "switch" && successors.size() > 1) {
        const auto *condition = get(block, "condition");
        if (successors.size() != 2 || !condition || condition->kind == MLVM_K_NULL ||
            condition->kind == MLVM_K_OBJECT || condition->kind == MLVM_K_ARRAY)
            throw std::invalid_argument("multi-successor block requires an explicit conditional branch");
    }
}

inline void check_instruction(const mlvm_k_value *instruction)
{
    required_name(first(instruction, "op", "opcode"), "instruction opcode");
    if (!get(instruction, "result") && get(instruction, "id"))
        throw std::invalid_argument("this CFG operation requires named IL results");
    if (const auto *result = get(instruction, "result");
        result && result->kind != MLVM_K_NULL && result->kind != MLVM_K_STRING)
        throw std::invalid_argument("instruction result must be a name or null");
    if (const auto *args = first(instruction, "operands", "args"))
        for (const auto *arg : items(require_array(args, "instruction operands")))
            if (arg->kind == MLVM_K_OBJECT || arg->kind == MLVM_K_ARRAY)
                throw std::invalid_argument("instruction operands must be scalar IL values");
    if (const auto *incoming = get(instruction, "incoming"))
        for (const auto *edge : items(require_array(incoming, "phi incoming edges"))) {
            required_name(first(edge, "block", "from"), "phi predecessor");
            const auto *value = first(edge, "value", "arg");
            if (!value || value->kind == MLVM_K_OBJECT || value->kind == MLVM_K_ARRAY)
                throw std::invalid_argument("phi incoming value must be a scalar IL value");
        }
    if (const auto *condition = first(instruction, "condition", "cond");
        condition && condition->kind != MLVM_K_STRING && condition->kind != MLVM_K_BOOL &&
        condition->kind != MLVM_K_INTEGER)
        throw std::invalid_argument("instruction condition must be a boolean, integer or named value");
}

// These catalog records use named IL values and explicit successor arrays.
// A caller can supply a module, a function, or one wrapped in `data`/`module`.
inline Value validated_module(const mlvm_k_value *input)
{
    if (const auto *nested = get(input, "module"))
        input = nested;
    if (const auto *nested = get(input, "function"); nested && nested->kind == MLVM_K_OBJECT)
        input = nested;
    auto result = object();
    if (get(input, "functions")) {
        result = clone(input);
    } else {
        if (!get(input, "blocks"))
            throw std::invalid_argument("expected an IR module with functions or a named function with blocks");
        auto functions = array();
        push(functions.get(), clone(input));
        put(result.get(), "functions", std::move(functions));
    }

    std::set<std::string_view> function_names;
    for (const auto *function : items(require_array(get(result.get(), "functions"), "functions"))) {
            const auto name = required_name(get(function, "name"), "function name");
        if (!function_names.insert(name).second)
            throw std::invalid_argument("duplicate function name: " + std::string(name));
        if (const auto *params = get(function, "params"))
            for (const auto *parameter : items(require_array(params, "function parameters")))
                required_name(parameter->kind == MLVM_K_OBJECT ? get(parameter, "name") : parameter,
                              "parameter name");

        const auto blocks = items(require_array(get(function, "blocks"), "function blocks"));
        std::set<std::string_view> labels;
        for (const auto *block : blocks) {
            if (const auto *condition = get(block, "condition");
                condition && condition->kind != MLVM_K_STRING && condition->kind != MLVM_K_BOOL &&
                condition->kind != MLVM_K_INTEGER)
                throw std::invalid_argument("block condition must be a boolean, integer or named value");
            auto label = required_name(get(block, "name"), "block name");
            if (!labels.insert(label).second)
                throw std::invalid_argument("duplicate block name: " + std::string(label));
        }
        if (const auto *entry = get(function, "entry");
            entry && !labels.contains(required_name(entry, "entry block")))
            throw std::invalid_argument("function entry does not name a block");
        if (blocks.empty())
            throw std::invalid_argument("expected at least one block per function");
        for (const auto *block : blocks) {
            if (const auto *successors = get(block, "successors")) {
                std::set<std::string_view> unique;
                for (const auto *successor : items(require_array(successors, "block successors"))) {
                    const auto label = required_name(successor, "successor name");
                    if (!labels.contains(label))
                        throw std::invalid_argument("successor does not name a block");
                    if (!unique.insert(label).second)
                        throw std::invalid_argument("duplicate CFG successors require explicit edge identities");
                }
            }
            if (const auto *body = get(block, "instructions"))
                for (const auto *instruction : items(require_array(body, "block instructions")))
                    check_instruction(instruction);
            if (const auto *term = get(block, "terminator"); term && term->kind != MLVM_K_NULL)
                check_instruction(term);
        }
    }
    return result;
}

} // namespace mlvm::ilkern::detail::langsys_cfg

#endif
