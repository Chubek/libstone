#include <domhttp/domhttp.h>

int main() {
    domhttp::DomHttpConfig config;
    config.programs.directory.clear();
    config.websites_directory.clear();
    domhttp::DomHTTP server(config);
    server.get("/hello", [](const domhttp::Request&) {
        return domhttp::Response::text("hello");
    });
    domhttp::Request request;
    request.method = "GET";
    request.path = "/hello";
    const auto response = server.dispatch(request);
    return response.status == 200 && response.body == "hello" ? 0 : 1;
}
