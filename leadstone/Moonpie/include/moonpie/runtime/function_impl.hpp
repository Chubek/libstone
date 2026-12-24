#pragma once

#include "value.hpp"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace moonpie::runtime {

// Forward declarations
class Environment;
struct ASTNode;

// Lua Function representation
class LuaFunction {
public:
    // Native C++ function signature
    using NativeFunction = std::function<std::vector<LuaValue>(const std::vector<LuaValue>&)>;

    // Lua function data (AST-based)
    struct LuaFunctionData {
        std::vector<std::string> parameters;
        const ASTNode* body;
        std::shared_ptr<Environment> closure_env;
        bool is_vararg;
    };

private:
    LuaFunction() = default;

public:
    // Create native function
    static std::shared_ptr<LuaFunction> make_native(NativeFunction func) {
        auto fn = std::shared_ptr<LuaFunction>(new LuaFunction());
        fn->native_func_ = std::move(func);
        fn->is_native_ = true;
        return fn;
    }

    // Create Lua function
    static std::shared_ptr<LuaFunction> make_lua(
        std::vector<std::string> params,
        const ASTNode* body,
        std::shared_ptr<Environment> closure_env,
        bool is_vararg = false
    ) {
        auto fn = std::shared_ptr<LuaFunction>(new LuaFunction());
        fn->lua_func_ = LuaFunctionData{
            std::move(params),
            body,
            std::move(closure_env),
            is_vararg
        };
        fn->is_native_ = false;
        return fn;
    }

    [[nodiscard]] bool is_native() const { return is_native_; }
    [[nodiscard]] const NativeFunction& native() const { return native_func_; }
    [[nodiscard]] const LuaFunctionData& lua() const { return lua_func_; }

    bool is_native_ = false;
    NativeFunction native_func_;
    LuaFunctionData lua_func_;
};

} // namespace moonpie::runtime
