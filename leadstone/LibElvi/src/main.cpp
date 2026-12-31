// main.cpp — DomHTTP CLI entry point
#include "domhttp/domhttp.h"
#include <spdlog/spdlog.h>
#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

std::atomic<bool> shutdown_requested{false};
static_assert(std::atomic<bool>::is_always_lock_free);

void request_shutdown(int) {
    shutdown_requested.store(true, std::memory_order_relaxed);
}

template <typename T>
bool parse_integer(std::string_view text, T& value) {
    T parsed{};
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc{} || result.ptr != last) return false;
    value = parsed;
    return true;
}

} // namespace

static void print_usage(const char* prog) {
    std::cout << "Usage: " << prog << " [options]\n"
              << "Options:\n"
              << "  -c, --config FILE    Path to TOML configuration file\n"
              << "  -a, --address ADDR   Bind address (default: 0.0.0.0)\n"
              << "  -p, --port PORT      Port to listen on (default: 8080)\n"
              << "  -t, --threads N      Worker thread count (default: 4)\n"
              << "  -d, --programs DIR   Programs directory (default: ./programs)\n"
              << "  --tls-cert FILE      TLS certificate file\n"
              << "  --tls-key FILE       TLS private key file\n"
              << "  -h, --help           Show this help\n";
}

int main(int argc, char* argv[]) try {
    domhttp::DomHttpConfig config;
    std::string config_path;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "-c" || arg == "--config") {
            if (i + 1 == argc) {
                std::cerr << "Missing configuration file\n";
                return 1;
            }
            config_path = argv[++i];
        }
    }

    if (!config_path.empty()) {
        auto loaded = domhttp::DomHttpConfig::from_file(config_path);
        if (!loaded) {
            spdlog::error("Failed to load configuration from {}", config_path);
            return 1;
        }
        config = std::move(*loaded);
    }

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        }
        if (arg == "-c" || arg == "--config") {
            ++i;
            continue;
        } else if ((arg == "-a" || arg == "--address") && i + 1 < argc) {
            config.server.address = argv[++i];
        } else if (arg == "-p" || arg == "--port") {
            uint16_t port = 0;
            if (i + 1 >= argc || !parse_integer(std::string_view(argv[++i]), port)) {
                std::cerr << "Invalid port\n";
                return 1;
            }
            config.server.port = port;
        } else if (arg == "-t" || arg == "--threads") {
            size_t threads = 0;
            if (i + 1 >= argc || !parse_integer(std::string_view(argv[++i]), threads)) {
                std::cerr << "Invalid thread count\n";
                return 1;
            }
            config.server.threads = threads;
        } else if ((arg == "-d" || arg == "--programs") && i + 1 < argc) {
            config.programs.directory = argv[++i];
        } else if (arg == "--tls-cert" && i + 1 < argc) {
            config.tls.cert_file = argv[++i];
        } else if (arg == "--tls-key" && i + 1 < argc) {
            config.tls.key_file = argv[++i];
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!config.tls.cert_file.empty() && !config.tls.key_file.empty()) {
        config.tls.enabled = true;
    }

    domhttp::DomHTTP server(config);

    // Add a built-in health check route
    server.get("/health", [](const domhttp::Request&) {
        return domhttp::Response::json(R"({"status":"ok"})");
    });

    if (std::signal(SIGINT, request_shutdown) == SIG_ERR ||
        std::signal(SIGTERM, request_shutdown) == SIG_ERR) {
        throw std::runtime_error("unable to install shutdown signal handlers");
    }
    // Keep signal handlers separate from the server and its LibEvt loop.
    std::jthread shutdown([&](std::stop_token done) {
        while (!done.stop_requested()) {
            if (shutdown_requested.load(std::memory_order_relaxed)) server.stop();
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    });

    spdlog::info("DomHTTP v0.1.0 starting...");
    if (!server.serve()) {
        std::cerr << "domhttp: unable to serve " << config.server.address << ':'
                  << config.server.port << '\n';
        return 1;
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << "domhttp: " << error.what() << '\n';
    return 1;
}
