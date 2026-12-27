#pragma once

#include <shiba30/diagnostics.hpp>
#include <shiba30/rust_memory_ir.hpp>
#include <utility>

namespace shiba30::rust_memory {

// The lowering owns the source map; supply the range for issue::where.
inline diagnostic to_diagnostic(const issue &problem, source_range range) {
    const char *code = "rust-memory.invalid-body";
    const char *message = "invalid lowered memory body";
    switch (problem.code) {
    case error::invalid_body:
        break;
    case error::uninitialized:
        code = "rust-memory.uninitialized";
        message = "place is not initialized or its storage is no longer live";
        break;
    case error::immutable:
        code = "rust-memory.immutable";
        message = "place cannot be written or borrowed mutably";
        break;
    case error::partial_move_of_drop:
        code = "rust-memory.partial-move-of-drop";
        message = "cannot move a field out of a value that implements Drop";
        break;
    case error::loan_conflict:
        code = "rust-memory.loan-conflict";
        message = "access conflicts with a live borrow";
        break;
    case error::loan_not_available:
        code = "rust-memory.loan-not-available";
        message = "borrow is not available on every incoming path";
        break;
    case error::shared_write:
        code = "rust-memory.shared-write";
        message = "shared borrow does not authorize exclusive access";
        break;
    case error::escaping_local:
        code = "rust-memory.escaping-local";
        message = "returned borrow does not outlive this body";
        break;
    }
    return {severity::failure, code, message, std::move(range)};
}

} // namespace shiba30::rust_memory
