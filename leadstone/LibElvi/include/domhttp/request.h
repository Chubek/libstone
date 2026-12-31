// request.h — HTTP request abstraction
#ifndef DOMHTTP_REQUEST_H
#define DOMHTTP_REQUEST_H

#include <string>
#include <string_view>
#include <unordered_map>
#include <optional>
#include <cstdint>

namespace domhttp {

struct Request {
    std::string method;
    std::string path;
    std::string body;
    std::unordered_map<std::string, std::string> headers;
    std::unordered_map<std::string, std::string> query_params;
    std::unordered_map<std::string, std::string> route_params;
    std::string remote_addr;
    uint16_t remote_port = 0;

    std::optional<std::string_view> header(std::string_view name) const;
    std::optional<std::string_view> query(std::string_view key) const;
    std::optional<std::string_view> param(std::string_view key) const;
};

} // namespace domhttp

#endif
