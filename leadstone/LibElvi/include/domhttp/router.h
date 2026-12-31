// router.h — Pattern-based route matching with middleware support
#ifndef DOMHTTP_ROUTER_H
#define DOMHTTP_ROUTER_H

#include <string>
#include <string_view>
#include <vector>
#include <regex>
#include <functional>
#include <utility>
#include <memory>
#include "domhttp/request.h"
#include "domhttp/response.h"

namespace domhttp {

using HandlerFunc = std::function<Response(const Request&)>;
using MiddlewareFunc = std::function<std::optional<Response>(const Request&)>;

struct Route {
    std::regex pattern;
    std::string method;
    HandlerFunc handler;
    std::vector<std::string> param_names;
};

class Router {
public:
    void add(std::string_view pattern, std::string_view method, HandlerFunc handler);
    void get(std::string_view pattern, HandlerFunc handler);
    void post(std::string_view pattern, HandlerFunc handler);
    void put(std::string_view pattern, HandlerFunc handler);
    void patch(std::string_view pattern, HandlerFunc handler);
    void del(std::string_view pattern, HandlerFunc handler);
    void options(std::string_view pattern, HandlerFunc handler);
    void use(MiddlewareFunc middleware);

    void addRoute(std::string_view pattern, std::string_view method, HandlerFunc handler) {
        add(pattern, method, std::move(handler));
    }

    std::optional<Response> dispatch(const Request& req) const;

private:
    static std::pair<std::regex, std::vector<std::string>>
    compile_pattern(std::string_view pattern);
    std::vector<Route> routes_;
    // Opaque storage keeps Router's ABI stable when RE2 is unavailable.
    std::vector<std::shared_ptr<const void>> safe_patterns_;
    std::vector<MiddlewareFunc> middlewares_;
};

} // namespace domhttp

#endif
