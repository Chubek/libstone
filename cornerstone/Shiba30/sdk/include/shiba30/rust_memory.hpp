#pragma once

#include "rust_borrow_manager.hpp"
#include "rust_memory_ir.hpp"
#include "rust_ownership.hpp"

#include <algorithm>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace shiba30::rust_memory {

namespace detail {

class loan_flow {
    std::vector<id> preorder;
    std::vector<id> subtree_begin;
    std::vector<id> subtree_end;
    std::vector<std::vector<id>> loan_roots_by_storage;

    void kill_subtree(id loan, std::vector<bool> &mask) const {
        for (auto i = subtree_begin[loan]; i < subtree_end[loan]; ++i)
            mask[preorder[i]] = false;
    }

public:
    explicit loan_flow(const body &ir)
        : subtree_begin(ir.loans.size()), subtree_end(ir.loans.size()),
          loan_roots_by_storage(ir.places.size()) {
        std::vector<std::vector<id>> children(ir.loans.size());
        std::vector<id> place_roots(ir.places.size(), none);
        std::vector<id> path;
        for (id loan = 0; loan < ir.loans.size(); ++loan) {
            const auto &info = ir.loans[loan];
            if (info.parent != none) {
                children[info.parent].push_back(loan);
                continue;
            }

            auto target = info.target;
            while (place_roots[target] == none && ir.places[target].parent != none) {
                path.push_back(target);
                target = ir.places[target].parent;
            }
            if (place_roots[target] == none)
                place_roots[target] = target;
            for (auto place : path)
                place_roots[place] = place_roots[target];
            path.clear();
            loan_roots_by_storage[place_roots[target]].push_back(loan);
        }

        // A preorder interval gives exactly the static loan and its descendants.
        std::vector<std::pair<id, id>> stack;
        preorder.reserve(ir.loans.size());
        for (id root = 0; root < ir.loans.size(); ++root) {
            if (ir.loans[root].parent != none)
                continue;
            subtree_begin[root] = preorder.size();
            preorder.push_back(root);
            stack.emplace_back(root, 0);
            while (!stack.empty()) {
                auto &[loan, next_child] = stack.back();
                if (next_child == children[loan].size()) {
                    subtree_end[loan] = preorder.size();
                    stack.pop_back();
                    continue;
                }
                auto child = children[loan][next_child++];
                subtree_begin[child] = preorder.size();
                preorder.push_back(child);
                stack.emplace_back(child, 0);
            }
        }
    }

    void mark_live(const body &ir, id used, std::vector<bool> &live) const {
        // The mask is ancestor-closed, so an already live loan ends the walk.
        for (auto loan = used; loan != none && !live[loan]; loan = ir.loans[loan].parent)
            live[loan] = true;
    }

    void backward(const body &ir, const event &ev, std::vector<bool> &live) const {
        if (is_borrow(ev.op)) {
            if (live[ev.loan])
                kill_subtree(ev.loan, live);
            mark_live(ir, ir.loans[ev.loan].parent, live);
        } else if (is_loan_use(ev.op)) {
            mark_live(ir, ev.loan, live);
        }
        // Storage resets kill availability only: a subsequent use is what
        // makes a reset through a still-live loan reportable at the reset.
    }

    void forward(const event &ev, std::vector<bool> &may, std::vector<bool> &must) const {
        if (is_borrow(ev.op)) {
            // Reexecuting an origin creates a new instance, so descendants
            // from an earlier iteration cannot authorize subsequent accesses.
            kill_subtree(ev.loan, may);
            kill_subtree(ev.loan, must);
            may[ev.loan] = must[ev.loan] = true;
        } else if (ev.op == operation::storage_live || ev.op == operation::storage_dead) {
            for (auto loan : loan_roots_by_storage[ev.target]) {
                kill_subtree(loan, may);
                kill_subtree(loan, must);
            }
        }
    }
};

inline bool union_loans(std::vector<bool> &into, const std::vector<bool> &incoming) {
    bool changed = false;
    for (id loan = 0; loan < into.size(); ++loan) {
        if (!into[loan] && incoming[loan]) {
            into[loan] = true;
            changed = true;
        }
    }
    return changed;
}

struct memory_entry_state {
    ownership_state ownership;
    std::vector<bool> may_available;
    std::vector<bool> must_available;
};

} // namespace detail

inline std::vector<issue> analyze(const body &ir) {
    if (auto invalid = validate(ir))
        return {*invalid};

    const auto block_count = ir.blocks.size();
    const auto loan_count = ir.loans.size();
    std::vector<std::vector<id>> predecessors(block_count);
    std::vector<bool> reachable(block_count, false);
    std::vector<id> visit_order{ir.entry};
    reachable[ir.entry] = true;
    std::vector<bool> mutable_loans(loan_count, false);
    for (id i = 0; i < visit_order.size(); ++i) {
        auto b = visit_order[i];
        for (auto successor : ir.blocks[b].successors) {
            predecessors[successor].push_back(b);
            if (!reachable[successor]) {
                reachable[successor] = true;
                visit_order.push_back(successor);
            }
        }
        for (const auto &ev : ir.blocks[b].events)
            if (ev.op == operation::borrow_mut)
                mutable_loans[ev.loan] = true;
    }

    const detail::loan_flow loans(ir);
    const std::vector<bool> no_loans(loan_count, false);
    std::vector<std::vector<bool>> live_out(block_count);
    std::deque<id> worklist(visit_order.rbegin(), visit_order.rend());
    auto queued = reachable;
    for (auto b : visit_order)
        live_out[b] = no_loans;

    auto enqueue = [&](id b) {
        if (!queued[b]) {
            queued[b] = true;
            worklist.push_back(b);
        }
    };
    auto take_block = [&]() {
        auto b = worklist.front();
        worklist.pop_front();
        queued[b] = false;
        return b;
    };

    while (!worklist.empty()) {
        auto b = take_block();
        auto live = live_out[b];
        const auto &events = ir.blocks[b].events;
        for (auto ev = events.rbegin(); ev != events.rend(); ++ev)
            loans.backward(ir, *ev, live);
        for (auto predecessor : predecessors[b])
            if (detail::union_loans(live_out[predecessor], live))
                enqueue(predecessor);
    }

    // Joins track each fact independently. In particular, a live loan and
    // its possible availability can come from different paths, so the
    // analysis can conservatively report a conflict on such a join.
    // Monotone transfers let each new exit state join directly into the
    // successor entry; the first arrival seeds an unvisited entry.
    std::vector<std::optional<detail::memory_entry_state>> entries(block_count);
    entries[ir.entry] = detail::memory_entry_state{
        detail::initial_ownership(ir), no_loans, no_loans};
    enqueue(ir.entry);
    while (!worklist.empty()) {
        auto b = take_block();
        auto state = *entries[b];
        const auto &block = ir.blocks[b];
        for (id e = 0; e < block.events.size(); ++e) {
            const auto &ev = block.events[e];
            detail::transfer_ownership(ir, state.ownership, ev, {b, e}, nullptr);
            loans.forward(ev, state.may_available, state.must_available);
        }
        for (auto successor : block.successors) {
            auto &entry = entries[successor];
            if (!entry) {
                entry = state;
                enqueue(successor);
                continue;
            }
            // The seeded entry participates in joins even when it has a backedge.
            auto previous_ownership = entry->ownership;
            detail::merge_ownership(entry->ownership, state.ownership);
            bool changed = detail::union_loans(entry->may_available, state.may_available);
            for (id loan = 0; loan < loan_count; ++loan) {
                if (entry->must_available[loan] && !state.must_available[loan]) {
                    entry->must_available[loan] = false;
                    changed = true;
                }
            }
            if (changed || entry->ownership != previous_ownership)
                enqueue(successor);
        }
    }

    std::vector<issue> issues;
    std::vector<std::vector<bool>> live_before;
    for (auto b : visit_order) {
        const auto &events = ir.blocks[b].events;
        auto live = std::move(live_out[b]);
        // All returned references remain live together at the boundary.
        for (auto ev = events.rbegin(); ev != events.rend() && ev->op == operation::escape; ++ev)
            loans.mark_live(ir, ev->loan, live);
        live_before.resize(events.size());
        for (id e = events.size(); e != 0; --e) {
            loans.backward(ir, events[e - 1], live);
            live_before[e - 1] = live;
        }
        auto &state = *entries[b];
        auto escaped = no_loans;
        for (id e = 0; e < events.size(); ++e) {
            const auto &ev = events[e];
            location where{b, e};
            detail::check_borrows(ir, ev, where, live_before[e],
                                  state.may_available, state.must_available,
                                  mutable_loans, issues);
            if (ev.op == operation::escape && mutable_loans[ev.loan]) {
                if (escaped[ev.loan])
                    issues.push_back({where, error::loan_conflict, ir.loans[ev.loan].target, ev.loan});
                escaped[ev.loan] = true;
            }
            detail::transfer_ownership(ir, state.ownership, ev, where, &issues);
            loans.forward(ev, state.may_available, state.must_available);
        }
    }
    std::sort(issues.begin(), issues.end());
    issues.erase(std::unique(issues.begin(), issues.end()), issues.end());
    return issues;
}

} // namespace shiba30::rust_memory
