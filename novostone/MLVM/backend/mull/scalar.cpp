#include "pipeline.hpp"
#include "../../dialect/registry.hpp"
#include "../../syntax/module.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <span>
#include <stdexcept>
#include <unordered_map>

namespace mlvm::backend::mull {
namespace {

std::string_view text(const mlvm_k_value* value)
{
    return value && value->kind == MLVM_K_STRING ? std::string_view(value->as.string)
                                                : std::string_view{};
}

bool empty_array(const mlvm_k_value* value)
{
    return !value || (value->kind == MLVM_K_ARRAY && value->as.array.len == 0);
}

const mlvm_k_value* only_item(const mlvm_k_value* value, const char* message)
{
    if (!value || value->kind != MLVM_K_ARRAY || value->as.array.len != 1)
        throw std::invalid_argument(message);
    return value->as.array.items[0];
}

std::string number_literal(double number)
{
    char buffer[64];
    if (std::isfinite(number)) {
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), number);
        if (result.ec == std::errc{})
            return std::string(buffer, result.ptr);
    }
    throw std::invalid_argument("const requires a finite f64 literal");
}

std::string literal(std::string_view type, const mlvm_k_value* value)
{
    if (type == "bool" && value && value->kind == MLVM_K_BOOL)
        return value->as.boolean ? "true" : "false";
    if (type == "f64" && value) {
        // JSON represents a magnitude without a decimal point as an integer.
        // Accept it here only when conversion is guaranteed exact.
        constexpr long long exact_limit = 1LL << 53;
        if (value->kind == MLVM_K_INTEGER && value->as.integer >= -exact_limit &&
            value->as.integer <= exact_limit)
            return std::to_string(value->as.integer);
        if (value->kind == MLVM_K_NUMBER)
            return number_literal(value->as.number);
    }
    throw std::invalid_argument("const requires a finite f64 or bool value matching its type");
}

std::string literal(std::string_view type, std::string_view token)
{
    if (type == "bool" && (token == "true" || token == "false"))
        return std::string(token);
    if (type == "f64" && !token.empty()) {
        double value;
        const auto* end = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), end, value);
        if (parsed.ec == std::errc{} && parsed.ptr == end)
            return number_literal(value);
    }
    throw std::invalid_argument("const requires a finite f64 or bool literal matching its type");
}

struct Binding {
    std::string name;
    std::string_view type;
};

struct Operator {
    std::string_view op, symbol, operand_type, result_type;
    std::size_t arity;
};

constexpr std::string_view arith_prefix = "arith.";
constexpr Operator operators[] = {
    {"fadd", "+", "f64", "f64", 2},
    {"fsub", "-", "f64", "f64", 2},
    {"fmul", "*", "f64", "f64", 2},
    {"fdiv", "/", "f64", "f64", 2},
    {"eq", "==", "", "bool", 2},
    {"ne", "!=", "", "bool", 2},
    {"lt", "<", "f64", "bool", 2},
    {"le", "<=", "f64", "bool", 2},
    {"gt", ">", "f64", "bool", 2},
    {"ge", ">=", "f64", "bool", 2},
    {"and", "and", "bool", "bool", 2},
    {"or", "or", "bool", "bool", 2},
    {"not", "not", "bool", "bool", 1},
};

const Operator& find_operator(std::string_view name)
{
    const auto found = std::ranges::find(operators, name, &Operator::op);
    if (found == std::end(operators))
        throw std::invalid_argument("unsupported operation");
    return *found;
}

std::string_view registered_operand_type(const Operator& op)
{
    // The generic registry uses fixed signatures. Numeric equality occupies
    // these names; the ILKERN adapter also supports equality of Booleans.
    return op.operand_type.empty() ? "f64" : op.operand_type;
}

class ScalarEmitter {
public:
    void bind(std::string_view name, std::string_view type, const std::string& expression)
    {
        if (name.empty() || bindings.contains(name))
            throw std::invalid_argument("expected a unique, nonempty SSA result");
        const auto local = "_mlvm" + std::to_string(bindings.size());
        source += "val " + local + " <- " + expression + ";\n";
        bindings.emplace(name, Binding{local, type});
    }

    const Binding& resolve(std::string_view name) const
    {
        const auto known = bindings.find(name);
        if (known == bindings.end())
            throw std::invalid_argument("expected a defined SSA operand: " + std::string(name));
        return known->second;
    }

    std::string expression(const Operator& op, std::string_view type,
                           const auto& operands,
                           std::string_view operand_type) const
    {
        if (type != op.result_type)
            throw std::invalid_argument("incorrect or missing result type");
        if (operands.size() != op.arity)
            throw std::invalid_argument("incorrect operand count");
        const auto& left = resolve(operands[0]);
        if (!operand_type.empty() && left.type != operand_type)
            throw std::invalid_argument("operand type mismatch");
        if (op.arity == 1)
            return std::string(op.symbol) + " " + left.name;
        const auto& right = resolve(operands[1]);
        if (left.type != right.type)
            throw std::invalid_argument("operand type mismatch");
        return left.name + " " + std::string(op.symbol) + " " + right.name;
    }

    std::string finish(std::string_view name) const
    {
        return source + "return " + resolve(name).name + ";\n";
    }

private:
    std::unordered_map<std::string_view, Binding> bindings;
    std::string source;
};

} // namespace

std::string lower_typed_scalar_to_mull(const mlvm_k_value* module)
{
    if (!empty_array(mlvm_k_get(module, "globals")) ||
        !empty_array(mlvm_k_get(module, "declarations")))
        throw std::invalid_argument("MuLL scalar IR does not support globals or declarations");
    const auto* function = only_item(mlvm_k_get(module, "functions"),
                                     "MuLL scalar IR requires one function");
    if (!empty_array(mlvm_k_get(function, "params")))
        throw std::invalid_argument("MuLL scalar IR entry cannot have parameters");
    const auto* block = only_item(mlvm_k_get(function, "blocks"),
                                  "MuLL scalar IR requires one block");
    if (!empty_array(mlvm_k_get(block, "successors")))
        throw std::invalid_argument("MuLL scalar IR does not support block successors");
    if (const auto* entry = mlvm_k_get(function, "entry");
        entry && (text(entry).empty() || text(entry) != text(mlvm_k_get(block, "name"))))
        throw std::invalid_argument("MuLL scalar IR entry must name its only block");
    const auto* instructions = mlvm_k_get(block, "instructions");
    if (!instructions || instructions->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("MuLL scalar IR block instructions must be an array");

    ScalarEmitter emitter;
    for (std::size_t index = 0; index < instructions->as.array.len; ++index) {
        const auto* instruction = instructions->as.array.items[index];
        const auto op = text(mlvm_k_get(instruction, "op"));
        try {
            const auto name = text(mlvm_k_get(instruction, "result"));
            const auto type = text(mlvm_k_get(instruction, "type"));
            const auto* args = mlvm_k_get(instruction, "operands");
            std::string expression;
            if (op == "const") {
                if (!empty_array(args))
                    throw std::invalid_argument("const takes no SSA operands");
                expression = literal(type, mlvm_k_get(instruction, "value"));
            } else {
                const auto& signature = find_operator(op);
                if (!args || args->kind != MLVM_K_ARRAY || args->as.array.len != signature.arity)
                    throw std::invalid_argument("incorrect operand count");
                std::array<std::string_view, 2> operands;
                for (std::size_t i = 0; i < signature.arity; ++i)
                    operands[i] = text(args->as.array.items[i]);
                expression = emitter.expression(signature, type,
                    std::span(operands).first(signature.arity), signature.operand_type);
            }
            emitter.bind(name, type, expression);
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument("MuLL scalar IR instruction " + std::to_string(index + 1) +
                                        " (" + std::string(op) + "): " + error.what());
        }
    }
    const auto* ret = mlvm_k_get(block, "terminator");
    if (text(mlvm_k_get(ret, "op")) != "ret" ||
        !empty_array(mlvm_k_get(ret, "operands")))
        throw std::invalid_argument("MuLL scalar IR requires a ret terminator with one SSA value");
    return emitter.finish(text(mlvm_k_get(ret, "value")));
}

void register_scalar_dialects(dialect::Registry& registry)
{
    if (registry.find_dialect("arith") || registry.find_dialect("func"))
        throw std::invalid_argument("MuLL scalar dialects require unregistered arith and func namespaces");
    dialect::DialectSchema arith{"arith", {
        {"arith.constant", {}, {"f64"}, 0, 0, {"pure"}},
        {"arith.constant_bool", {}, {"bool"}, 0, 0, {"pure"}},
    }};
    for (const auto& op : operators) {
        const char* effect = op.result_type == "f64" ? "may_trap" : "pure";
        arith.operations.push_back({std::string(arith_prefix) + std::string(op.op),
            std::vector<std::string>(op.arity, std::string(registered_operand_type(op))),
            {std::string(op.result_type)}, 0, 0, {effect}});
    }
    registry.add(arith);
    registry.add({"func", {
        {"func.return", {"f64"}, {}, 0, 0, {"control"}},
        {"func.return_bool", {"bool"}, {}, 0, 0, {"control"}},
    }});
}

std::string lower_typed_scalar_to_mull(const syntax::Module& module)
{
    ScalarEmitter emitter;
    for (const auto& op : module.operations) {
        try {
            if (op.operands.size() != op.operand_types.size())
                throw std::invalid_argument("incorrect operand signature");
            for (std::size_t i = 0; i < op.operands.size(); ++i) {
                if (emitter.resolve(op.operands[i]).type != op.operand_types[i])
                    throw std::invalid_argument("operand type mismatch");
            }

            if (op.name == "func.return" || op.name == "func.return_bool") {
                if (&op != &module.operations.back())
                    throw std::invalid_argument("scalar return must be the final operation");
                const std::string_view type = op.name == "func.return" ? "f64" : "bool";
                if (!op.results.empty() || !op.result_types.empty() || !op.literals.empty() ||
                    op.operands.size() != 1 || op.operand_types.front() != type)
                    throw std::invalid_argument("incorrect scalar return signature");
                return emitter.finish(op.operands.front());
            }

            if (!std::string_view(op.name).starts_with(arith_prefix))
                throw std::invalid_argument("unsupported operation");
            if (op.results.size() != 1 || op.result_types.size() != 1)
                throw std::invalid_argument("expected one typed SSA result");
            const auto& type = op.result_types.front();
            if (op.name == "arith.constant" || op.name == "arith.constant_bool") {
                const std::string_view expected = op.name == "arith.constant" ? "f64" : "bool";
                if (type != expected || !op.operands.empty() || op.literals.size() != 1)
                    throw std::invalid_argument("scalar constant requires exactly one literal and no operands");
                emitter.bind(op.results.front(), type, literal(type, std::string_view(op.literals.front())));
            } else {
                if (!op.literals.empty())
                    throw std::invalid_argument("scalar arithmetic does not take literals");
                const auto& signature = find_operator(std::string_view(op.name).substr(arith_prefix.size()));
                emitter.bind(op.results.front(), type, emitter.expression(signature, type,
                    op.operands, registered_operand_type(signature)));
            }
        } catch (const std::invalid_argument& error) {
            throw syntax::ParseError(op.offset, op.name + ": " + error.what());
        }
    }
    const auto offset = module.operations.empty() ? 0 : module.operations.back().offset;
    throw syntax::ParseError(offset, "MuLL scalar IR requires a final func.return or func.return_bool");
}

} // namespace mlvm::backend::mull
