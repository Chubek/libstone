#ifndef DYNAMO_PROGRAM_LIFTING_HPP
#define DYNAMO_PROGRAM_LIFTING_HPP

// Straight-line slot-stack -> linear lifting within ONE canonical model.
// Input is an in-memory StackProgram, not native bytes or a recovered CFG.
// Push/store are value transport; each Apply stays in order and uses the
// same declared operation. Calls, control effects and divergence are refused.
// Success is a structurally checked translation, not a proof verdict.
// Any differential executions by a caller are bounded evidence only.
#include <dynamo/program_lowering.hpp>

#include <optional>

namespace dynamo::sem::program_lifting {

struct Result {
    std::optional<proglower::Program> program;
    std::string error;
};

inline bool contains_call(const SemExpr &e) {
    if (e.op == Op::Call) return true;
    for (const auto &arg : e.args)
        if (contains_call(arg)) return true;
    return false;
}

// Limits bound analysis, not execution or a proof of equivalence.
inline Result lift_stack_to_linear(const proglower::StackProgram &source,
                                   const SemanticModel &model,
                                   std::size_t max_instructions = 4096,
                                   std::size_t max_slots = 4096) {
    using namespace proglower;
    auto reject = [](std::string message) -> Result {
        return {std::nullopt, std::move(message)};
    };
    if (source.ir != model.name())
        return reject("stack program and model names differ");
    if (source.instructions.size() > max_instructions || source.slot_count > max_slots ||
        source.parameters.size() > max_slots || source.returns.size() > max_slots)
        return reject("lifting resource limit exceeded");
    for (const auto &i : source.instructions) {
        if (i.kind != StackInstrKind::PushSlot && i.kind != StackInstrKind::StoreSlot &&
            i.kind != StackInstrKind::Apply)
            return reject("unsupported stack instruction");
        if (i.kind != StackInstrKind::Apply) continue;
        const auto *op = model.find(i.op);
        if (!op) return reject("undeclared operation: " + i.op);
        if (op->effects.has(Effect::Control) || op->effects.has(Effect::External) ||
            op->effects.has(Effect::MayDiverge) || contains_call(op->semantics))
            return reject("control, external, divergent or call semantics unsupported: " + i.op);
    }
    const auto checked = verify_stack_program(source, model);
    if (!checked.ok) return reject("invalid stack program: " + checked.error_text());

    Program out;
    out.ir = model.name();
    out.representation = "linear";
    std::map<std::size_t, std::string> slots;
    std::vector<std::string> stack;
    for (const auto &p : source.parameters) {
        std::string name = "arg" + std::to_string(p.slot);
        slots.emplace(p.slot, name);
        out.parameters.push_back({name, p.type});
    }
    for (const auto &i : source.instructions) {
        if (i.kind == StackInstrKind::PushSlot) {
            stack.push_back(slots.at(i.slot));
        } else if (i.kind == StackInstrKind::StoreSlot) {
            slots.emplace(i.slot, stack.back());
            stack.pop_back();
        } else {
            const auto &decl = *model.find(i.op);
            std::size_t count = 0;
            for (const auto &arg : i.args) count += arg.from_stack;
            const std::size_t base = stack.size() - count;
            std::size_t cursor = base;
            std::vector<proglower::Operand> operands;
            for (const auto &arg : i.args) {
                if (arg.from_stack) operands.push_back(value_operand(stack[cursor++]));
                else operands.push_back(immediate_operand(arg.bits, arg.type));
            }
            stack.resize(base);
            std::string result;
            Type result_type;
            if (!decl.results.empty()) {
                result = "v" + std::to_string(out.instructions.size());
                result_type = decl.results[0].type;
                stack.push_back(result);
            }
            out.instructions.push_back(app(i.op, std::move(operands), result, result_type));
        }
    }
    for (const auto &r : source.returns) out.returns.push_back(slots.at(r.slot));
    const auto valid = validate_linear(out, model);
    if (!valid.ok) return reject("lifted program failed validation: " + valid.error_text());
    return {std::move(out), {}};
}

} // namespace dynamo::sem::program_lifting
#endif
