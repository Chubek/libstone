#pragma once
#include "../libir/DataflowAnalysis.hpp"

namespace firestone::sema {

struct DefiniteAssignment {
    ir::DataflowResult<std::set<ir::ValueId>> states;
    ir::Diagnostics diagnostics;
};

inline DefiniteAssignment check_definite_assignment(const ir::ControlFlowGraph& cfg, std::set<ir::ValueId> parameters = {},
                                                      std::size_t evaluation_limit = 100000) {
    DefiniteAssignment result;
    result.diagnostics = cfg.verify();
    if (!result.diagnostics.empty()) {
        result.states.converged = false;
        return result;
    }

    if (parameters.erase(ir::invalid_id))
        ir::diagnose(result.diagnostics, "assignment.invalid_value", "invalid initially assigned value identifier");
    using Values = std::set<ir::ValueId>;
    Values universe = parameters;
    std::map<ir::BlockId, Values> generated;
    for (auto block : cfg.blocks()) {
        auto& definitions = generated[block];
        for (const auto& instruction : cfg.block(block).instructions) {
            if (instruction.result && *instruction.result != ir::invalid_id)
                definitions.insert(*instruction.result);
        }
        universe.insert(definitions.begin(), definitions.end());
    }

    auto meet = [&](const std::vector<Values>& incoming) {
        auto assigned = incoming.empty() ? universe : incoming.front();
        for (std::size_t n = 1; n < incoming.size() && !assigned.empty(); ++n) {
            const auto& state = incoming[n];
            Values common;
            std::set_intersection(assigned.begin(), assigned.end(), state.begin(), state.end(),
                                  std::inserter(common, common.end()));
            assigned = std::move(common);
        }
        return assigned;
    };
    auto transfer = [&](ir::BlockId block, Values state) {
        const auto& definitions = generated.at(block);
        state.insert(definitions.begin(), definitions.end());
        return state;
    };
    const auto entry = cfg.entry();
    result.states = ir::solve_dataflow(cfg, universe, meet, transfer, {{entry, parameters}},
                                      ir::FlowDirection::Forward, evaluation_limit);
    if (!result.states.converged) {
        ir::diagnose(result.diagnostics, "assignment.limit", "definite assignment did not converge");
        return result;
    }
    for (const auto& [block, input] : result.states.in) {
        auto available = input;
        const auto& instructions = cfg.block(block).instructions;
        std::optional<std::set<ir::BlockId>> predecessors;
        bool past_phi = false;
        for (std::size_t n = 0; n < instructions.size(); ++n) {
            const auto& instruction = instructions[n];
            const bool phi = instruction.opcode == ir::Opcode::Phi;
            if (phi) {
                if (!predecessors) {
                    auto blocks = cfg.predecessors(block);
                    predecessors.emplace(blocks.begin(), blocks.end());
                }
                if (block == entry)
                    ir::diagnose(result.diagnostics, "assignment.phi_entry", "entry has no incoming edge on first execution", block, n);
                if (past_phi)
                    ir::diagnose(result.diagnostics, "assignment.phi_position", "phi occurs after a non-phi instruction", block, n);
                const auto& incoming = instruction.incoming_blocks;
                std::set<ir::BlockId> labels(incoming.begin(), incoming.end());
                if (labels != *predecessors || labels.size() != incoming.size())
                    ir::diagnose(result.diagnostics, "assignment.phi", "phi must label each predecessor once", block, n);
            } else {
                past_phi = true;
            }

            for (std::size_t p = 0; p < instruction.operands.size(); ++p) {
                const auto& operand = instruction.operands[p];
                if (operand.kind != ir::OperandKind::Value) continue;
                const Values* assigned = &available;
                if (phi) {
                    const auto predecessor = instruction.incoming_blocks[p];
                    if (!predecessors->count(predecessor)) continue;
                    auto state = result.states.out.find(predecessor);
                    if (state == result.states.out.end()) continue; // An unreachable edge cannot execute.
                    assigned = &state->second;
                }
                if (!assigned->count(operand.value))
                    ir::diagnose(result.diagnostics, "assignment.undefined",
                                 "value " + std::to_string(operand.value) + " is not definitely assigned at use", block, n);
            }
            // Phi operands always read predecessor states, before any phi in this block assigns.
            if (instruction.result) {
                if (*instruction.result == ir::invalid_id)
                    ir::diagnose(result.diagnostics, "assignment.invalid_value", "invalid result value identifier", block, n);
                else
                    available.insert(*instruction.result);
            }
        }
    }
    return result;
}

} // namespace firestone::sema
