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
#include <optional>
#include <variant>
#include "domhttp/request.h"
#include "domhttp/response.h"

namespace domhttp {

using HandlerFunc = std::function<Response(const Request&)>;
using MiddlewareFunc = std::function<std::optional<Response>(const Request&)>;
using NextFunc = std::function<std::optional<Response>(const Request&)>;
using AroundMiddlewareFunc =
    std::function<std::optional<Response>(const Request&, const NextFunc&)>;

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

    // Both middleware forms run in registration order. A pre-handler that
    // returns nullopt continues dispatch; around middleware can call next
    // synchronously, inspect its result (nullopt on a miss), or short-circuit.
    // Do not retain next beyond the middleware call.
    void use(MiddlewareFunc middleware);
    void around(AroundMiddlewareFunc middleware);

    // Mount a snapshot of a child router under a literal absolute path prefix.
    // A trailing slash on the prefix is optional. The child sees the remaining
    // path ("/" at the mount point); a miss continues with the next entry.
    // Routes and mounts are tried in registration order.
    void mount(std::string_view prefix, Router child);

    void addRoute(std::string_view pattern, std::string_view method, HandlerFunc handler) {
        add(pattern, method, std::move(handler));
    }

    // Finish registration before dispatching. Concurrent dispatch requires
    // thread-safe callbacks.
    std::optional<Response> dispatch(const Request& req) const;

private:
    struct CompiledRoute {
        Route route;
        // Keep RE2 out of the public header.
        std::shared_ptr<const void> safe_pattern;
    };

    struct Mount {
        std::string prefix;
        std::shared_ptr<const Router> child;
    };

    std::optional<Response> dispatch_from(const Request& req, size_t middleware_index) const;
    std::optional<Response> dispatch_entries(const Request& req) const;

    std::vector<std::variant<CompiledRoute, Mount>> entries_;
    std::vector<AroundMiddlewareFunc> middlewares_;
};

} // namespace domhttp

#endif
