#include <dynamo/ssa_evaluate.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace dynamo {
namespace {

using Bindings = std::map<std::string_view, SsaEvaluationValue>;

// Only used for types accepted by verify_ssa_program.
unsigned bit_width(std::string_view type) {
    if (type == "i1") return 1;
    if (type == "i8") return 8;
    if (type == "i16") return 16;
    if (type == "i32") return 32;
    if (type == "i64") return 64;
    throw std::logic_error("unexpected verified SSA type");
}

std::uint64_t mask(unsigned width) {
    return std::numeric_limits<std::uint64_t>::max() >> (64 - width);
}

SsaEvaluationValue read_operand(const SsaOperand &operand, const Bindings &values) {
    if (const auto *name = std::get_if<std::string>(&operand.value))
        return values.at(*name);
    const auto width = bit_width(operand.type);
    return {width, static_cast<std::uint64_t>(std::get<std::int64_t>(operand.value)) & mask(width)};
}

SsaEvaluationValue evaluate_value(const SsaInstruction &inst, const Bindings &values) {
    const auto lhs = read_operand(inst.args[0], values);
    if (inst.op == "const" || inst.op == "copy") return lhs;

    const auto rhs = read_operand(inst.args[1], values);
    if (inst.op == "eq") return {1, lhs.bits == rhs.bits ? 1u : 0u};

    // Unsigned arithmetic is already modulo 2^64. Truncate it for narrower
    // operations; verification ensures both operands have the result width.
    std::uint64_t bits;
    if (inst.op == "add") bits = lhs.bits + rhs.bits;
    else if (inst.op == "sub") bits = lhs.bits - rhs.bits;
    else if (inst.op == "mul") bits = lhs.bits * rhs.bits;
    else throw std::logic_error("unexpected verified SSA value operation");
    return {lhs.width, bits & mask(lhs.width)};
}

SsaEvaluation input_error(std::string code, std::string message) {
    return {SsaEvaluationStatus::invalid_inputs, std::nullopt,
            {{std::move(code), std::move(message), std::nullopt, std::nullopt}}, 0};
}

} // namespace

SsaEvaluation evaluate_ssa_program(const Model &model, const SsaProgram &program,
                                   std::span<const std::uint64_t> inputs, std::size_t step_limit) {
    using enum SsaEvaluationStatus;
    auto diagnostics = verify_ssa_program(model, program);
    if (!diagnostics.empty())
        return {invalid_program, std::nullopt, std::move(diagnostics), 0};

    if (inputs.size() != program.parameters.size())
        return input_error("input-count", "expected " + std::to_string(program.parameters.size()) +
                                             " SSA inputs, got " + std::to_string(inputs.size()));

    Bindings values;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const auto &param = program.parameters[i];
        const auto width = bit_width(param.type);
        if (inputs[i] > mask(width))
            return input_error("input-bits", "SSA input at position " + std::to_string(i) +
                                               " has bits outside " + param.type);
        values.emplace(param.id, SsaEvaluationValue{width, inputs[i]});
    }

    std::map<std::string_view, const SsaBlock *> blocks;
    for (const auto &block : program.blocks)
        blocks.emplace(block.id, &block);
    auto block = blocks.at(program.entry);
    const SsaBlock *predecessor = nullptr;
    std::vector<std::pair<std::string_view, SsaEvaluationValue>> phis;
    const auto allowance = std::min(step_limit, ssa_evaluation_step_cap);
    std::size_t steps = 0;

    // Loop iterations replace the dynamic values of SSA definitions. Keep
    // those old values visible until the entire phi group has read them.
    while (true) {
        phis.clear();
        std::size_t index = 0;
        for (; index < block->instructions.size() && block->instructions[index].op == "phi"; ++index) {
            if (steps == allowance) return {budget_exhausted, std::nullopt, {}, steps};
            ++steps;
            const auto &inst = block->instructions[index];
            // Verification excludes phis from the predecessor-less entry.
            if (!predecessor) throw std::logic_error("unexpected verified SSA entry phi");
            const auto selected = std::ranges::find(inst.incoming, predecessor->id, &SsaIncoming::block);
            if (selected == inst.incoming.end())
                throw std::logic_error("missing incoming operand in verified SSA phi");
            phis.emplace_back(*inst.result, read_operand(selected->value, values));
        }
        for (const auto &[name, value] : phis)
            values.insert_or_assign(name, value);

        predecessor = block;
        for (; index < predecessor->instructions.size(); ++index) {
            if (steps == allowance) return {budget_exhausted, std::nullopt, {}, steps};
            ++steps;
            const auto &inst = predecessor->instructions[index];
            if (inst.op == "ret") {
                if (inst.args.empty()) return {returned, std::nullopt, {}, steps};
                return {returned, read_operand(inst.args[0], values), {}, steps};
            }
            if (inst.op == "jump" || inst.op == "branch") {
                const bool take_false = inst.op == "branch" && read_operand(inst.args[0], values).bits == 0;
                block = blocks.at(inst.targets[take_false ? 1 : 0]);
                break;
            }
            values.insert_or_assign(*inst.result, evaluate_value(inst, values));
        }
        if (index == predecessor->instructions.size())
            throw std::logic_error("missing terminator in verified SSA block");
    }
}

} // namespace dynamo
