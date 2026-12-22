#pragma once

namespace ccamr {
struct Program;
}

namespace quoinstone::postscript {

class OperatorRegistry;

namespace detail {

// Bootstrap reads the host limits and returns a closure accepting one source string.
// The closure returns "offset:error:stack"; ps_emit_page, when installed, accepts
// a serialized page and returns true on success or false at the host queue limit.
ccamr::Program make_session_program(const OperatorRegistry* operators);
const ccamr::Program& builtin_session_program();

} // namespace detail
} // namespace quoinstone::postscript
