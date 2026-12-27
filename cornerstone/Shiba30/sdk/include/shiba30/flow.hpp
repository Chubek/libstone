#pragma once
#include <shiba30/state-machine.hpp>
#include <optional>
#include <vector>

namespace shiba30 {

// An owned snapshot of the SDK's IR graph. Relations are adapter-defined:
// in particular, the built-in syntax graph is not a control-flow graph.
class flow_graph {
    state_machine graph_;

public:
    explicit flow_graph(const translation& t) : graph_(t) {}

    const std::vector<instruction>& instructions() const noexcept { return graph_.states(); }
    const std::vector<edge>& edges() const noexcept { return graph_.transitions(); }

    // A missing relation selects every edge; an empty relation selects only
    // edges whose relation is empty.
    bool reachable(sh_id from, sh_id to,
                   std::optional<string_view> relation = std::nullopt) const {
        return graph_.has_state(from) && graph_.has_state(to) &&
               graph_.reachable_from(from, to, relation);
    }
};

} // namespace shiba30
