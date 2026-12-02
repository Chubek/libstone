#include "ssa_bitvectors.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo::detail {
namespace {

constexpr std::size_t max_blocks = 16;
constexpr std::size_t max_parameters = 16;
constexpr std::size_t max_instructions = 64;

unsigned bit_width(std::string_view type) {
    if (type == "i1") return 1;
    if (type == "i8") return 8;
    if (type == "i16") return 16;
    if (type == "i32") return 32;
    if (type == "i64") return 64;
    throw std::invalid_argument("SSA comparison requires a supported integer type");
}

std::string literal(std::int64_t value, unsigned width) {
    // Conversion to unsigned is modulo 2^64 even for INT64_MIN. Emit only
    // the low `width` bits; no signed arithmetic or width-sized shift.
    const auto bits = static_cast<std::uint64_t>(value);
    std::string text = "#b";
    for (unsigned i = width; i > 0; --i)
        text += ((bits >> (i - 1)) & 1) ? '1' : '0';
    return text;
}

struct BvValue {
    std::string expression;
    unsigned width;
};

using Bindings = std::map<std::string_view, BvValue>;

BvValue lower_operand(const SsaOperand &operand, const Bindings &values) {
    if (const auto *id = std::get_if<std::string>(&operand.value))
        return values.at(*id); // Firestone already checked definition and dominance.
    const unsigned width = bit_width(operand.type);
    return {literal(std::get<std::int64_t>(operand.value), width), width};
}

std::string lower_expression(const SsaInstruction &inst, const Bindings &values) {
    if (inst.op == "const" || inst.op == "copy")
        return lower_operand(inst.args[0], values).expression;

    std::string_view op;
    if (inst.op == "add") op = "bvadd";
    else if (inst.op == "sub") op = "bvsub";
    else if (inst.op == "mul") op = "bvmul";
    else if (inst.op == "eq") op = "=";
    else throw std::invalid_argument("SSA comparison does not support this operation");

    const auto lhs = lower_operand(inst.args[0], values);
    const auto rhs = lower_operand(inst.args[1], values);
    const auto expression = "(" + std::string(op) + " " + lhs.expression + " " + rhs.expression + ")";
    // Arithmetic is modular at the operands' width; equality must convert
    // the SMT Boolean back to the SSA i1 bit-vector type.
    if (inst.op == "eq") return "(ite " + expression + " #b1 #b0)";
    return expression;
}

std::vector<const SsaBlock *> topological_order(const SsaProgram &program) {
    std::map<std::string_view, const SsaBlock *> blocks;
    for (const auto &block : program.blocks)
        blocks.emplace(block.id, &block);

    std::vector<const SsaBlock *> order;
    std::map<std::string_view, bool> finished;
    auto visit = [&](auto &&self, const SsaBlock &block) -> void {
        auto [seen, inserted] = finished.emplace(block.id, false);
        if (!inserted) {
            if (!seen->second)
                throw std::invalid_argument("SSA comparison does not support cycles");
            return;
        }
        for (const auto &target : block.instructions.back().targets)
            self(self, *blocks.at(target));
        seen->second = true;
        order.push_back(&block);
    };
    visit(visit, *blocks.at(program.entry));
    if (order.size() != blocks.size())
        throw std::invalid_argument("SSA comparison requires all blocks to be reachable from entry");
    std::reverse(order.begin(), order.end());
    return order;
}

// Nested lets preserve sharing in both value and control-flow expressions.
// Nullary define-fun would cause the backend to inline a fresh copy at each use.
struct ScopedLets {
    const char *prefix;
    std::string body;
    std::size_t count = 0;

    std::string bind(const std::string &expression) {
        auto symbol = prefix + std::to_string(count++);
        body += "(let ((" + symbol + " " + expression + "))\n";
        return symbol;
    }

    std::string finish(const std::string &expression) {
        body += expression;
        body.append(count, ')');
        return std::move(body);
    }
};

using EdgePredicates = std::map<std::string_view, std::string>;

std::string block_reach(const EdgePredicates &edges, ScopedLets &lets) {
    if (edges.empty()) return "true"; // Entry is the only predecessor-free block.
    if (edges.size() == 1) return edges.begin()->second;
    std::string expression = "(or";
    for (const auto &[predecessor, predicate] : edges)
        expression += " " + predicate;
    return lets.bind(expression + ")");
}

// Exactly one predicate is true when the selection is observable. The last
// value doubles as the default (irrelevant in a block that isn't reached).
std::string select_value(const std::vector<std::pair<std::string, std::string>> &choices) {
    std::string expression;
    for (std::size_t i = 0; i + 1 < choices.size(); ++i)
        expression += "(ite " + choices[i].first + " " + choices[i].second + " ";
    expression += choices.back().second;
    expression.append(choices.size() - 1, ')');
    return expression;
}

} // namespace

SsaBvFunction lower_ssa_bitvectors(const SsaProgram &program, bool candidate) {
    // The caller has already checked terminators, branch targets, phi coverage,
    // types and SSA dominance. Here we only check the comparison subset.
    if (program.blocks.size() > max_blocks)
        throw std::invalid_argument("SSA comparison allows at most 16 blocks per program");
    std::size_t instruction_count = 0;
    for (const auto &block : program.blocks) {
        instruction_count += block.instructions.size();
        if (instruction_count > max_instructions)
            throw std::invalid_argument("SSA comparison allows at most 64 instructions per program");
    }
    if (program.parameters.size() > max_parameters)
        throw std::invalid_argument("SSA comparison allows at most 16 parameters per program");
    const auto blocks = topological_order(program);

    SsaBvFunction function{};
    Bindings values;
    // User IDs are lookup keys only. Positional parameters are shared while
    // temporaries use disjoint namespaces when combining the two definitions.
    for (const auto &parameter : program.parameters) {
        const unsigned width = bit_width(parameter.type);
        values.emplace(parameter.id, BvValue{"arg" + std::to_string(function.parameter_widths.size()), width});
        function.parameter_widths.push_back(width);
    }

    ScopedLets lets{candidate ? "cand" : "src", {}};
    // Indexed by destination then predecessor. A predecessor may be reached
    // without taking its edge into a particular destination.
    std::map<std::string_view, EdgePredicates> incoming_edges;
    std::vector<std::pair<std::string, std::string>> returns;
    for (const auto *block : blocks) {
        const auto &edges = incoming_edges[block->id];
        const auto reached = block_reach(edges, lets);
        const auto &instructions = block->instructions;
        for (std::size_t i = 0; i + 1 < instructions.size(); ++i) {
            const auto &inst = instructions[i];
            std::string expression;
            if (inst.op == "phi") {
                std::vector<std::pair<std::string, std::string>> choices;
                for (const auto &input : inst.incoming)
                    choices.emplace_back(edges.at(input.block), lower_operand(input.value, values).expression);
                expression = select_value(choices);
            } else {
                // These operations are pure and total even off the executed path.
                expression = lower_expression(inst, values);
            }
            values.emplace(*inst.result, BvValue{lets.bind(expression), bit_width(*inst.type)});
        }

        const auto &terminator = instructions.back();
        if (terminator.op == "jump") {
            incoming_edges[terminator.targets[0]].emplace(block->id, reached);
        } else if (terminator.op == "branch") {
            const auto test = lets.bind("(= " + lower_operand(terminator.args[0], values).expression + " #b1)");
            auto yes = lets.bind("(and " + reached + " " + test + ")");
            auto no = lets.bind("(and " + reached + " (not " + test + "))");
            incoming_edges[terminator.targets[0]].emplace(block->id, std::move(yes));
            incoming_edges[terminator.targets[1]].emplace(block->id, std::move(no));
        } else {
            if (terminator.op != "ret" || terminator.args.size() != 1)
                throw std::invalid_argument("SSA comparison requires a return of exactly one value");
            const auto result = lower_operand(terminator.args[0], values);
            if (!returns.empty() && function.result_width != result.width)
                throw std::invalid_argument("SSA comparison requires all returns to have the same width");
            function.result_width = result.width;
            returns.emplace_back(reached, result.expression);
        }
    }

    // Every execution in this finite DAG ends at exactly one return site.
    function.result = lets.finish(select_value(returns));
    return function;
}

} // namespace dynamo::detail
