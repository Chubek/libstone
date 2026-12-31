// response.cpp
#include "domhttp/response.h"

namespace domhttp {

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
