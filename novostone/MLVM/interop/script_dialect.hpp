#pragma once

#include "../dialect/registry.hpp"

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mlvm::interop::script_detail {
[[noreturn]] inline void invalid(std::string_view path, std::string_view expected) {
    throw std::invalid_argument(std::string(path) + ": " + std::string(expected));
}

inline std::string element(std::string_view path, std::size_t index) {
    return std::string(path) + "[" + std::to_string(index + 1) + "]";
}

inline std::string checked_text(std::string_view text, std::string_view path) {
    if (text.find('\0') != text.npos) invalid(path, "string contains NUL");
    return std::string(text);
}

inline std::size_t checked_count(std::int64_t count, std::string_view path) {
    if (count < 0 || static_cast<std::uint64_t>(count) > std::numeric_limits<std::size_t>::max())
        invalid(path, "expected a nonnegative integer representable as size_t");
    return static_cast<std::size_t>(count);
}

// Both script formats use {namespace, operations}; each operation has a
// qualified name and an effects list. Optional operand and result type lists
// default to empty, and optional region and successor counts default to zero.
// The caller passes the decoded schema to dialect::Registry::add for validation
// and registration.
template <typename Reader>
dialect::DialectSchema read_dialect(Reader reader, const typename Reader::Value& root) {
    using Value = typename Reader::Value;
    using Fields = std::map<std::string, Value, std::less<>>;
    auto read_fields = [&](const Value& input, std::string_view path,
                           std::initializer_list<std::string_view> allowed) {
        Fields fields;
        reader.fields(input, path, [&](std::string key, Value value) {
            std::string field_path = std::string(path) + "." + key;
            for (auto field : allowed) {
                if (field == key) {
                    if (!fields.emplace(std::move(key), std::move(value)).second)
                        invalid(field_path, "duplicate field");
                    return;
                }
            }
            invalid(field_path, "unknown field");
        });
        return fields;
    };
    auto required = [](const Fields& fields, std::string_view key, std::string_view path)
        -> const Value& {
        auto it = fields.find(key);
        if (it == fields.end()) invalid(path, "missing required field");
        return it->second;
    };
    auto strings = [&](const Value& input, std::string_view path) {
        std::vector<std::string> result;
        reader.list(input, path, [&](const Value& item, std::size_t index) {
            result.push_back(reader.text(item, element(path, index)));
        });
        return result;
    };

    auto fields = read_fields(root, "dialect", {"namespace", "operations"});
    dialect::DialectSchema descriptor;
    descriptor.namespace_name =
        reader.text(required(fields, "namespace", "dialect.namespace"), "dialect.namespace");
    reader.list(required(fields, "operations", "dialect.operations"), "dialect.operations",
                [&](const Value& input, std::size_t index) {
        const auto path = element("dialect.operations", index);
        auto op = read_fields(input, path, {"name", "operands", "results", "regions",
                                            "successors", "effects"});
        const auto name_path = path + ".name";
        const auto effects_path = path + ".effects";
        dialect::OperationSchema operation;
        operation.name = reader.text(required(op, "name", name_path), name_path);
        operation.effects = strings(required(op, "effects", effects_path), effects_path);
        if (auto it = op.find("operands"); it != op.end())
            operation.operands = strings(it->second, path + ".operands");
        if (auto it = op.find("results"); it != op.end())
            operation.results = strings(it->second, path + ".results");
        if (auto it = op.find("regions"); it != op.end())
            operation.regions = reader.count(it->second, path + ".regions");
        if (auto it = op.find("successors"); it != op.end())
            operation.successors = reader.count(it->second, path + ".successors");
        descriptor.operations.push_back(std::move(operation));
    });
    return descriptor;
}
} // namespace mlvm::interop::script_detail
