// domhttp.h — Programmable HTTP server main class
#ifndef DOMHTTP_DOMHTTP_H
#define DOMHTTP_DOMHTTP_H

#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <cstdint>
#include <utility>
#include "domhttp/router.h"
#include "domhttp/config.h"
#include "domhttp/runtime.h"
#include "domhttp/mime.h"
#include "domhttp/template.h"

namespace domhttp {

class DomHTTP {
public:
    explicit DomHTTP(DomHttpConfig config = {});
    ~DomHTTP();

    void add_route(std::string_view pattern, std::string_view method, HandlerFunc handler);
    void get(std::string_view pattern, HandlerFunc handler);
    void post(std::string_view pattern, HandlerFunc handler);
    void put(std::string_view pattern, HandlerFunc handler);
    void patch(std::string_view pattern, HandlerFunc handler);
    void del(std::string_view pattern, HandlerFunc handler);
    void options(std::string_view pattern, HandlerFunc handler);

    void use(MiddlewareFunc middleware);
    void add_runtime(RuntimePtr runtime);

    // Run the same route, script, static-file and error-page pipeline in process.
    Response dispatch(const Request& request) { return handle_request(request); }

    void load_program(std::string_view name, std::string_view runtime,
                      std::string_view source);
    void load_programs_from_dir(std::string_view dir);

    void enable_tls(std::string_view cert_file, std::string_view key_file);
    void set_thread_count(size_t count);

    void listen();
    void listen(std::string_view address, uint16_t port);
    // Blocks until stopped; returns false on startup or transport failure.
    // Plain HTTP uses LibEvt. HTTPS uses cpp-httplib's TLS server loop.
    bool serve();
    // Thread-safe while serving. Stops accepting new connections and drains
    // active responses. Running application handlers are not interrupted.
    // Join the serving thread before destroying this object or changing config.
    void stop() noexcept;
    bool is_running() const noexcept;
    // Returns the actual listen port (including for port 0), or 0 if inactive.
    uint16_t bound_port() const noexcept;

    // Spec spelling. The snake_case methods remain source-compatible with the
    // original scaffold and these aliases are intentionally thin wrappers.
    void addRoute(std::string_view pattern, std::string_view method, HandlerFunc handler) {
        add_route(pattern, method, std::move(handler));
    }
    void loadProgram(std::string_view name, std::string_view runtime,
                     std::string_view source) {
        load_program(name, runtime, source);
    }
    void enableTLS(std::string_view cert_file, std::string_view key_file) {
        enable_tls(cert_file, key_file);
    }
    void setThreadCount(size_t count) { set_thread_count(count); }

    Router& router() { return router_; }
    TemplateEngine& templates() { return templates_; }

private:
    Response handle_request(const Request& req);
    void serve_static_file(const Request& req, Response& res, const StaticFilesConfig& files);
    const WebsiteConfig* find_website(const Request& req) const;
    bool serve_error_page(const Request& req, Response& res, int status,
                          const StaticFilesConfig& files,
                          const std::unordered_map<int, std::string>& error_pages) const;
    void validate_tls_config() const;

    DomHttpConfig config_;
    Router router_;
    std::vector<RuntimePtr> runtimes_;
    MimeDetector mime_;
    TemplateEngine templates_;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domhttp

#endif
