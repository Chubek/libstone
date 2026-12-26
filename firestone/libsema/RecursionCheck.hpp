#pragma once
#include "../libir/CallGraph.hpp"

namespace firestone::sema {

struct RecursionPolicy { bool allow_direct = true; bool allow_mutual = true; };
inline ir::Diagnostics check_recursion(const ir::CallGraph& calls, RecursionPolicy policy = {}) {
    ir::Diagnostics out;
    if (!policy.allow_direct) {
        std::set<ir::NodeId> direct;
        for (const auto& edge : calls.graph().edges()) {
            if (edge.from == edge.to) direct.insert(edge.from);
        }
        for (auto n : direct)
            ir::diagnose(out, "recursion.direct", "direct recursion: " + calls.graph().node(n).name, n);
    }
    if (!policy.allow_mutual) for (const auto& component : calls.graph().strongly_connected_components()) {
        if (component.size() <= 1) continue;
        for (auto n : component)
            ir::diagnose(out, "recursion.mutual", "mutual recursion: " + calls.graph().node(n).name, n);
    }
    return out;
}

} // namespace firestone::sema
