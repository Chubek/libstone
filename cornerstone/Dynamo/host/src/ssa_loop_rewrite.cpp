#include <dynamo/ssa_rewrite.hpp>

#include "ssa_loop_rewrite.hpp"
#include "ssa_bitvectors.hpp"

#include <dataflow-analysis/SCCP.hpp>

#include <algorithm>
#include <map>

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

// Shared lockstep invariant: same inputs, block/instruction positions and
// unchanged records apart from the replacements the caller checks.
template <typename CheckReplacement>
std::optional<std::size_t> check_lockstep(const SsaProgram &source,
                                         const SsaProgram &candidate,
                                         CheckReplacement check) {
    if (source.ir != candidate.ir || source.entry != candidate.entry ||
        source.parameters.size() != candidate.parameters.size() ||
        source.blocks.size() != candidate.blocks.size())
        return std::nullopt;
    for (std::size_t i = 0; i < source.parameters.size(); ++i)
        if (source.parameters[i].id != candidate.parameters[i].id ||
            source.parameters[i].type != candidate.parameters[i].type)
            return std::nullopt;

    std::size_t checked = 0;
    for (std::size_t b = 0; b < source.blocks.size(); ++b) {
        const auto &before = source.blocks[b];
        const auto &after = candidate.blocks[b];
        if (before.id != after.id || before.instructions.size() != after.instructions.size())
            return std::nullopt;
        for (std::size_t i = 0; i < before.instructions.size(); ++i) {
            if (same_instruction(before.instructions[i], after.instructions[i]))
                continue;
            if (!check(before.id, before.instructions[i], after.instructions[i]))
                return std::nullopt;
            ++checked;
        }
    }
    return checked;
}

namespace wetir = wetstone::ir;
namespace fireir = firestone::ir;

using BranchFacts = std::map<std::string, std::int64_t>;

std::optional<BranchFacts> analyze_branch_constants(const fireir::SimpleSSAGraph &graph,
                                                    std::size_t max_sweeps) {
    const auto &cfg = graph.cfg();
    wetir::Function projected;
    projected.entry = static_cast<wetir::BlockId>(cfg.entry());
    for (const auto &[id, def] : graph.definitions())
        if (def.parameter)
            projected.parameters.push_back(static_cast<wetir::ValueId>(id));

    // Analyze *every* syntactic branch edge, independent of any proposed
    // replacement. An unknown synthetic condition prevents circular reasoning.
    const auto any_branch = static_cast<wetir::ValueId>(graph.value_count());
    projected.parameters.push_back(any_branch);
    std::size_t sweep_cost = 0;
    for (const auto id : cfg.blocks()) {
        wetir::Block block;
        block.id = static_cast<wetir::BlockId>(id);
        for (const auto &inst : cfg.block(id).instructions) {
            wetir::Instruction translated;
            switch (inst.opcode) {
            case fireir::Opcode::Constant: translated.opcode = wetir::Opcode::Constant; break;
            case fireir::Opcode::Copy: translated.opcode = wetir::Opcode::Copy; break;
            case fireir::Opcode::Phi: translated.opcode = wetir::Opcode::Phi; break;
            case fireir::Opcode::Jump: translated.opcode = wetir::Opcode::Jump; break;
            case fireir::Opcode::Branch: translated.opcode = wetir::Opcode::Branch; break;
            case fireir::Opcode::Return: translated.opcode = wetir::Opcode::Return; break;
            // Wetstone integer arithmetic is not Dynamo modular arithmetic.
            // Project all other definitions to Top instead of importing a
            // constant computed with different overflow/width semantics.
            default: translated.opcode = wetir::Opcode::Input; break;
            }
            if (inst.result)
                translated.result = static_cast<wetir::ValueId>(*inst.result);
            translated.targets.assign(inst.targets.begin(), inst.targets.end());
            translated.phi_predecessors.assign(inst.incoming_blocks.begin(),
                                                inst.incoming_blocks.end());
            if (translated.opcode == wetir::Opcode::Branch) {
                translated.arguments.push_back(wetir::Operand::ref(any_branch));
            } else if (translated.opcode == wetir::Opcode::Constant ||
                       translated.opcode == wetir::Opcode::Copy ||
                       translated.opcode == wetir::Opcode::Phi) {
                for (const auto &operand : inst.operands)
                    translated.arguments.push_back(operand.kind == fireir::OperandKind::Integer
                        ? wetir::Operand::constant(operand.integer)
                        : wetir::Operand::ref(static_cast<wetir::ValueId>(operand.value)));
            }
            sweep_cost += 1 + translated.arguments.size() + translated.targets.size();
            block.instructions.push_back(std::move(translated));
        }
        projected.blocks.push_back(std::move(block));
    }

    // Charge a conservative full sweep, even if not all blocks are executable
    // yet. In particular a program with many large phis gets fewer sweeps.
    constexpr std::size_t transfer_cap = 1u << 20;
    const auto sweeps = std::min({max_sweeps, ssa_branch_sweep_cap,
                                  transfer_cap / std::max(sweep_cost, std::size_t{1})});
    const auto facts = wetstone::df::sccp(projected, sweeps);
    if (!facts.converged)
        return std::nullopt;

    BranchFacts result;
    for (const auto id : cfg.blocks()) {
        if (!facts.executable.contains(static_cast<wetir::BlockId>(id)))
            continue;
        const auto &block = cfg.block(id);
        const auto &term = block.instructions.back();
        if (term.opcode != fireir::Opcode::Branch ||
            term.operands[0].kind != fireir::OperandKind::Value)
            continue;
        const auto condition = facts.value(wetir::Operand::ref(
            static_cast<wetir::ValueId>(term.operands[0].value)));
        if (condition.kind == wetstone::ai::Constant::Kind::Value &&
            (condition.value == 0 || condition.value == 1))
            result.emplace(block.name, condition.value);
    }
    return result;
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
    const auto cyclic = detail::ssa_cyclic_blocks(graph);
    const auto checked = check_lockstep(source, candidate,
        [&](const std::string &block, const SsaInstruction &before, const SsaInstruction &after) {
            return cyclic.contains(block) && checked_identity(before, after);
        });
    if (!checked || *checked == 0)
        return std::nullopt;
    return SsaRewriteCertificate{"loop-algebraic.v1", *checked};
}

std::optional<SsaRewriteCertificate> check_ssa_branch_constants(
    const Model &model, const SsaProgram &source, const SsaProgram &candidate,
    std::size_t max_sweeps) {
    fireir::SimpleSSAGraph graph;
    if (!detail::verify_ssa_with_graph(model, source, graph).empty() ||
        !verify_ssa_program(model, candidate).empty())
        return std::nullopt;
    const auto facts = analyze_branch_constants(graph, max_sweeps);
    if (!facts)
        return std::nullopt;
    const auto checked = check_lockstep(source, candidate,
        [&](const std::string &block, const SsaInstruction &before, const SsaInstruction &after) {
            const auto fact = facts->find(block);
            // Verification fixes every other field of a branch; keep targets
            // (including order) and require the precise derived condition.
            return fact != facts->end() && before.op == "branch" && after.op == "branch" &&
                   before.targets == after.targets &&
                   std::holds_alternative<std::string>(before.args[0].value) &&
                   is_literal(after.args[0], fact->second, "i1");
        });
    if (!checked || *checked == 0)
        return std::nullopt;
    return SsaRewriteCertificate{"branch-constants.v1", *checked};
}

SsaRewriteResult rewrite_ssa_branch_constants(const Model &model, const SsaProgram &source,
                                              std::size_t max_sweeps) {
    SsaRewriteResult out;
    out.rule = "branch-constants";
    fireir::SimpleSSAGraph graph;
    out.comparison.source_diagnostics = detail::verify_ssa_with_graph(model, source, graph);
    if (!out.comparison.source_diagnostics.empty())
        return out;

    out.status = SsaRewriteStatus::rejected;
    const auto facts = analyze_branch_constants(graph, max_sweeps);
    if (!facts) {
        out.comparison.proof = detail::unsupported_ssa_comparison(
            "branch-constants fixed-point sweep budget exhausted");
        return out;
    }
    out.steps.push_back({out.rule, facts->size()});
    if (facts->empty()) {
        out.status = SsaRewriteStatus::unchanged;
        return out;
    }
    auto candidate = source;
    for (auto &block : candidate.blocks)
        if (const auto fact = facts->find(block.id); fact != facts->end())
            block.instructions.back().args[0] = {fact->second, "i1"};
    auto proof = check_ssa_branch_constants(model, source, candidate, max_sweeps);
    if (!proof || proof->checked != facts->size()) {
        out.comparison.proof = detail::unsupported_ssa_comparison(
            "branch-constants invariant check failed");
        return out;
    }
    out.status = SsaRewriteStatus::certified;
    out.certificate = std::move(proof);
    out.candidate = std::move(candidate);
    return out;
}

} // namespace dynamo
