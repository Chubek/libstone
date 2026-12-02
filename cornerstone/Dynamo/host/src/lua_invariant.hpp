#pragma once

#include <dynamo/invariants.hpp>

namespace dynamo::detail {

struct LuaInvariantBudget {
    std::size_t steps;
    std::size_t source_bytes = 65536; // Shared across the entire evaluation call.
};

// The caller must have verified the SSA program. Views borrow const records.
InvariantResult evaluate_lua_invariant(const SsaProgram &program, const Invariant &entry,
                                       LuaInvariantBudget &budget);

} // namespace dynamo::detail
