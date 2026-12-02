#pragma once

#include <json/json.h>

#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace dynamo::detail {

// JsonCpp accepts integral doubles in isInt64() and can parse leading-zero
// integers. Validate the original spelling as well as the represented type.
inline std::optional<std::int64_t> json_integer(const Json::Value &value, std::string_view source) {
    if (value.type() != Json::intValue && value.type() != Json::uintValue)
        return std::nullopt;
    const auto start = static_cast<std::size_t>(value.getOffsetStart());
    const auto limit = static_cast<std::size_t>(value.getOffsetLimit());
    const auto token = source.substr(start, limit - start);
    auto digits = token;
    if (digits.starts_with('-'))
        digits.remove_prefix(1);
    std::int64_t integer = 0;
    const auto end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, integer);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        (digits.size() > 1 && digits.front() == '0'))
        return std::nullopt;
    return integer;
}

} // namespace dynamo::detail
