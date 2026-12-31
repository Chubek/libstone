// config.h — Configuration loading from TOML files
#ifndef DOMHTTP_CONFIG_H
#define DOMHTTP_CONFIG_H

#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace domhttp {

struct ServerConfig {
    std::string address = "0.0.0.0";
    uint16_t port = 8080;
    size_t threads = 4;
    size_t max_request_size = 64 * 1024 * 1024; // 64MB
    int connection_timeout = 30; // seconds
};

struct TlsConfig {
    bool enabled = false;
    std::string cert_file;
    std::string key_file;
};

struct ProgramsConfig {
    std::string default_runtime = "lua";
    std::string directory = "./programs";
};

struct LoggingConfig {
    std::string level = "info";
    std::string file;
};

struct StaticFilesConfig {
    bool enabled = true;
    std::string root = "./public";
    std::string index = "index.html";
    bool enable_compression = true;
    std::string cache_control = "public, max-age=3600";
    std::string template_directory = "./templates";
};

struct WebsiteConfig {
    std::string name;
    std::string host;
    StaticFilesConfig static_files;
    std::unordered_map<int, std::string> error_pages;

    static std::optional<WebsiteConfig> from_file(std::string_view path);
};

struct DomHttpConfig {
    ServerConfig server;
    TlsConfig tls;
    ProgramsConfig programs;
    LoggingConfig logging;
    StaticFilesConfig static_files;
    std::string websites_directory = "./websites";
    std::vector<WebsiteConfig> websites;

    static std::optional<DomHttpConfig> from_file(std::string_view path);
};

} // namespace domhttp

#endif
