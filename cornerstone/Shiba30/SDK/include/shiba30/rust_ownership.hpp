#pragma once

#include "rust_memory_ir.hpp"

namespace shiba30::rust_memory::detail {

struct ownership_state {
    std::vector<bool> initialized; // Every leaf under the place is initialized.
    std::vector<bool> must_live;   // Root storage is live on every incoming path.
    std::vector<bool> may_live;    // Root storage is live on any incoming path.
    std::vector<bool> assigned;    // An immutable root was assigned on any incoming path.

    bool operator==(const ownership_state &) const = default;
};

inline void set_initialized(const body &ir, ownership_state &state, id target,
                            bool initialized) {
    for (id part = 0; part < ir.places.size(); ++part)
        if (contains(ir, target, part))
            state.initialized[part] = initialized;

    // The full disjoint field tree lets us recover aggregate initialization
    // when the last missing field is written.
    for (id parent = ir.places[target].parent; parent != none;
         parent = ir.places[parent].parent) {
        bool complete = true;
        for (id field = 0; field < ir.places.size(); ++field) {
            if (ir.places[field].parent == parent && !state.initialized[field]) {
                complete = false;
                break;
            }
        }
        state.initialized[parent] = complete;
    }
}

// These routines consume validated IR. Root storage is implicitly live at
// entry; explicit storage markers start or end an empty storage lifetime.
inline ownership_state initial_ownership(const body &ir) {
    const auto size = ir.places.size();
    ownership_state state{
        std::vector<bool>(size), std::vector<bool>(size),
        std::vector<bool>(size), std::vector<bool>(size)};
    for (id root : ir.initially_initialized) {
        state.initialized[root] = true;
        state.assigned[root] = !ir.places[root].writable;
    }
    for (id target = 0; target < size; ++target) {
        const id root = ownership_root(ir, target);
        state.initialized[target] = state.initialized[root];
        state.must_live[target] = state.may_live[target] = target == root;
    }
    return state;
}

inline void merge_ownership(ownership_state &into, const ownership_state &incoming) {
    for (id target = 0; target < into.initialized.size(); ++target) {
        into.initialized[target] = into.initialized[target] && incoming.initialized[target];
        into.must_live[target] = into.must_live[target] && incoming.must_live[target];
        into.may_live[target] = into.may_live[target] || incoming.may_live[target];
        into.assigned[target] = into.assigned[target] || incoming.assigned[target];
    }
}

inline void transfer_ownership(const body &ir, ownership_state &state, const event &ev,
                               location where, std::vector<issue> *issues) {
    const id target = ev.target == none ? ir.loans[ev.loan].target : ev.target;
    const id root = ownership_root(ir, target);
    const bool live = state.must_live[root];
    // Reborrows and loan uses obtain their authority from the loan.
    bool writable = true;
    for (id part = target; part != none && writable; part = ir.places[part].parent)
        writable = ir.places[part].writable;
    const auto report = [&](error code) {
        if (issues)
            issues->push_back({where, code, target, ev.loan});
    };

    switch (ev.op) {
    case operation::storage_live:
    case operation::storage_dead:
        state.must_live[root] = state.may_live[root] = ev.op == operation::storage_live;
        state.assigned[root] = false;
        set_initialized(ir, state, root, false);
        return;
    case operation::write: {
        const bool can_assign = writable || (target == root && !state.assigned[root]);
        if (!live)
            report(error::uninitialized);
        else if (!can_assign)
            report(error::immutable);

        // An immutable binding is assigned as a whole and moving it does not
        // reset assignment. At a mixed join it can acquire a may-assignment
        // on a live path without the write being valid on every path.
        if (live && can_assign)
            set_initialized(ir, state, target, true);
        if (!writable && target == root && state.may_live[root])
            state.assigned[root] = true;
        return;
    }
    default:
        break;
    }

    const bool initialized = live && state.initialized[target];
    if (!initialized)
        report(error::uninitialized);

    if (ev.op == operation::borrow_mut && ir.loans[ev.loan].parent == none &&
        initialized && !writable)
        report(error::immutable);

    // Reads, borrows and loan uses require initialization. In particular a
    // mutable loan use mutates in place and has no initialization effect.
    if ((ev.op != operation::move && ev.op != operation::drop) || ir.places[target].copyable)
        return;

    // Explicit drop consumes its operand, unless the operand is Copy. Neither
    // operation may consume a proper descendant of a value with its own Drop.
    for (id parent = ir.places[target].parent; parent != none;
         parent = ir.places[parent].parent) {
        if (ir.places[parent].has_drop) {
            if (initialized)
                report(error::partial_move_of_drop);
            return;
        }
    }

    // Apply the kill even after an initialization diagnostic so the transfer
    // remains monotone if a later predecessor is missing a field.
    set_initialized(ir, state, target, false);
}

} // namespace shiba30::rust_memory::detail
