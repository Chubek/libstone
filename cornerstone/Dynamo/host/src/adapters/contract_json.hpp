#pragma once

#include "../json_integer.hpp"

#include <stdexcept>

namespace dynamo::adapter {

// Keep the legacy exception type and diagnostic prefix at the facet API.
inline Json::Value read_contract_json(std::string_view text, std::string_view diagnostic)
{
    try {
        return dynamo::detail::json_document(text, "contract");
    } catch (const InputRejected &error) {
        throw std::runtime_error(std::string(diagnostic) + error.what());
    }
}

inline std::size_t contract_number(const Json::Value &value, std::string_view source,
                                   std::size_t maximum, std::string_view field)
{
    const auto number = dynamo::detail::json_integer(value, source);
    if (!number || *number < 0 || static_cast<std::uint64_t>(*number) > maximum)
        throw std::runtime_error(std::string(field) + " must be a JSON integer between 0 and " +
                                 std::to_string(maximum));
    return static_cast<std::size_t>(*number);
}

} // namespace dynamo::adapter
