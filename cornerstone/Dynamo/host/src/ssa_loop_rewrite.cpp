#include <dynamo/ssa_rewrite.hpp>

#include "ssa_loop_rewrite.hpp"

#include <algorithm>

namespace dynamo {
namespace {

bool same_operand(const SsaOperand &a, const SsaOperand &b) {
    return a.value == b.value && a.type == b.type;
}

bool same_incoming(const SsaIncoming &a, const SsaIncoming &b) {
    return a.block == b.block && same_operand(a.value, b.value);
}

bool same_instruction(const SsaInstruction &a, const SsaInstruction &b) {
    return a.op == b.op && a.result == b.result && a.type == b.type &&
           a.targets == b.targets &&
           std::ranges::equal(a.args, b.args, same_operand) &&
           std::ranges::equal(a.incoming, b.incoming, same_incoming);
}

bool is_literal(const SsaOperand &operand, std::int64_t value, std::string_view type) {
    const auto *number = std::get_if<std::int64_t>(&operand.value);
    return number && *number == value && operand.type == type;
}

// Deliberately independent of the transformation: validate the exact endpoint
// pair rather than rerunning the generator and trusting that it is sound.
// Both endpoints have already passed type, operand and instruction verification.
bool checked_identity(const SsaInstruction &before, const SsaInstruction &after) {
    if (!before.result || !before.type || before.args.size() != 2 ||
        after.result != before.result || after.type != before.type ||
        !before.targets.empty() || !after.targets.empty() ||
        !before.incoming.empty() || !after.incoming.empty() || after.args.size() != 1)
        return false;

    if (after.op == "copy" && same_operand(before.args[0], after.args[0])) {
        return ((before.op == "add" || before.op == "sub") &&
                is_literal(before.args[1], 0, *before.type)) ||
               (before.op == "mul" && is_literal(before.args[1], 1, *before.type));
    }
    if (after.op != "const")
        return false;
    return (before.op == "mul" && is_literal(before.args[1], 0, *before.type) &&
            is_literal(after.args[0], 0, *before.type)) ||
           (before.op == "eq" && *before.type == "i1" &&
            same_operand(before.args[0], before.args[1]) &&
            is_literal(after.args[0], 1, "i1"));
}

} // namespace

std::set<std::string_view> detail::ssa_cyclic_blocks(const firestone::ir::SimpleSSAGraph &graph) {
    const auto &cfg = graph.cfg();
    std::set<std::string_view> names;
    for (const auto &component : cfg.graph().strongly_connected_components()) {
        if (component.size() == 1) {
            const auto successors = cfg.successors(component.front());
            if (std::ranges::find(successors, component.front()) == successors.end())
                continue;
        }
        for (const auto block : component)
            names.insert(cfg.block(block).name);
    }
    return names;
}

std::optional<SsaRewriteCertificate> check_ssa_loop_algebraic(
    const Model &model, const SsaProgram &source, const SsaProgram &candidate) {
    firestone::ir::SimpleSSAGraph graph;
    if (!detail::verify_ssa_with_graph(model, source, graph).empty() ||
        !verify_ssa_program(model, candidate).empty() || !graph.cfg().unreachable_blocks().empty())
        return std::nullopt;
    if (source.ir != candidate.ir || source.entry != candidate.entry ||
        source.parameters.size() != candidate.parameters.size() ||
        source.blocks.size() != candidate.blocks.size())
        return std::nullopt;
    for (std::size_t i = 0; i < source.parameters.size(); ++i)
        if (source.parameters[i].id != candidate.parameters[i].id ||
            source.parameters[i].type != candidate.parameters[i].type)
            return std::nullopt;

    const auto cyclic = detail::ssa_cyclic_blocks(graph);
    std::size_t checked = 0;
    for (std::size_t b = 0; b < source.blocks.size(); ++b) {
        const auto &before = source.blocks[b];
        const auto &after = candidate.blocks[b];
        if (before.id != after.id || before.instructions.size() != after.instructions.size())
            return std::nullopt;
        for (std::size_t i = 0; i < before.instructions.size(); ++i) {
            if (same_instruction(before.instructions[i], after.instructions[i]))
                continue;
            if (!cyclic.contains(before.id) ||
                !checked_identity(before.instructions[i], after.instructions[i]))
                return std::nullopt;
            ++checked;
        }
    }
    if (checked == 0)
        return std::nullopt;
    return SsaRewriteCertificate{"loop-algebraic.v1", checked};
}

} // namespace dynamo
