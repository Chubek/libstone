#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

// Locations belong to the CFG at construction time. Rebuild after mutation.
struct ValueDefinition {
    ir::BlockId block = ir::invalid_id;
    std::size_t instruction = ir::invalid_id;
    bool parameter = false;
};
struct ValueUse {
    ir::BlockId block;
    std::size_t instruction, operand;
    std::optional<ir::BlockId> incoming;
};

class UseDefIndex {
public:
    explicit UseDefIndex(const ir::ControlFlowGraph& cfg, const std::set<ir::ValueId>& parameters = {}) {
        for (auto v : parameters) definitions_[v].push_back({ir::invalid_id, ir::invalid_id, true});
        for (auto b : cfg.blocks()) {
            const auto& instructions = cfg.block(b).instructions;
            for (std::size_t n = 0; n < instructions.size(); ++n) {
                const auto& i = instructions[n];
                if (i.result) definitions_[*i.result].push_back({b, n, false});
                for (std::size_t p = 0; p < i.operands.size(); ++p) {
                    if (i.operands[p].kind != ir::OperandKind::Value) continue;
                    std::optional<ir::BlockId> incoming;
                    if (i.opcode == ir::Opcode::Phi && p < i.incoming_blocks.size())
                        incoming = i.incoming_blocks[p];
                    uses_[i.operands[p].value].push_back({b, n, p, incoming});
                }
            }
        }
    }
    const std::map<ir::ValueId, std::vector<ValueDefinition>>& definitions() const { return definitions_; }
    const std::map<ir::ValueId, std::vector<ValueUse>>& uses() const { return uses_; }
    const std::vector<ValueDefinition>& definitions(ir::ValueId id) const {
        static const std::vector<ValueDefinition> empty;
        auto found = definitions_.find(id);
        return found == definitions_.end() ? empty : found->second;
    }
    const std::vector<ValueUse>& uses(ir::ValueId id) const {
        static const std::vector<ValueUse> empty;
        auto found = uses_.find(id);
        return found == uses_.end() ? empty : found->second;
    }
    ir::Diagnostics check_unique_definitions() const {
        ir::Diagnostics out;
        for (const auto& item : definitions_) {
            if (item.first == ir::invalid_id)
                for (const auto& d : item.second)
                    ir::diagnose(out, "ssa.invalid_definition", "invalid value identifier", d.block, d.instruction);
            for (std::size_t i = 1; i < item.second.size(); ++i) {
                const auto& d = item.second[i];
                ir::diagnose(out, "ssa.duplicate_definition", "multiple definitions of value " + std::to_string(item.first), d.block, d.instruction);
            }
        }
        return out;
    }
private:
    std::map<ir::ValueId, std::vector<ValueDefinition>> definitions_;
    std::map<ir::ValueId, std::vector<ValueUse>> uses_;
};

} // namespace firestone::sema
