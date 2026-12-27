#pragma once

#include "rust_memory_ir.hpp"

namespace shiba30::rust_memory::detail {

// The body is validated and the masks describe the state before this event.
inline void check_borrows(const body &ir, const event &ev, location where,
                          const std::vector<bool> &live,
                          const std::vector<bool> &may_available,
                          const std::vector<bool> &must_available,
                          const std::vector<bool> &mutable_loans,
                          std::vector<issue> &issues) {
    id target = ev.target;
    id authorizer = none;
    if (is_borrow(ev.op)) {
        authorizer = ir.loans[ev.loan].parent;
    } else if (is_loan_use(ev.op)) {
        authorizer = ev.loan;
        if (target == none)
            target = ir.loans[ev.loan].target;
    }

    bool exclusive = false;
    switch (ev.op) {
    case operation::move:
    case operation::drop:
        exclusive = !ir.places[target].copyable;
        break;
    case operation::write:
    case operation::borrow_mut:
    case operation::use_mut:
    case operation::storage_live:
    case operation::storage_dead:
        exclusive = true;
        break;
    case operation::escape:
        exclusive = mutable_loans[authorizer];
        break;
    case operation::read:
    case operation::borrow_shared:
    case operation::use_shared:
        break;
    }

    if (authorizer != none) {
        if (!must_available[authorizer])
            issues.push_back({where, error::loan_not_available, target, authorizer});
        else if (exclusive && !mutable_loans[authorizer])
            issues.push_back({where, error::shared_write, target, authorizer});
    }
    if (ev.op == operation::escape && !ir.places[ownership_root(ir, target)].can_escape)
        issues.push_back({where, error::escaping_local, target, ev.loan});

    for (id loan = 0; loan < ir.loans.size(); ++loan) {
        if (!live[loan] || !may_available[loan] ||
            (!exclusive && !mutable_loans[loan]) ||
            !overlaps(ir, target, ir.loans[loan].target))
            continue;

        // A reborrow is authorized by its parent, so an earlier instance of
        // the loan being defined can still conflict if live on a backedge.
        id ancestor = authorizer;
        while (ancestor != none && ancestor != loan)
            ancestor = ir.loans[ancestor].parent;
        if (ancestor == none)
            issues.push_back({where, error::loan_conflict, target, loan});
    }
}

} // namespace shiba30::rust_memory::detail
