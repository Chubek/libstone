#include "P8IR.hpp"

#include "../../../wetstone/semantic-ir/IntegerSemantics.hpp"

#include <array>
#include <future>
#include <utility>

namespace p8ir {
namespace {

namespace sem = wetstone::semantic;
using S = wetstone::ir::Opcode;
using P = p8code::Opcode;
using p8code::Id;

// Independent blocks share read-only descriptors. Keep small jobs on the
// caller and bound larger passes to one additional worker.
template <class Process>
void for_blocks(std::size_t count, Process process) {
    auto visit = [&](std::size_t first, std::size_t last) {
        for (auto index = first; index < last; ++index) process(index);
    };
    if (count < 4) {
        visit(0, count);
        return;
    }
    const auto middle = count / 2;
    auto worker = std::async(std::launch::async, visit, 0, middle);
    visit(middle, count);
    worker.get();
}

#include "word-kernel.inc"

struct ScalarContract {
    ScalarOp operation;
    P target;
    S semantic;
    bool has_overflow_operand;
    std::size_t arity;
    std::optional<unsigned> word_kernel;
};

// Kernel selectors match the QSynth program in word-kernel.scm.
constexpr std::array contracts{
    ScalarContract{ScalarOp::add, P::ADD, S::Add, true, 2, 0},
    ScalarContract{ScalarOp::sub, P::SUB, S::Sub, true, 2, 1},
    ScalarContract{ScalarOp::mul, P::MUL, S::Mul, true, 2, 2},
    ScalarContract{ScalarOp::div, P::DIV, S::Div, true, 2, std::nullopt},
    ScalarContract{ScalarOp::rem, P::REM, S::Mod, false, 2, std::nullopt},
    ScalarContract{ScalarOp::neg, P::NEG, S::Neg, true, 1, std::nullopt},
    ScalarContract{ScalarOp::bit_and, P::BAND, S::BitAnd, false, 2, 3},
    ScalarContract{ScalarOp::bit_or, P::BOR, S::BitOr, false, 2, 4},
    ScalarContract{ScalarOp::bit_xor, P::BXOR, S::BitXor, false, 2, 5},
};

const ScalarContract& contract(ScalarOp operation) {
    return contracts.at(static_cast<std::size_t>(operation));
}

bool valid_id(std::int64_t operand) {
    return operand >= 0 && operand < p8code::none;
}

struct Fact {
    Instruction instruction;
    std::size_t first, last;
};

std::optional<sem::BitValue> literal_value(const Instruction& instruction, Id type,
                                          const p8code::Module& descriptors) {
    const auto& t = descriptors.types[type];
    const bool sign = t.kind == p8code::Kind::sint;
    if (const auto* literal = std::get_if<Literal>(&instruction.value)) {
        if (literal->type == type && p8code::fits(t, literal->immediate))
            return sem::BitValue::raw(static_cast<p8code::Word>(literal->immediate), t.arg, sign);
    }
    if (const auto* ref = std::get_if<ConstantRef>(&instruction.value)) {
        if (ref->type != type || ref->index >= descriptors.constants.size()) return std::nullopt;
        const auto& constant = descriptors.constants[ref->index];
        if (constant.type == type && constant.bits <= p8code::mask(t.arg))
            return sem::BitValue::raw(constant.bits, t.arg, sign);
    }
    return std::nullopt;
}

// Analyze only a closed suffix of literals. This proves their operand
// types and preserves stack entries, effectful operations and fault order
// outside the expression.
std::optional<std::int64_t> analyze_scalar(const Scalar& scalar, const std::vector<Fact>& stack,
                                           const p8code::Module& descriptors) {
    const auto& op = contract(scalar.operation);
    if (stack.size() < op.arity || scalar.type >= descriptors.types.size())
        return std::nullopt;
    const auto& t = descriptors.types[scalar.type];
    if (!p8code::integer(t) || (t.arg != 8 && t.arg != 16 && t.arg != 32 && t.arg != 64))
        return std::nullopt;

    std::vector<sem::BitValue> operands;
    operands.reserve(op.arity);
    for (auto i = stack.size() - op.arity; i < stack.size(); ++i) {
        auto value = literal_value(stack[i].instruction, scalar.type, descriptors);
        if (!value) return std::nullopt;
        operands.push_back(*value);
    }

    // P8 division and remainder trap on MIN / -1 even in wrapping mode.
    // Wetstone also gates all potentially overflowing checked/saturating ops;
    // if saturation would be needed, leave that operation to the target.
    const bool wraps = scalar.overflow == Overflow::wrapping &&
                       scalar.operation != ScalarOp::div && scalar.operation != ScalarOp::rem;
    const auto result = sem::evaluate_integer(op.semantic, operands,
        wraps ? sem::Overflow::Wrap : sem::Overflow::Trap);
    if (result.status != sem::IntegerStatus::Value) return std::nullopt;

    auto value = *result.value;
    if (value.width == 16 && op.word_kernel) {
        // QSynth independently supplies the modular word result. Wetstone's
        // typed interpretation must agree before it can replace the expression.
        const auto word = evaluate_qsynth_word(*op.word_kernel, operands[0].bits, operands[1].bits);
        if (word != value.bits) return std::nullopt;
        value = sem::BitValue::raw(word, value.width, value.is_signed);
    }
    return value.as_int64();
}

p8code::Instruction select(const Instruction& instruction) {
    if (const auto* literal = std::get_if<Literal>(&instruction.value))
        return {P::LDI, {literal->type, literal->immediate}};
    if (const auto* ref = std::get_if<ConstantRef>(&instruction.value))
        return {P::LDC, {ref->type, ref->index}};
    if (const auto* scalar = std::get_if<Scalar>(&instruction.value)) {
        const auto& op = contract(scalar->operation);
        p8code::Instruction target{op.target, {scalar->type}};
        if (op.has_overflow_operand) target.args.push_back(static_cast<unsigned>(scalar->overflow));
        return target;
    }
    return std::get<p8code::Instruction>(instruction.value);
}

p8code::Module materialize(p8code::Module descriptors, const std::map<BlockId, Block>& blocks,
                           InstructionLocations& locations) {
    InstructionLocations selected_locations;
    for (const auto& [id, block] : blocks) {
        const auto [function, index] = id;
        auto& code = descriptors.functions[function].blocks[index].code;
        code.reserve(block.size());
        for (const auto& instruction : block) {
            selected_locations.emplace(std::tuple{function, index, static_cast<Id>(code.size())},
                                       instruction.source);
            code.push_back(select(instruction));
        }
    }
    locations = std::move(selected_locations);
    return descriptors;
}

} // namespace

void Builder::append(Id function, Id block, P opcode, std::vector<std::int64_t> operands,
                     SourceSpan source) {
    auto& code = blocks_[{function, block}];
    // Preserve malformed or unsupported operations verbatim for the original
    // P8 verifier; no rewrite may turn them into valid IR.
    if (!operands.empty() && valid_id(operands.front())) {
        const auto type = static_cast<Id>(operands.front());
        if (opcode == P::LDI && operands.size() == 2) {
            code.push_back({Literal{type, operands[1]}, source});
            return;
        }
        if (opcode == P::LDC && operands.size() == 2 && valid_id(operands[1])) {
            code.push_back({ConstantRef{type, static_cast<Id>(operands[1])}, source});
            return;
        }
        for (const auto& op : contracts) {
            if (opcode != op.target) continue;
            const auto overflow = op.has_overflow_operand;
            if (operands.size() == (overflow ? 2u : 1u) &&
                (!overflow || (operands[1] >= 0 && operands[1] <= 2))) {
                const auto mode = overflow ? static_cast<Overflow>(operands[1]) : Overflow::checked;
                code.push_back({Scalar{op.operation, type, mode}, source});
                return;
            }
            break;
        }
    }
    code.push_back({p8code::Instruction{opcode, std::move(operands)}, source});
}

Module::Module(p8code::Module descriptors, std::map<BlockId, Block> blocks)
    : descriptors_(std::move(descriptors)), blocks_(std::move(blocks)) {}

Module Builder::finish(p8code::Module descriptors) && {
    for (const auto& function : descriptors.functions)
        for (const auto& block : function.blocks)
            p8code::require(block.code.empty(), "P8IR expects descriptor blocks without object instructions");
    for (const auto& entry : blocks_) {
        const auto [function, index] = entry.first;
        p8code::require(function < descriptors.functions.size() &&
                       index < descriptors.functions[function].blocks.size(),
                       "P8IR references a missing block");
    }
    return {std::move(descriptors), std::move(blocks_)};
}

p8code::Module Module::preview(InstructionLocations& locations) const {
    return materialize(descriptors_, blocks_, locations);
}

void Module::analyze() {
    if (rewrites_) return;
    using Iterator = decltype(blocks_)::const_iterator;
    const std::vector<Iterator> blocks = [&] {
        std::vector<Iterator> result;
        result.reserve(blocks_.size());
        for (auto it = blocks_.cbegin(); it != blocks_.cend(); ++it) result.push_back(it);
        return result;
    }();
    std::vector<std::vector<Replacement>> findings(blocks.size());
    for_blocks(blocks.size(), [&](std::size_t index) {
        const auto& block = blocks[index]->second;
        auto& replacements = findings[index];
        std::vector<Fact> stack;
        auto flush = [&] {
            for (const auto& fact : stack)
                if (fact.first != fact.last)
                    replacements.push_back({fact.first, fact.last,
                                            std::get<Literal>(fact.instruction.value)});
            stack.clear();
        };
        for (std::size_t i = 0; i < block.size(); ++i) {
            const auto& instruction = block[i];
            if (std::holds_alternative<Literal>(instruction.value) ||
                std::holds_alternative<ConstantRef>(instruction.value)) {
                stack.push_back({instruction, i, i});
                continue;
            }
            if (const auto* scalar = std::get_if<Scalar>(&instruction.value)) {
                if (auto folded = analyze_scalar(*scalar, stack, descriptors_)) {
                    const auto remaining = stack.size() - contract(scalar->operation).arity;
                    const auto first = stack[remaining].first;
                    stack.resize(remaining);
                    stack.push_back({{Literal{scalar->type, *folded}, instruction.source}, first, i});
                    continue;
                }
            }
            flush();
        }
        flush();
    });
    std::map<BlockId, std::vector<Replacement>> rewrites;
    for (std::size_t i = 0; i < blocks.size(); ++i)
        if (!findings[i].empty()) rewrites.emplace(blocks[i]->first, std::move(findings[i]));
    rewrites_ = std::move(rewrites);
}

p8code::Module Module::emit(InstructionLocations& locations, Rewrite rewrite) && {
    if (rewrite == Rewrite::scalar_constants) {
        analyze();
        std::vector<std::pair<Block*, const std::vector<Replacement>*>> jobs;
        jobs.reserve(rewrites_->size());
        for (const auto& [id, replacements] : *rewrites_)
            jobs.emplace_back(&blocks_.at(id), &replacements);
        for_blocks(jobs.size(), [&](std::size_t index) {
            const auto [code, replacements] = jobs[index];
            auto& block = *code;
            std::size_t input = 0, output = 0;
            auto copy_until = [&](std::size_t end) {
                for (; input < end; ++input, ++output)
                    if (input != output) block[output] = std::move(block[input]);
            };
            for (const auto& replacement : *replacements) {
                copy_until(replacement.first);
                block[output++] = {replacement.literal, block[replacement.last].source};
                input = replacement.last + 1;
            }
            copy_until(block.size());
            block.resize(output);
        });
    }
    return materialize(std::move(descriptors_), blocks_, locations);
}

} // namespace p8ir
