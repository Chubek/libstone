#pragma once

#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace shiba30::dependence {

// Explicit ordering facts, not an alias or data-flow analysis. An edge points
// from a prerequisite to the operation depending on it.
enum class kind { flow, anti, output, control, other };

struct edge {
    std::size_t from, to;
    kind relation = kind::other;
};

class graph {
    std::vector<std::vector<std::size_t>> successors_;
    std::vector<edge> edges_;
    void check(std::size_t id) const {
        if (id >= successors_.size()) throw std::out_of_range("dependence vertex");
    }
public:
    explicit graph(std::size_t vertices) : successors_(vertices) {}
    graph(const graph&) = default;
    graph(graph&&) noexcept = default;
    graph& operator=(graph&&) noexcept = default;
    graph& operator=(const graph& other) {
        if (this != &other) {
            graph copy(other);
            *this = std::move(copy);
        }
        return *this;
    }

    std::size_t size() const noexcept { return successors_.size(); }
    const std::vector<edge>& edges() const noexcept { return edges_; }
    void add(edge e) {
        check(e.from);
        check(e.to);
        // Keep both representations consistent if allocation fails.
        successors_[e.from].push_back(e.to);
        try { edges_.push_back(e); }
        catch (...) { successors_[e.from].pop_back(); throw; }
    }
    // Reflexive reachability; a vertex is always reachable from itself.
    bool reachable(std::size_t from, std::size_t to) const {
        check(from);
        check(to);
        if (from == to) return true;
        std::vector<bool> seen(size(), false);
        std::vector<std::size_t> pending{from};
        seen[from] = true;
        while (!pending.empty()) {
            auto current = pending.back();
            pending.pop_back();
            for (auto next : successors_[current]) {
                if (next == to) return true;
                if (!seen[next]) {
                    seen[next] = true;
                    pending.push_back(next);
                }
            }
        }
        return false;
    }
};

} // namespace shiba30::dependence
