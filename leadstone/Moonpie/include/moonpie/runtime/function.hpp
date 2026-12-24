#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace moonpie::runtime {

// Forward declarations
struct LuaValue;
class Environment;
struct ASTNode;

// Lua Function representation
class LuaFunction {
public:
    // Native C++ function
    using NativeFunction = std::function<std::vector<LuaValue>(const std::vector<LuaValue>&)>;

    // Lua function (AST-based)
    struct LuaFunctionData {
        std::vector<std::string> parameters;
        const ASTNode* body;
        std::shared_ptr<Environment> closure_env;
        bool is_vararg;
    };

    // Create native function
    static std::shared_ptr<LuaFunction> make_native(NativeFunction func);

    // Create Lua function
    static std::shared_ptr<LuaFunction> make_lua(
        std::vector<std::string> params,
        const ASTNode* body,
        std::shared_ptr<Environment> closure_env,
        bool is_vararg = false
    );

    [[nodiscard]] bool is_native() const { return is_native_; }
    [[nodiscard]] const NativeFunction& native() const { return native_func_; }
    [[nodiscard]] const LuaFunctionData& lua() const { return lua_func_; }

private:
    LuaFunction() = default;

    bool is_native_ = false;
    NativeFunction native_func_;
    LuaFunctionData lua_func_;
};

} // namespace moonpie::runtime
