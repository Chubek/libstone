// request.cpp
#include "domhttp/request.h"
#include <cctype>

namespace domhttp {

namespace {

bool equal_fold(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (size_t i = 0; i < lhs.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
            std::tolower(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

template <typename Map>
std::optional<std::string_view> find_folded(const Map& map, std::string_view key) {
    for (const auto& [stored_key, value] : map) {
        if (equal_fold(stored_key, key)) return value;
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string_view> Request::header(std::string_view name) const {
    return find_folded(headers, name);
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
