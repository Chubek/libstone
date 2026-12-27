#pragma once

#include <shiba30/sdk.hpp>
#include <optional>
#include <unordered_set>

namespace shiba30 {

// An owned view of the IR as a labelled transition system. Instruction IDs
// are states and edge relations are labels; no relation has special meaning.
// The snapshot is unaffected by subsequent changes to the translation.
class state_machine {
    std::vector<instruction> states_;
    std::vector<edge> transitions_;
    std::vector<std::vector<size_t>> outgoing_;

    friend class flow_graph;

    bool has_state(sh_id id) const noexcept {
        return id != SH_NONE && id < states_.size();
    }

    void require_state(sh_id id) const {
        if (!has_state(id)) throw error("invalid state ID");
    }

    bool reachable_from(sh_id from, sh_id to, std::optional<string_view> label) const {
        if (from == to) return true;
        std::vector<bool> seen(states_.size());
        std::vector<sh_id> pending{from};
        seen[from] = true;
        while (!pending.empty()) {
            auto current = pending.back();
            pending.pop_back();
            for (auto index : outgoing_[current]) {
                const auto& e = transitions_[index];
                if (label && e.relation != *label) continue;
                if (e.to == to) return true;
                if (!seen[e.to]) {
                    seen[e.to] = true;
                    pending.push_back(e.to);
                }
            }
        }
        return false;
    }

public:
    state_machine(std::vector<instruction> states, std::vector<edge> transitions)
        : states_(std::move(states)), transitions_(std::move(transitions)) {
        if (states_.size() > SH_NONE) throw error("too many states");
        outgoing_.resize(states_.size());
        for (size_t i = 0; i < transitions_.size(); ++i) {
            const auto& e = transitions_[i];
            require_state(e.from);
            require_state(e.to);
            outgoing_[e.from].push_back(i);
        }
    }

    explicit state_machine(const translation& t)
        : state_machine(t.instructions(), t.edges()) {}

    state_machine(const state_machine&) = default;
    state_machine(state_machine&&) noexcept = default;
    state_machine& operator=(state_machine&&) noexcept = default;
    state_machine& operator=(const state_machine& other) {
        if (this != &other) {
            state_machine copy(other);
            *this = std::move(copy);
        }
        return *this;
    }

    const std::vector<instruction>& states() const noexcept { return states_; }
    const std::vector<edge>& transitions() const noexcept { return transitions_; }
    size_t size() const noexcept { return states_.size(); }
    bool empty() const noexcept { return states_.empty(); }

    const instruction& state(sh_id id) const {
        require_state(id);
        return states_[id];
    }

    // Outgoing edges retain insertion order, including parallel edges.
    std::vector<edge> outgoing(sh_id id) const {
        require_state(id);
        std::vector<edge> result;
        result.reserve(outgoing_[id].size());
        for (auto index : outgoing_[id]) result.push_back(transitions_[index]);
        return result;
    }

    // A label can select several destinations. Duplicate destinations are
    // returned once, in first-edge order.
    std::vector<sh_id> step(sh_id id, string_view label) const {
        require_state(id);
        std::vector<sh_id> result;
        std::unordered_set<sh_id> seen;
        for (auto index : outgoing_[id]) {
            const auto& e = transitions_[index];
            if (e.relation == label && seen.insert(e.to).second)
                result.push_back(e.to);
        }
        return result;
    }

    // Reachability includes the zero-edge path and follows all edge labels.
    bool reachable(sh_id from, sh_id to) const {
        require_state(from);
        require_state(to);
        return reachable_from(from, to, std::nullopt);
    }
};

} // namespace shiba30
