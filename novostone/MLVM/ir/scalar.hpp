#pragma once

#include "../kernel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace mlvm::ir::scalar {

enum class Type { none, i64, f64, boolean };
enum class Issue { invalid, unsupported, conflict };

struct Error : std::invalid_argument {
    Issue issue;
    Error(Issue reason, std::string message) : std::invalid_argument(std::move(message)), issue(reason) {}
};

struct Operator {
    std::string_view name;
    Type operands;
    Type result;
    std::size_t arity;
};

inline constexpr Operator operators[] = {
    {"const", Type::none, Type::none, 0},
    {"ret", Type::none, Type::none, 1},
    {"add", Type::i64, Type::i64, 2},
    {"sub", Type::i64, Type::i64, 2},
    {"mul", Type::i64, Type::i64, 2},
    {"fadd", Type::f64, Type::f64, 2},
    {"fsub", Type::f64, Type::f64, 2},
    {"fmul", Type::f64, Type::f64, 2},
    {"fdiv", Type::f64, Type::f64, 2},
    {"eq", Type::none, Type::boolean, 2},
    {"ne", Type::none, Type::boolean, 2},
    {"lt", Type::f64, Type::boolean, 2},
    {"le", Type::f64, Type::boolean, 2},
    {"gt", Type::f64, Type::boolean, 2},
    {"ge", Type::f64, Type::boolean, 2},
    {"and", Type::boolean, Type::boolean, 2},
    {"or", Type::boolean, Type::boolean, 2},
    {"not", Type::boolean, Type::boolean, 1},
};

inline Type type(std::string_view name)
{
    if (name == "i64") return Type::i64;
    if (name == "f64") return Type::f64;
    if (name == "bool") return Type::boolean;
    if (name.empty()) return Type::none;
    throw Error(Issue::unsupported, "unsupported scalar type: " + std::string(name));
}

inline std::string_view spelling(Type type)
{
    switch (type) {
    case Type::i64: return "i64";
    case Type::f64: return "f64";
    case Type::boolean: return "bool";
    case Type::none: return {};
    }
    return {};
}

using Literal = std::variant<std::monostate, bool, std::int64_t, double>;

struct Instruction {
    std::uint32_t id;
    std::string opcode;
    Type type;
    std::vector<std::uint32_t> operands;
    Literal literal;
    std::string origin;
};

// A closed scalar block has a single return and no external state, parameters,
// control-flow edges, or opaque operations. IDs identify prior SSA results.
class Block {
public:
    Type operand_type(std::uint32_t id) const
    {
        const auto definition = definitions.find(id);
        if (definition == definitions.end())
            throw Error(Issue::invalid, "operand %" + std::to_string(id) + " must name an earlier definition");
        return definition->second;
    }

    void append(Instruction instruction)
    {
        if (terminated)
            throw Error(Issue::invalid, "ret must end the block");
        const auto op = std::ranges::find(operators, instruction.opcode, &Operator::name);
        if (op == std::end(operators))
            throw Error(Issue::unsupported, "unsupported opcode");
        if (definitions.contains(instruction.id))
            throw Error(Issue::conflict, "duplicate instruction ID");
        if (instruction.operands.size() != op->arity)
            throw Error(Issue::invalid, "expected " + std::to_string(op->arity) + " SSA operands");

        const bool constant = instruction.opcode == "const";
        const bool returns = instruction.opcode == "ret";
        if (constant) {
            const auto &literal = instruction.literal;
            if (!((instruction.type == Type::i64 && std::holds_alternative<std::int64_t>(literal)) ||
                  (instruction.type == Type::boolean && std::holds_alternative<bool>(literal)) ||
                  (instruction.type == Type::f64 && std::holds_alternative<double>(literal) &&
                   std::isfinite(std::get<double>(literal)))))
                throw Error(Issue::invalid, "const requires a finite literal matching its type");
        } else {
            if (!std::holds_alternative<std::monostate>(instruction.literal))
                throw Error(Issue::invalid, "unexpected immediate");
            if (instruction.type != op->result)
                throw Error(Issue::invalid, returns ? "ret has no result type" : "incorrect or missing result type");
            auto expected = op->operands;
            for (const auto operand : instruction.operands) {
                const auto actual = operand_type(operand);
                if (expected == Type::none)
                    expected = actual;
                if (actual != expected)
                    throw Error(Issue::invalid, "operand type mismatch");
            }
        }
        const auto id = instruction.id;
        const auto result_type = instruction.type;
        instructions.push_back(std::move(instruction));
        if (!returns) {
            try {
                definitions.emplace(id, result_type);
            } catch (...) {
                instructions.pop_back();
                throw;
            }
        }
        terminated = returns;
    }

    const std::vector<Instruction>& code() const
    {
        if (!terminated)
            throw Error(Issue::invalid, "scalar block requires a final ret");
        return instructions;
    }

private:
    std::vector<Instruction> instructions;
    std::map<std::uint32_t, Type> definitions;
    bool terminated = false;
};

namespace detail {

inline std::string_view text(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_STRING ? std::string_view(value->as.string) : std::string_view{};
}

inline bool empty_array(const mlvm_k_value *value)
{
    return !value || (value->kind == MLVM_K_ARRAY && value->as.array.len == 0);
}

inline const mlvm_k_value *only_item(const mlvm_k_value *value, const char *message)
{
    if (!value || value->kind != MLVM_K_ARRAY || value->as.array.len != 1)
        throw Error(Issue::invalid, message);
    return value->as.array.items[0];
}

inline Literal literal(Type type, const mlvm_k_value *value)
{
    if (value) {
        if (type == Type::boolean && value->kind == MLVM_K_BOOL)
            return bool(value->as.boolean);
        if (type == Type::i64 && value->kind == MLVM_K_INTEGER)
            return static_cast<std::int64_t>(value->as.integer);
        if (type == Type::f64 && value->kind == MLVM_K_NUMBER)
            return value->as.number;
        // A JSON number without a decimal point may be represented as i64.
        constexpr long long exact_limit = 1LL << 53;
        if (type == Type::f64 && value->kind == MLVM_K_INTEGER &&
            value->as.integer >= -exact_limit && value->as.integer <= exact_limit)
            return static_cast<double>(value->as.integer);
    }
    throw Error(Issue::invalid, "const requires a literal matching its type");
}

} // namespace detail

// Convert a typed module envelope into the shared scalar contract.
inline Block from_module(const mlvm_k_value *module)
{
    using namespace detail;
    if (!empty_array(mlvm_k_get(module, "globals")) ||
        !empty_array(mlvm_k_get(module, "declarations")))
        throw Error(Issue::invalid, "scalar IR does not support globals or declarations");
    const auto *function = only_item(mlvm_k_get(module, "functions"), "scalar IR requires one function");
    if (!empty_array(mlvm_k_get(function, "params")))
        throw Error(Issue::invalid, "scalar IR entry cannot have parameters");
    const auto *block = only_item(mlvm_k_get(function, "blocks"), "scalar IR requires one block");
    if (!empty_array(mlvm_k_get(block, "successors")))
        throw Error(Issue::invalid, "scalar IR does not support block successors");
    if (const auto *entry = mlvm_k_get(function, "entry");
        entry && (text(entry).empty() || text(entry) != text(mlvm_k_get(block, "name"))))
        throw Error(Issue::invalid, "scalar IR entry must name its only block");
    const auto *instructions = mlvm_k_get(block, "instructions");
    if (!instructions || instructions->kind != MLVM_K_ARRAY)
        throw Error(Issue::invalid, "scalar IR block instructions must be an array");
    if (instructions->as.array.len >= std::numeric_limits<std::uint32_t>::max())
        throw Error(Issue::invalid, "scalar IR has too many instructions");

    Block program;
    std::map<std::string_view, std::uint32_t> names;
    const auto resolve = [&](std::string_view name) {
        const auto found = names.find(name);
        if (found == names.end())
            throw Error(Issue::invalid, "expected a defined SSA operand: " + std::string(name));
        return found->second;
    };
    for (std::size_t i = 0; i < instructions->as.array.len; ++i) {
        const auto *record = instructions->as.array.items[i];
        const auto opcode = text(mlvm_k_get(record, "op"));
        const auto name = text(mlvm_k_get(record, "result"));
        const auto origin = "instruction " + std::to_string(i + 1);
        try {
            if (name.empty() || names.contains(name))
                throw Error(Issue::conflict, "expected a unique, nonempty SSA result");
            Instruction instruction{static_cast<std::uint32_t>(i + 1), std::string(opcode),
                type(text(mlvm_k_get(record, "type"))), {}, {}, origin};
            if (const auto *args = mlvm_k_get(record, "operands")) {
                if (args->kind != MLVM_K_ARRAY)
                    throw Error(Issue::invalid, "operands must be an array");
                for (std::size_t operand = 0; operand < args->as.array.len; ++operand)
                    instruction.operands.push_back(resolve(text(args->as.array.items[operand])));
            }
            if (opcode == "const")
                instruction.literal = literal(instruction.type, mlvm_k_get(record, "value"));
            else if (mlvm_k_get(record, "value"))
                throw Error(Issue::invalid, "unexpected immediate");
            program.append(std::move(instruction));
            names.emplace(name, static_cast<std::uint32_t>(i + 1));
        } catch (const Error& error) {
            throw Error(error.issue, "scalar IR " + origin + " (" + std::string(opcode) + "): " + error.what());
        }
    }
    const auto *ret = mlvm_k_get(block, "terminator");
    if (text(mlvm_k_get(ret, "op")) != "ret" || !empty_array(mlvm_k_get(ret, "operands")))
        throw Error(Issue::invalid, "scalar IR requires a ret terminator with one SSA value");
    program.append({static_cast<std::uint32_t>(instructions->as.array.len + 1), "ret", Type::none,
                    {resolve(text(mlvm_k_get(ret, "value")))}, {}, "terminator"});
    return program;
}

} // namespace mlvm::ir::scalar
