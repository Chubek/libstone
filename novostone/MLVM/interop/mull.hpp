#pragma once

#include "lua_check.hpp"
#include <LibDSL.hpp>

namespace mlvm::interop {
// MuLL's define rejects duplicate globals. No runtime is captured by callback.
inline void install_mull(mull::Runtime& runtime) {
    runtime.define("MLVM", mull::Value(mull::Value::Object{
        {"CheckLua", mull::Value(mull::Value::Native([](const mull::Value::List& args) {
            if (args.size() != 1) throw mull::Error("MLVM:CheckLua expects one string");
            try {
                check_lua(args[0].string());
                return mull::Value(true);
            } catch (const std::exception& e) {
                throw mull::Error(e.what());
            }
        }))}
    }));
}
}
