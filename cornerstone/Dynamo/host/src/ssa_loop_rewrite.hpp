#pragma once

#include "ssa_graph.hpp"

#include <set>
#include <string_view>

namespace dynamo::detail {

// The caller owns the verified graph; views refer to its block names.
std::set<std::string_view> ssa_cyclic_blocks(const firestone::ir::SimpleSSAGraph &graph);

} // namespace dynamo::detail
