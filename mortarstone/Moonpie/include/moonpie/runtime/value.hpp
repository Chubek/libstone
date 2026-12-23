#pragma once

#include <memory>
#include <string>
#include <variant>
#include <stdexcept>

namespace moonpie::runtime {

// Forward declarations
class LuaTable;
class LuaFunction;

// Lua Value - represents any Lua value at runtime
struct LuaValue {
    enum class Type {
        Nil,
        Boolean,
        Number,
        String,
        Table,
        Function
    };

    using Storage = std::variant<
        std::monostate,                    // Nil
        bool,                              // Boolean
        double,                            // Number
        std::string,                       // String
        std::shared_ptr<LuaTable>,        // Table
        std::shared_ptr<LuaFunction>      // Function
    >;

    // Factory methods
    static LuaValue make_nil() {
        return LuaValue{Type::Nil, std::monostate{}};
    }

    static LuaValue make_boolean(bool value) {
        return LuaValue{Type::Boolean, value};
    }

    static LuaValue make_number(double value) {
        return LuaValue{Type::Number, value};
    }

    static LuaValue make_string(std::string value) {
        return LuaValue{Type::String, std::move(value)};
    }

    static LuaValue make_table(std::shared_ptr<LuaTable> value) {
        return LuaValue{Type::Table, std::move(value)};
    }

    static LuaValue make_function(std::shared_ptr<LuaFunction> value) {
        return LuaValue{Type::Function, std::move(value)};
    }

    // Type checks
    [[nodiscard]] bool is_nil() const { return type == Type::Nil; }
    [[nodiscard]] bool is_boolean() const { return type == Type::Boolean; }
    [[nodiscard]] bool is_number() const { return type == Type::Number; }
    [[nodiscard]] bool is_string() const { return type == Type::String; }
    [[nodiscard]] bool is_table() const { return type == Type::Table; }
    [[nodiscard]] bool is_function() const { return type == Type::Function; }
    [[nodiscard]] bool is_callable() const { return type == Type::Function; }

    // Accessors
    [[nodiscard]] double as_number() const {
        if (type != Type::Number) {
            throw std::runtime_error("LuaValue is not a number");
        }
        return std::get<double>(storage);
    }

    [[nodiscard]] const std::string& as_string() const {
        if (type != Type::String) {
            throw std::runtime_error("LuaValue is not a string");
        }
        return std::get<std::string>(storage);
    }

    [[nodiscard]] bool as_boolean() const {
        if (type != Type::Boolean) {
            throw std::runtime_error("LuaValue is not a boolean");
        }
        return std::get<bool>(storage);
    }

    [[nodiscard]] std::shared_ptr<LuaTable> as_table() const {
        if (type != Type::Table) {
            throw std::runtime_error("LuaValue is not a table");
        }
        return std::get<std::shared_ptr<LuaTable>>(storage);
    }

    [[nodiscard]] std::shared_ptr<LuaFunction> as_function() const {
        if (type != Type::Function) {
            throw std::runtime_error("LuaValue is not a function");
        }
        return std::get<std::shared_ptr<LuaFunction>>(storage);
    }

    // Lua truthiness: only nil and false are falsy
    [[nodiscard]] bool truthy() const {
        if (type == Type::Nil) {
            return false;
        }
        if (type == Type::Boolean) {
            return std::get<bool>(storage);
        }
        return true;
    }

    // Type name for error messages
    [[nodiscard]] const char* type_name() const {
        switch (type) {
            case Type::Nil: return "nil";
            case Type::Boolean: return "boolean";
            case Type::Number: return "number";
            case Type::String: return "string";
            case Type::Table: return "table";
            case Type::Function: return "function";
        }
        return "unknown";
    }

    Type type {Type::Nil};
    Storage storage {};
};

} // namespace moonpie::runtime
