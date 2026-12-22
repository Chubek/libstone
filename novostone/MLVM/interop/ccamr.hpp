#pragma once

#include "lua_check.hpp"
#include <ccamr/state.hpp>

namespace mlvm::interop {
inline ccamr::Value ccamr_check_lua(ccamr::State&, std::span<const ccamr::Value> args,
                                     ccamr::Span where) {
    if (args.size() != 1 || !args[0].as_string())
        ccamr::raise(ccamr::ErrorKind::invalid_argument, where, "mlvm_check_lua expects one string");
    try {
        check_lua(*args[0].as_string());
        return ccamr::Value(true);
    } catch (const std::exception& e) {
        ccamr::raise(ccamr::ErrorKind::runtime, where, e.what());
    }
}

// Returns false on a duplicate registration.
inline bool install_ccamr(ccamr::State& state) {
    return state.register_function("mlvm_check_lua", &ccamr_check_lua);
}
}
