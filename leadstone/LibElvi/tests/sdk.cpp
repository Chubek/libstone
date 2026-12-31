#include "domhttp/domhttp.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace domhttp;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Request request_for(std::string path, std::string method = "GET") {
    Request request;
    request.method = std::move(method);
    request.path = std::move(path);
    return request;
}

void test_mounts() {
    Router members;
    members.get("/", [](const Request& request) {
        check(request.path == "/", "mount root path");
        return Response::text("members");
    });
    members.get("/:name", [](const Request& request) {
        check(request.path == "/Ada", "child path must omit the mount prefixes");
        check(request.param("name") == "Ada", "capture from mounted route");
        check(request.query("title") == "Dr.", "query survives nested mounts");
        check(request.header("X-Demo") == "example", "headers survive nested mounts");
        check(request.param("existing") == "value", "existing captures survive nested mounts");
        return Response::text("member");
    });

    Router api;
    api.mount("/members", std::move(members));

    Router router;
    router.get("/api/members/first", [](const Request&) { return Response::text("first"); });
    router.mount("/api/", api);
    api.get("/late", [](const Request&) { return Response::text("late"); });
    router.get("/api/**", [](const Request&) { return Response::text("fallback"); });

    auto request = request_for("/api/members/Ada", "head");
    request.query_params["title"] = "Dr.";
    request.headers["x-demo"] = "example";
    request.route_params["existing"] = "value";
    const auto member = router.dispatch(request);
    check(member && member->body == "member", "mounted route wins over later fallback");
    check(request.path == "/api/members/Ada" && !request.param("name"),
          "dispatch must not mutate the caller's request");

    for (const auto* path : {"/api/members", "/api/members/"}) {
        const auto root = router.dispatch(request_for(path));
        check(root && root->body == "members", "both mount-root spellings reach the child");
    }
    const auto first = router.dispatch(request_for("/api/members/first"));
    check(first && first->body == "first", "earlier route wins over a mount");
    const auto fallback = router.dispatch(request_for("/api/late"));
    check(fallback && fallback->body == "fallback", "mounted child is a registration snapshot");
    check(!router.dispatch(request_for("/apis/members")), "mount must match a segment boundary");
    check(!router.dispatch(request_for("/api/members/Ada", "POST")), "methods remain scoped");

    Router root;
    root.mount("/", router);
    check(root.dispatch(request_for("/api/members")).has_value(), "root mount preserves paths");

    bool rejected_relative_prefix = false;
    try {
        root.mount("api", Router{});
    } catch (const std::invalid_argument&) {
        rejected_relative_prefix = true;
    }
    check(rejected_relative_prefix, "mount rejects a relative prefix");
}

void test_middleware() {
    std::vector<std::string> events;
    Router child;
    child.around([&](const Request& request, const NextFunc& next) {
        events.emplace_back("child enter");
        auto forwarded = request;
        forwarded.headers["X-Forwarded-Demo"] = "yes";
        auto result = next(forwarded);
        events.emplace_back("child exit");
        return result;
    });
    child.use([&](const Request& request) -> std::optional<Response> {
        events.emplace_back("child pre-handler");
        if (request.path == "/deny") return Response::error(403, "Denied");
        return std::nullopt;
    });
    child.get("/ok", [&](const Request& request) {
        events.emplace_back("handler");
        check(request.header("x-forwarded-demo") == "yes", "next accepts a forwarded request");
        return Response::text("OK");
    });

    Router router;
    router.around([&](const Request& request, const NextFunc& next) {
        events.emplace_back("outer enter");
        auto result = next(request);
        events.emplace_back("outer exit");
        if (result) result->set_header("X-Example", "outer");
        return result;
    });
    router.mount("/scope", std::move(child));
    router.get("/scope/miss", [](const Request&) { return Response::text("fallback"); });

    const auto accepted = router.dispatch(request_for("/scope/ok"));
    check(accepted && accepted->header("x-example") == "outer", "response post-processing");
    check(events == std::vector<std::string>{"outer enter", "child enter", "child pre-handler",
                                            "handler", "child exit", "outer exit"},
          "middleware wraps the route in registration order");

    events.clear();
    const auto denied = router.dispatch(request_for("/scope/deny"));
    check(denied && denied->status == 403 && denied->header("x-example") == "outer",
          "legacy short-circuit responses pass through outer middleware");
    check(events == std::vector<std::string>{"outer enter", "child enter", "child pre-handler",
                                            "child exit", "outer exit"},
          "short-circuit skips the handler and unwinds middleware");

    events.clear();
    const auto fallback = router.dispatch(request_for("/scope/miss"));
    check(fallback && fallback->body == "fallback", "middleware preserves child misses");

    events.clear();
    check(!router.dispatch(request_for("/elsewhere")), "unhandled request remains a miss");
    check(events == std::vector<std::string>{"outer enter", "outer exit"},
          "a mount's middleware only sees matching paths");
}

void test_response_headers() {
    auto response = Response::text("ok");
    response.headers["content-type"] = "obsolete";
    response.set_header("CONTENT-TYPE", "text/custom");
    check(response.headers.size() == 1 && response.header("Content-Type") == "text/custom",
          "setting a header replaces any case variants");
    check(!response.header("Missing"), "missing response header is distinguishable");
}

void test_embedded_dispatch() {
    DomHttpConfig config;
    config.programs.directory.clear();
    config.websites_directory.clear();
    config.static_files.enabled = false;
    DomHTTP app(config);

    Router api;
    api.get("/health", [](const Request&) { return Response::no_content(); });
    app.router().mount("/api", std::move(api));
    check(app.dispatch(request_for("/api/health")).status == 204, "in-process mounted route");

    app.load_program("embedded", "lua", R"(
        function handle(request)
            return { status = 200, body = request.query.name }
        end
    )");
    auto request = request_for("/embedded");
    request.query_params["name"] = "Ada";
    const auto scripted = app.dispatch(request);
    check(scripted.status == 200 && scripted.body == "Ada", "in-process runtime fallback");
    check(app.dispatch(request_for("/missing")).status == 404, "in-process request miss");
}

} // namespace

int main() {
    try {
        test_mounts();
        test_middleware();
        test_response_headers();
        test_embedded_dispatch();
    } catch (const std::exception& error) {
        std::cerr << "LibElvi SDK test: " << error.what() << '\n';
        return 1;
    }
}
