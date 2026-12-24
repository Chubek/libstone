#pragma once
#include "SymbolTable.hpp"

namespace firestone::sema {

enum class ShadowPolicy { Allow, Forbid, RequireSameType };

// Call before inserting the declaration. No changes are made to SymbolTable.
inline ir::Diagnostics check_declaration(const SymbolTable& symbols, ScopeId scope,
                                         const Symbol& candidate, ShadowPolicy policy = ShadowPolicy::Allow) {
    ir::Diagnostics out;
    if (candidate.name.empty() || !candidate.type.valid_value())
        ir::diagnose(out, "declaration.invalid", "invalid symbol name or type", candidate.declaration);
    if (symbols.lookup_local(scope, candidate.name))
        ir::diagnose(out, "declaration.duplicate", "duplicate declaration: " + candidate.name, candidate.declaration);
    else if (auto outer = symbols.lookup(scope, candidate.name)) {
        if (policy == ShadowPolicy::Forbid)
            ir::diagnose(out, "declaration.shadow", "declaration shadows outer symbol: " + candidate.name, candidate.declaration);
        else if (policy == ShadowPolicy::RequireSameType && candidate.type != outer->type)
            ir::diagnose(out, "declaration.shadow_type", "shadowing changes symbol type: " + candidate.name, candidate.declaration);
    }
    return out;
}

} // namespace firestone::sema
