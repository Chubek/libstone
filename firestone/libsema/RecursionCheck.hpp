#pragma once
#include "../libir/CallGraph.hpp"

namespace firestone::sema {

struct RecursionPolicy { bool allow_direct = true; bool allow_mutual = true; };
inline ir::Diagnostics check_recursion(const ir::CallGraph& calls, RecursionPolicy policy = {}) {
    ir::Diagnostics out;
    if (!policy.allow_direct) for (auto n : calls.graph().nodes()) {
        auto successors = calls.graph().successors(n);
        if (std::find(successors.begin(), successors.end(), n) != successors.end())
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
