#pragma once

#include <compare>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

namespace shiba30::rust_memory {

using id = std::size_t;
inline constexpr id none = std::numeric_limits<id>::max();

// Each aggregate lists all of its immediate fields as disjoint child places.
// Lower unsupported projections to the enclosing place.
struct place {
    id parent = none;
    bool copyable = false;
    bool writable = false; // Direct writes also require writable ancestors.
    bool has_drop = false; // A proper ancestor with Drop prohibits a partial move.
    bool can_escape = false; // Root backed by caller or static storage that outlives the escape.
};

enum class operation {
    read, move, write, drop, borrow_shared, borrow_mut, use_shared, use_mut,
    storage_live, storage_dead, escape
};

struct event {
    operation op;
    id target = none; // Omitting the target uses the whole loan; escape requires this.
    id loan = none;
};

struct block {
    std::vector<event> events;
    std::vector<id> successors;
};

struct loan_info {
    id target = none;
    id parent = none;
};

struct body {
    std::vector<place> places;
    std::vector<loan_info> loans;
    std::vector<block> blocks;
    std::vector<id> initially_initialized;
    id entry = 0;
};

struct location {
    id block;
    id event;
    auto operator<=>(const location &) const = default;
};

enum class error {
    invalid_body, uninitialized, immutable, partial_move_of_drop, loan_conflict,
    loan_not_available, shared_write, escaping_local
};

struct issue {
    location where;
    error code;
    id target = none;
    id loan = none;
    auto operator<=>(const issue &) const = default;
};

inline bool contains(const body &ir, id ancestor, id child) {
    if (ancestor >= ir.places.size())
        return false;
    for (id steps = 0; steps < ir.places.size() && child < ir.places.size(); ++steps) {
        if (ancestor == child)
            return true;
        child = ir.places[child].parent;
    }
    return false;
}

inline bool overlaps(const body &ir, id first, id second) {
    return contains(ir, first, second) || contains(ir, second, first);
}

inline bool is_borrow(operation op) {
    return op == operation::borrow_shared || op == operation::borrow_mut;
}

inline bool is_loan_use(operation op) {
    return op == operation::use_shared || op == operation::use_mut || op == operation::escape;
}

namespace detail {

inline id ownership_root(const body &ir, id target) {
    while (ir.places[target].parent != none)
        target = ir.places[target].parent;
    return target;
}

// Parent indices must already be checked. A visiting node encountered on the
// current walk identifies a cycle; completed chains need not be walked again.
template <typename Node>
inline id parent_cycle(const std::vector<Node> &nodes) {
    enum class mark { unseen, visiting, done };
    std::vector<mark> marks(nodes.size(), mark::unseen);
    for (id start = 0; start < nodes.size(); ++start) {
        id current = start;
        while (current != none && marks[current] == mark::unseen) {
            marks[current] = mark::visiting;
            current = nodes[current].parent;
        }
        if (current != none && marks[current] == mark::visiting)
            return current;
        for (current = start; current != none && marks[current] == mark::visiting;
             current = nodes[current].parent)
            marks[current] = mark::done;
    }
    return none;
}

} // namespace detail

// Validate the full lowered body, including unreachable blocks. Metadata
// errors have no event location; successor errors identify only the block.
inline std::optional<issue> validate(const body &ir) {
    const location no_location{none, none};
    if (ir.entry >= ir.blocks.size())
        return issue{no_location, error::invalid_body};

    for (id target = 0; target < ir.places.size(); ++target) {
        const auto &p = ir.places[target];
        if ((p.parent != none && (p.parent >= ir.places.size() || p.can_escape)) ||
            (p.copyable && p.has_drop))
            return issue{no_location, error::invalid_body, target};
        if (p.parent != none && ir.places[p.parent].copyable && !p.copyable)
            return issue{no_location, error::invalid_body, target};
    }
    if (auto target = detail::parent_cycle(ir.places); target != none)
        return issue{no_location, error::invalid_body, target};

    for (auto target : ir.initially_initialized)
        if (target >= ir.places.size() || ir.places[target].parent != none)
            return issue{no_location, error::invalid_body, target};

    for (id loan = 0; loan < ir.loans.size(); ++loan) {
        const auto &info = ir.loans[loan];
        if (info.target >= ir.places.size() ||
            (info.parent != none && info.parent >= ir.loans.size()))
            return issue{no_location, error::invalid_body, info.target, loan};
    }
    if (auto loan = detail::parent_cycle(ir.loans); loan != none)
        return issue{no_location, error::invalid_body, ir.loans[loan].target, loan};

    for (id loan = 0; loan < ir.loans.size(); ++loan) {
        const auto &info = ir.loans[loan];
        if (info.parent != none && !contains(ir, ir.loans[info.parent].target, info.target))
            return issue{no_location, error::invalid_body, info.target, loan};
    }

    std::vector<bool> has_origin(ir.loans.size(), false);
    for (id b = 0; b < ir.blocks.size(); ++b) {
        const auto &block = ir.blocks[b];
        for (auto successor : block.successors)
            if (successor >= ir.blocks.size())
                return issue{{b, none}, error::invalid_body};

        bool escaping = false;
        for (id e = 0; e < block.events.size(); ++e) {
            const auto &ev = block.events[e];
            const issue invalid{{b, e}, error::invalid_body, ev.target, ev.loan};
            if (escaping && ev.op != operation::escape)
                return invalid;
            switch (ev.op) {
            case operation::storage_live:
            case operation::storage_dead:
                if (ev.target >= ir.places.size() || ir.places[ev.target].parent != none ||
                    ev.loan != none)
                    return invalid;
                break;
            case operation::read:
            case operation::move:
            case operation::write:
            case operation::drop:
                if (ev.target >= ir.places.size() || ev.loan != none)
                    return invalid;
                break;
            case operation::borrow_shared:
            case operation::borrow_mut:
                if (ev.loan >= ir.loans.size() || has_origin[ev.loan] ||
                    ev.target != ir.loans[ev.loan].target)
                    return invalid;
                has_origin[ev.loan] = true;
                break;
            case operation::use_shared:
            case operation::use_mut:
                if (ev.loan >= ir.loans.size() ||
                    (ev.target != none && !contains(ir, ir.loans[ev.loan].target, ev.target)))
                    return invalid;
                break;
            case operation::escape:
                if (ev.loan >= ir.loans.size() || ev.target != none ||
                    !block.successors.empty())
                    return invalid;
                escaping = true;
                break;
            default:
                return invalid;
            }
        }
    }
    for (id loan = 0; loan < ir.loans.size(); ++loan)
        if (!has_origin[loan])
            return issue{no_location, error::invalid_body, ir.loans[loan].target, loan};
    return std::nullopt;
}

} // namespace shiba30::rust_memory
