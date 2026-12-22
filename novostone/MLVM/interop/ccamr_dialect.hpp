#pragma once

#include "script_dialect.hpp"

#include <ccamr/vm.hpp>

namespace mlvm::interop {
namespace script_detail {

struct LuaDialectReader {
    using Value = ccamr::Value;

    static const ccamr::Table& table(const Value& value, std::string_view path) {
        const auto* object = ccamr::as_table_object(value);
        if (!object) invalid(path, "expected a Lua table");
        return object->table;
    }

    static std::string text(const Value& value, std::string_view path) {
        const auto* string = value.as_string();
        if (!string) invalid(path, "expected a Lua string");
        return checked_text(*string, path);
    }

    static std::size_t count(const Value& value, std::string_view path) {
        const auto* integer = value.as_integer();
        if (!integer) invalid(path, "expected a Lua integer");
        return checked_count(*integer, path);
    }

    template <typename Accept>
    static void fields(const Value& input, std::string_view path, Accept accept) {
        const auto& record = table(input, path);
        Value key, value;
        while (record.next(key, key, value))
            accept(text(key, path), value);
    }

    template <typename Accept>
    static void list(const Value& input, std::string_view path, Accept accept) {
        const auto& sequence = table(input, path);
        for (std::size_t index = 0; index < sequence.size(); ++index) {
            auto item = sequence.raw_get_int(static_cast<std::int64_t>(index + 1));
            if (item.is_nil()) invalid(path, "expected a dense Lua sequence");
            accept(item, index);
        }
    }
};
} // namespace script_detail

// Evaluate Lua source with the caller's CCAMR state and copy its first result.
// The result must be a dialect table with a namespace and a sequence of
// operations. Read fields as data; metatables do not supply descriptor values.
// Pass the returned schema to dialect::Registry::add.
inline dialect::DialectSchema load_ccamr_dialect(ccamr::State& state, std::string_view source) {
    if (source.find('\0') != source.npos)
        script_detail::invalid("Lua source", "contains NUL");
    auto result = ccamr::run_retained(state, source);
    return script_detail::read_dialect(script_detail::LuaDialectReader{}, result.value());
}

} // namespace mlvm::interop
