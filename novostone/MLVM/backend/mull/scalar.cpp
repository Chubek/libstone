#include "pipeline.hpp"
#include "../../dialect/registry.hpp"
#include "../../ir/scalar.hpp"
#include "../../syntax/module.hpp"

#include <charconv>

namespace mlvm::backend::mull {
namespace {

namespace scalar = ir::scalar;
using scalar::Type;

constexpr std::string_view arith_prefix = "arith.";
constexpr struct { std::string_view op, symbol; } operations[] = {
    {"fadd", "+"}, {"fsub", "-"}, {"fmul", "*"}, {"fdiv", "/"},
    {"eq", "=="}, {"ne", "!="}, {"lt", "<"}, {"le", "<="}, {"gt", ">"}, {"ge", ">="},
    {"and", "and"}, {"or", "or"}, {"not", "not"},
};

Type registered_operand_type(const scalar::Operator& op)
{
    // The Tria registry uses fixed signatures for equality. Typed module
    // records may also compare Boolean operands.
    return op.operands == Type::none ? Type::f64 : op.operands;
}

scalar::Literal parse_literal(Type type, std::string_view token)
{
    if (type == Type::boolean && (token == "true" || token == "false"))
        return token == "true";
    if (type == Type::f64 && !token.empty()) {
        double value;
        const auto *end = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), end, value);
        if (parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value))
            return value;
    }
    throw std::invalid_argument("const requires a finite f64 or bool literal matching its type");
}

std::string value_name(std::uint32_t id)
{
    return "_mlvm" + std::to_string(id - 1);
}

std::string literal_text(const scalar::Literal& literal)
{
    if (const auto *flag = std::get_if<bool>(&literal))
        return *flag ? "true" : "false";
    char buffer[64];
    const auto parsed = std::to_chars(buffer, buffer + sizeof(buffer), std::get<double>(literal));
    if (parsed.ec != std::errc{})
        throw std::invalid_argument("cannot print f64 literal");
    return std::string(buffer, parsed.ptr);
}

} // namespace

std::string lower_typed_scalar_to_mull(const scalar::Block& block)
{
    std::string source;
    for (const auto& instruction : block.code()) {
        const auto& operands = instruction.operands;
        if (instruction.opcode == "ret")
            return source + "return " + value_name(operands[0]) + ";\n";
        if (instruction.type == Type::i64 ||
            std::ranges::any_of(operands, [&](auto id) { return block.operand_type(id) == Type::i64; }))
            throw std::invalid_argument("MuLL scalar IR supports f64 and bool; i64 is unsupported");
        source += "val " + value_name(instruction.id) + " <- ";
        if (instruction.opcode == "const") {
            source += literal_text(instruction.literal);
        } else {
            const auto operation = std::ranges::find_if(operations, [&](const auto& op) {
                return op.op == instruction.opcode;
            });
            if (operation == std::end(operations))
                throw std::invalid_argument("MuLL scalar IR does not support " + instruction.opcode);
            if (operands.size() == 1) {
                source += operation->symbol;
                source += ' ';
                source += value_name(operands[0]);
            } else {
                source += value_name(operands[0]);
                source += ' ';
                source += operation->symbol;
                source += ' ';
                source += value_name(operands[1]);
            }
        }
        source += ";\n";
    }
    throw std::logic_error("verified scalar block has no return");
}

std::string lower_typed_scalar_to_mull(const mlvm_k_value *module)
{
    return lower_typed_scalar_to_mull(scalar::from_module(module));
}

void register_scalar_dialects(dialect::Registry& registry)
{
    if (registry.find_dialect("arith") || registry.find_dialect("func"))
        throw std::invalid_argument("MuLL scalar dialects require unregistered arith and func namespaces");
    dialect::DialectSchema arith{"arith", {
        {"arith.constant", {}, {"f64"}, 0, 0, {"pure"}},
        {"arith.constant_bool", {}, {"bool"}, 0, 0, {"pure"}},
    }};
    for (const auto& operation : operations) {
        const auto& op = *std::ranges::find(scalar::operators, operation.op, &scalar::Operator::name);
        const char* effect = op.result == Type::f64 ? "may_trap" : "pure";
        arith.operations.push_back({std::string(arith_prefix) + std::string(op.name),
            std::vector<std::string>(op.arity, std::string(scalar::spelling(registered_operand_type(op)))),
            {std::string(scalar::spelling(op.result))}, 0, 0, {effect}});
    }
    registry.add(arith);
    registry.add({"func", {
        {"func.return", {"f64"}, {}, 0, 0, {"control"}},
        {"func.return_bool", {"bool"}, {}, 0, 0, {"control"}},
    }});
}

std::string lower_typed_scalar_to_mull(const syntax::Module& module)
{
    if (module.operations.size() >= std::numeric_limits<std::uint32_t>::max())
        throw syntax::ParseError(0, "scalar IR has too many operations");
    scalar::Block block;
    std::map<std::string_view, std::uint32_t> names;
    std::uint32_t id = 0;
    for (const auto& op : module.operations) {
        try {
            scalar::Instruction instruction{++id, {}, Type::none, {}, {}, {}};
            if (op.operands.size() != op.operand_types.size())
                throw std::invalid_argument("incorrect operand signature");
            for (std::size_t i = 0; i < op.operands.size(); ++i) {
                const auto known = names.find(op.operands[i]);
                if (known == names.end())
                    throw std::invalid_argument("expected a defined SSA operand: " + op.operands[i]);
                if (block.operand_type(known->second) != scalar::type(op.operand_types[i]))
                    throw std::invalid_argument("operand type mismatch");
                instruction.operands.push_back(known->second);
            }
            if (op.name == "func.return" || op.name == "func.return_bool") {
                if (&op != &module.operations.back())
                    throw std::invalid_argument("scalar return must be the final operation");
                const std::string_view type = op.name == "func.return" ? "f64" : "bool";
                if (!op.results.empty() || !op.result_types.empty() || !op.literals.empty() ||
                    op.operands.size() != 1 || op.operand_types.front() != type)
                    throw std::invalid_argument("incorrect scalar return signature");
                instruction.opcode = "ret";
                block.append(std::move(instruction));
                return lower_typed_scalar_to_mull(block);
            }

            if (!std::string_view(op.name).starts_with(arith_prefix))
                throw std::invalid_argument("unsupported operation");
            if (op.results.size() != 1 || op.result_types.size() != 1 ||
                op.results.front().empty() || names.contains(op.results.front()))
                throw std::invalid_argument("expected a unique typed SSA result");
            instruction.type = scalar::type(op.result_types.front());
            if (op.name == "arith.constant" || op.name == "arith.constant_bool") {
                const auto expected = op.name == "arith.constant" ? Type::f64 : Type::boolean;
                if (instruction.type != expected || !op.operands.empty() || op.literals.size() != 1)
                    throw std::invalid_argument("scalar constant requires exactly one literal and no operands");
                instruction.opcode = "const";
                instruction.literal = parse_literal(instruction.type, op.literals.front());
            } else {
                if (!op.literals.empty())
                    throw std::invalid_argument("scalar arithmetic does not take literals");
                instruction.opcode = std::string_view(op.name).substr(arith_prefix.size());
                const auto backend = std::ranges::find_if(operations, [&](const auto& entry) {
                    return entry.op == instruction.opcode;
                });
                if (backend == std::end(operations))
                    throw std::invalid_argument("unsupported operation");
                const auto& signature =
                    *std::ranges::find(scalar::operators, instruction.opcode, &scalar::Operator::name);
                for (auto operand : instruction.operands)
                    if (block.operand_type(operand) != registered_operand_type(signature))
                        throw std::invalid_argument("operand type mismatch");
            }
            block.append(std::move(instruction));
            names.emplace(op.results.front(), id);
        } catch (const std::invalid_argument& error) {
            throw syntax::ParseError(op.offset, op.name + ": " + error.what());
        }
    }
    const auto offset = module.operations.empty() ? 0 : module.operations.back().offset;
    throw syntax::ParseError(offset, "MuLL scalar IR requires a final func.return or func.return_bool");
}

} // namespace mlvm::backend::mull
