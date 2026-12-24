#pragma once

#include "sequentir/ir.hpp"
#include <optional>

namespace sequentir {
struct JoinFlow {
    std::string name;
    std::vector<std::size_t> successors;
    std::vector<std::size_t> predecessors;
    bool reachable = false;
    std::optional<std::size_t> immediate_dominator;
};

struct FunctionFlow {
    std::string name;
    std::vector<JoinFlow> joins;
};

// Verify the program and analyze each function independently. Join IDs are
// indices in FunctionFlow::joins, with entry at index zero. A branch has its
// yes edge before its no edge, even if both edges target the same join.
// Unreachable joins and entry have no immediate dominator.
std::vector<FunctionFlow> analyze_control_flow(const Program&);
std::string control_flow_json(const Program&);
}
