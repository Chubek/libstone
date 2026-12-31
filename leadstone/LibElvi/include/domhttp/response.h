// response.h — HTTP response builder
#ifndef DOMHTTP_RESPONSE_H
#define DOMHTTP_RESPONSE_H

#include <string>
#include <unordered_map>
#include <cstdint>

namespace domhttp {

struct Response {
    int status = 200;
    std::string body;
    std::unordered_map<std::string, std::string> headers;

    static Response ok(std::string body, std::string content_type = "text/plain");
    static Response json(std::string body);
    static Response html(std::string body);
    static Response text(std::string body);
    static Response error(int status, std::string message);
    static Response redirect(std::string location, int status = 302);
    static Response not_found(std::string message = "Not Found");
    static Response no_content();
    static Response method_not_allowed(std::string message = "Method Not Allowed");
};

} // namespace domhttp

#endif
