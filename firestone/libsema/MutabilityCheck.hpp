#pragma once
#include "SymbolTable.hpp"
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

// Direct named-store policy; does not claim alias/points-to or deep constness.
inline ir::Diagnostics check_mutability(const ir::Instruction& i, const SymbolTable& symbols, ScopeId scope = 0) {
    ir::Diagnostics out;
    if (i.opcode != ir::Opcode::Store || i.operands.empty() || i.operands.front().kind != ir::OperandKind::Symbol) return out;
    const auto& name = i.operands.front().symbol;
    const auto* symbol = symbols.lookup(scope, name);
    if (!symbol) ir::diagnose(out, "mutability.undefined", "unknown store destination: " + name);
    else if (!symbol->mutable_value) ir::diagnose(out, "mutability.immutable", "store to immutable symbol: " + name);
    return out;
}
inline ir::Diagnostics check_mutability(const ir::ControlFlowGraph& cfg, const SymbolTable& symbols,
                                        const std::map<ir::BlockId, ScopeId>& scopes = {}) {
    ir::Diagnostics out;
    for (auto b : cfg.blocks()) {
        const auto scope = scopes.count(b) ? scopes.at(b) : symbols.root();
        const auto& instructions = cfg.block(b).instructions;
        for (std::size_t n = 0; n < instructions.size(); ++n)
            ir::append_diagnostics(out, check_mutability(instructions[n], symbols, scope), b, n);
    }
    return out;
}

} // namespace firestone::sema
