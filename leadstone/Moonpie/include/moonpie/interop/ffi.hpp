#pragma once

#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "../portable/hedley.h"
#include "../runtime/vm.hpp"
#include "../stencils/loader.hpp"

namespace moonpie::interop {

class FFIError : public std::runtime_error {
public:
    explicit FFIError(const std::string& message)
        : std::runtime_error(message) {}
};

class FFIRegistry {
public:
    using Value = runtime::LuaValue;
    using Callback = std::function<Value(const std::vector<Value>&)>;

    void register_function(std::string name, Callback callback) {
        functions_[std::move(name)] = std::move(callback);
    }

    [[nodiscard]] bool contains(std::string_view name) const {
        return functions_.contains(std::string{name});
    }

    [[nodiscard]] std::size_t size() const {
        return functions_.size();
    }

    void attach_stencils(const std::vector<stencils::StencilCode>& stencils) {
        stencil_symbols_.clear();
        stencil_symbols_.reserve(stencils.size());
        for (const auto& stencil : stencils) {
            stencil_symbols_.insert(stencil.symbol_name);
        }
    }

    [[nodiscard]] bool has_stencil(std::string_view symbol_name) const {
        return stencil_symbols_.contains(std::string{symbol_name});
    }

    [[nodiscard]] Value invoke(std::string_view name, const std::vector<Value>& arguments) const {
        auto it = functions_.find(std::string{name});
        if (it == functions_.end()) {
            throw FFIError("unknown ffi function: " + std::string{name});
        }
        return it->second(arguments);
    }

private:
    std::unordered_map<std::string, Callback> functions_;
    std::unordered_set<std::string> stencil_symbols_;
};

inline void register_default_functions(FFIRegistry& registry) {
    registry.register_function("identity", [](const std::vector<runtime::LuaValue>& arguments) {
        if (arguments.empty()) {
            return runtime::LuaValue::make_nil();
        }
        return arguments.front();
    });

    registry.register_function("add_numbers", [](const std::vector<runtime::LuaValue>& arguments) {
        double total = 0.0;
        for (const auto& argument : arguments) {
            total += argument.as_number();
        }
        return runtime::LuaValue::make_number(total);
    });

    registry.register_function("mul_numbers", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (arguments.empty()) {
            return runtime::LuaValue::make_number(0.0);
        }

        double product = 1.0;
        for (const auto& argument : arguments) {
            product *= argument.as_number();
        }

        if (registry.has_stencil("moonpie_stencil_fast_multiply")) {
            return runtime::LuaValue::make_number(product);
        }
        return runtime::LuaValue::make_number(product);
    });

    registry.register_function("curl_get", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (!registry.has_stencil("moonpie_stencil_ffi_lookup")) {
            throw FFIError("curl_get requires ffi lookup stencil support");
        }
        if (arguments.empty()) {
            return runtime::LuaValue::make_nil();
        }
        return runtime::LuaValue::make_string("GET:" + arguments.front().as_string());
    });

    registry.register_function("curl_post", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (!registry.has_stencil("moonpie_stencil_ffi_lookup")) {
            throw FFIError("curl_post requires ffi lookup stencil support");
        }
        if (arguments.size() < 2) {
            throw FFIError("curl_post expects url and payload");
        }
        return runtime::LuaValue::make_string("POST:" + arguments[0].as_string() + ":" + arguments[1].as_string());
    });

    registry.register_function("simdjson_parse", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (!registry.has_stencil("moonpie_stencil_serialize_string")) {
            throw FFIError("simdjson_parse requires serialization stencil support");
        }
        if (arguments.empty()) {
            return runtime::LuaValue::make_nil();
        }
        return runtime::LuaValue::make_string(arguments.front().as_string());
    });

    registry.register_function("simdjson_stringify", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (!registry.has_stencil("moonpie_stencil_serialize_string")) {
            throw FFIError("simdjson_stringify requires serialization stencil support");
        }
        if (arguments.empty()) {
            return runtime::LuaValue::make_string("nil");
        }

        const auto& value = arguments.front();
        switch (value.type) {
        case runtime::LuaValue::Type::Nil:
            return runtime::LuaValue::make_string("null");
        case runtime::LuaValue::Type::Boolean:
            return runtime::LuaValue::make_string(value.as_boolean() ? "true" : "false");
        case runtime::LuaValue::Type::Number: {
            std::ostringstream stream;
            stream << value.as_number();
            return runtime::LuaValue::make_string(stream.str());
        }
        case runtime::LuaValue::Type::String:
            return runtime::LuaValue::make_string(value.as_string());
        }
        return runtime::LuaValue::make_string("null");
    });

    registry.register_function("process_run", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (!registry.has_stencil("moonpie_stencil_process_run")) {
            throw FFIError("process_run requires process stencil support");
        }
        if (arguments.size() < 2) {
            throw FFIError("process_run expects command and input");
        }
        return runtime::LuaValue::make_string(arguments[1].as_string());
    });

    registry.register_function("syscall_passthrough", [&registry](const std::vector<runtime::LuaValue>& arguments) {
        if (!registry.has_stencil("moonpie_stencil_syscall_passthrough")) {
            throw FFIError("syscall_passthrough requires syscall stencil support");
        }
        double total = 0.0;
        for (const auto& argument : arguments) {
            total += argument.as_number();
        }
        return runtime::LuaValue::make_number(total);
    });
}

template<typename T>
HEDLEY_ALWAYS_INLINE
void register_type(FFIRegistry&, std::string_view = {}) {}

template<typename Enum>
HEDLEY_ALWAYS_INLINE
const char* enum_name(Enum) {
    return "unsupported-enum";
}

} // namespace moonpie::interop
