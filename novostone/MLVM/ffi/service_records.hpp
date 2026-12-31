#ifndef MLVM_SERVICE_RECORDS_HPP
#define MLVM_SERVICE_RECORDS_HPP

#include "../ir/compiler_detail.hpp"
#include <span>

namespace mlvm::ilkern::detail::records {

using Node = const mlvm_k_value *;
constexpr size_t record_limit = 4096;

inline Node require(Node value, mlvm_k_kind kind, std::string_view label)
{
    if (!value || value->kind != kind)
        throw std::invalid_argument("invalid or missing " + std::string(label));
    return value;
}

inline std::span<const mlvm_k_value *const> sequence(Node value, std::string_view label,
                                                     size_t limit = record_limit)
{
    require(value, MLVM_K_ARRAY, label);
    if (value->as.array.len > limit)
        throw std::invalid_argument(std::string(label) + " exceeds the supported count");
    return {value->as.array.items, value->as.array.len};
}

inline std::string_view name(Node value, std::string_view label)
{
    const auto text_value = text(require(value, MLVM_K_STRING, label));
    if (text_value.empty())
        throw std::invalid_argument(std::string(label) + " must not be empty");
    return text_value;
}

inline long long nonnegative(Node value, std::string_view label)
{
    const auto number = require(value, MLVM_K_INTEGER, label)->as.integer;
    if (number < 0)
        throw std::invalid_argument(std::string(label) + " must be nonnegative");
    return number;
}

inline bool flag(Node value, std::string_view label)
{
    return require(value, MLVM_K_BOOL, label)->as.boolean;
}

inline Value wrap(std::string_view key, Value value)
{
    auto result = object();
    put(result.get(), key, std::move(value));
    return result;
}

} // namespace mlvm::ilkern::detail::records

#endif
