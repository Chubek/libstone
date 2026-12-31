// response.cpp
#include "domhttp/response.h"
#include "header_name.h"

#include <utility>

namespace domhttp {

std::optional<std::string_view> Response::header(std::string_view name) const {
    for (const auto& [key, value] : headers) {
        if (detail::header_name_equal(key, name)) return value;
    }
    return std::nullopt;
}

void Response::set_header(std::string name, std::string value) {
    const auto header = headers.insert_or_assign(std::move(name), std::move(value)).first;
    for (auto it = headers.begin(); it != headers.end();) {
        if (it != header && detail::header_name_equal(it->first, header->first)) {
            it = headers.erase(it);
        } else {
            ++it;
        }
    }
}

Response Response::ok(std::string body, std::string content_type) {
    Response res;
    res.status = 200;
    res.body = std::move(body);
    res.headers["Content-Type"] = std::move(content_type);
    return res;
}

Response Response::json(std::string body) {
    return ok(std::move(body), "application/json");
}

Response Response::html(std::string body) {
    return ok(std::move(body), "text/html; charset=utf-8");
}

Response Response::text(std::string body) {
    return ok(std::move(body), "text/plain; charset=utf-8");
}

Response Response::error(int status, std::string message) {
    Response res;
    res.status = status;
    res.body = std::move(message);
    res.headers["Content-Type"] = "text/plain; charset=utf-8";
    return res;
}

Response Response::redirect(std::string location, int status) {
    Response res;
    res.status = status;
    res.headers["Location"] = std::move(location);
    return res;
}

Response Response::not_found(std::string message) {
    return error(404, std::move(message));
}

Response Response::no_content() {
    Response res;
    res.status = 204;
    return res;
}

Response Response::method_not_allowed(std::string message) {
    return error(405, std::move(message));
}

} // namespace domhttp
