#include <domhttp/domhttp.h>
#ifdef LIBELVI_HAS_EXTENS1BL
#include <domhttp/extens1bl_runtime.h>
#endif

#include <httplib.h>
#include <chrono>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class Serving {
public:
    explicit Serving(domhttp::DomHTTP& app)
        : app_(app), thread_([this] {
            try { success_ = app_.serve(); }
            catch (...) { error_ = std::current_exception(); }
        }) {}

    ~Serving() {
        app_.stop();
        if (thread_.joinable()) thread_.join();
    }

    uint16_t wait_for_port() const {
        using namespace std::chrono_literals;
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        do {
            if (const auto port = app_.bound_port()) return port;
            std::this_thread::sleep_for(5ms);
        } while (std::chrono::steady_clock::now() < deadline);
        throw std::runtime_error("server did not bind");
    }

    void stop() {
        app_.stop();
        thread_.join();
        if (error_) std::rethrow_exception(error_);
        check(success_ && !app_.is_running() && !app_.bound_port(), "server did not stop cleanly");
    }

private:
    domhttp::DomHTTP& app_;
    bool success_ = false;
    std::exception_ptr error_;
    std::thread thread_;
};

} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected programs directory");
    domhttp::DomHttpConfig config;
    config.server.address = "127.0.0.1";
    config.server.port = 0;
    config.server.connection_timeout = 2;
    config.programs.directory = argv[1];
    config.websites_directory.clear();
    config.static_files.enabled = false;
    domhttp::DomHTTP app(config);
    domhttp::Router api;
    api.get("/hello/:name", [](const domhttp::Request& request) {
        std::string greeting(request.param("name").value_or(""));
        greeting += request.query("suffix").value_or("");
        return domhttp::Response::text(greeting);
    });
    api.post("/echo", [](const domhttp::Request& request) {
        return domhttp::Response::ok(request.body, "application/octet-stream");
    });
    app.router().mount("/api", std::move(api));

    Serving running(app);
    httplib::Client client("127.0.0.1", running.wait_for_port());
    client.set_connection_timeout(2);
    client.set_read_timeout(2);
    auto greeting = client.Get("/api/hello/Ada?suffix=%21");
    check(greeting && greeting->status == 200 && greeting->body == "Ada!", "mounted route");
    auto head = client.Head("/api/hello/Ada");
    check(head && head->status == 200 && head->body.empty() &&
          head->get_header_value("Content-Length") == "3", "HEAD response");
    const std::string binary("a\0b", 3);
    auto echo = client.Post("/api/echo", binary, "application/octet-stream");
    check(echo && echo->status == 200 && echo->body == binary, "binary POST body");
    auto missing = client.Get("/absent");
    check(missing && missing->status == 404, "missing route");
#ifdef LIBELVI_HAS_EXTENS1BL
    for (auto language : {domhttp::Extens1blLanguage::ccamr, domhttp::Extens1blLanguage::lazuli,
                          domhttp::Extens1blLanguage::xtl}) {
        domhttp::Extens1blRuntime runtime(language);
        if (!runtime.available()) continue;
        const auto response = client.Get("/hello-" + runtime.name() + "?name=Ada");
        check(response && response->status == 200 && response->body.find("Ada") != std::string::npos,
              "autodiscovered Extens1bl program");
    }
#endif
    running.stop();
    Serving again(app);
    check(again.wait_for_port() != 0, "could not restart");
    again.stop();
} catch (const std::exception& error) {
    std::cerr << "LibElvi HTTP test: " << error.what() << '\n';
    return 1;
}
