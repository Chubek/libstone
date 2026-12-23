#pragma once

#include <shiba30/sdk.hpp>
#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>

namespace shiba30 {

// A snapshot of dominance in a directed graph. Only vertices reachable from
// entry participate; relation selects the edges that represent control flow.
// SH_NONE is not a vertex. An invalid entry yields an empty snapshot.
class dominance {
public:
    using sets = std::map<sh_id, std::set<sh_id>>;

private:
    sh_id entry_;
    sets dom_;

    void analyze(const std::vector<edge>& edges, string_view relation) {
        sets successors, predecessors;
        for (const auto& e : edges) {
            if (e.relation != relation || e.from == SH_NONE || e.to == SH_NONE) continue;
            successors[e.from].insert(e.to);
            predecessors[e.to].insert(e.from);
        }
        std::set<sh_id> reachable{entry_};
        std::vector<sh_id> work{entry_};
        while (!work.empty()) {
            auto v = work.back();
            work.pop_back();
            auto outgoing = successors.find(v);
            if (outgoing == successors.end()) continue;
            for (auto next : outgoing->second)
                if (reachable.insert(next).second) work.push_back(next);
        }
        for (auto v : reachable) dom_[v] = v == entry_ ? std::set<sh_id>{v} : reachable;
        bool changed;
        do {
            changed = false;
            for (auto v : reachable) {
                if (v == entry_) continue;
                std::set<sh_id> next;
                bool first = true;
                for (auto pred : predecessors.at(v)) {
                    auto it = dom_.find(pred);
                    if (it == dom_.end()) continue;
                    if (first) { next = it->second; first = false; }
                    else {
                        std::set<sh_id> intersection;
                        std::set_intersection(next.begin(), next.end(),
                                              it->second.begin(), it->second.end(),
                                              std::inserter(intersection, intersection.end()));
                        next = std::move(intersection);
                    }
                }
                next.insert(v);
                if (next != dom_[v]) { dom_[v] = std::move(next); changed = true; }
            }
        } while (changed);
    }

public:
    dominance(sh_id entry, const std::vector<edge>& edges, string_view relation)
        : entry_(entry) {
        if (entry != SH_NONE) analyze(edges, relation);
    }

    dominance(const translation& t, sh_id entry, string_view relation)
        : entry_(entry) {
        if (entry != SH_NONE && entry < sh_instruction_count(t.native()))
            analyze(t.edges(), relation);
    }

    dominance(const dominance&) = default;
    dominance(dominance&&) noexcept = default;
    dominance& operator=(dominance&&) noexcept = default;
    dominance& operator=(const dominance& other) {
        if (this != &other) {
            dominance copy(other);
            *this = std::move(copy);
        }
        return *this;
    }

    sh_id entry() const noexcept { return entry_; }
    const sets& dominators() const noexcept { return dom_; }
    bool reachable(sh_id v) const { return dom_.find(v) != dom_.end(); }
    bool dominates(sh_id a, sh_id b) const {
        auto it = dom_.find(b);
        return it != dom_.end() && it->second.count(a) != 0;
    }
    // Entry and unreachable vertices have no immediate dominator.
    std::optional<sh_id> immediate_dominator(sh_id v) const {
        auto it = dom_.find(v);
        if (it == dom_.end() || v == entry_) return std::nullopt;
        // Strict dominators form a chain; the closest has every member
        // of that chain (including itself) in its own dominator set.
        for (auto candidate : it->second)
            if (dom_.at(candidate).size() == it->second.size() - 1) return candidate;
        return std::nullopt;
    }
};

} // namespace shiba30
