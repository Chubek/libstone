// request.cpp
#include "domhttp/request.h"
#include "header_name.h"

namespace domhttp {

std::optional<std::string_view> Request::header(std::string_view name) const {
    for (const auto& [key, value] : headers) {
        if (detail::header_name_equal(key, name)) return value;
    }
    return std::nullopt;
}

std::optional<std::string_view> Request::query(std::string_view key) const {
    auto it = query_params.find(std::string(key));
    if (it != query_params.end()) return it->second;
    return std::nullopt;
}

std::optional<std::string_view> Request::param(std::string_view key) const {
    auto it = route_params.find(std::string(key));
    if (it != route_params.end()) return it->second;
    return std::nullopt;
}

} // namespace domhttp
