#include "domhttp/domhttp.h"

#include <iostream>
#include <string>
#include <string_view>
#include <utility>

int main(int argc, char** argv) {
    domhttp::DomHttpConfig config;
    config.programs.directory.clear();
    config.websites_directory.clear();
    config.static_files.enabled = false;
    domhttp::DomHTTP app(config);

    domhttp::Router greetings;
    greetings.around([](const domhttp::Request& request, const domhttp::NextFunc& next) {
        auto response = next(request);
        if (response) response->set_header("X-Greeting-Version", "1");
        return response;
    });
    greetings.get("/greet/:name", [](const domhttp::Request& request) {
        const auto title = request.query("title").value_or("");
        const auto name = request.param("name").value_or("world");
        std::string body = "Hello, ";
        if (!title.empty()) {
            body.append(title);
            body += ' ';
        }
        body.append(name);
        body += '!';
        return domhttp::Response::text(std::move(body));
    });

    app.router().mount("/api", std::move(greetings));
    if (argc == 2 && std::string_view(argv[1]) == "--listen") {
        app.listen("127.0.0.1", 8080);
        return 0;
    }

    domhttp::Request request;
    request.method = "GET";
    request.path = "/api/greet/Ada";
    request.query_params["title"] = "Dr.";
    const auto response = app.dispatch(request);
    std::cout << response.status << ' ' << response.body << '\n';
    return response.status == 200 ? 0 : 1;
}
