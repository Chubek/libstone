// config.cpp — TOML configuration loading
#include "domhttp/config.h"
#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>
#include <spdlog/spdlog.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace domhttp {

namespace {

bool is_valid_status_code(int code) {
    return code >= 400 && code <= 599;
}

bool is_safe_relative_path(std::string_view value) {
    const std::filesystem::path path(value);
    if (value.empty() || path.is_absolute()) return false;
    for (const auto& component : path) {
        if (component == "..") return false;
    }
    return true;
}

bool validate_static_files(const StaticFilesConfig& files) {
    if (!files.enabled) return true;
    if (files.root.empty() || !is_safe_relative_path(files.index)) {
        spdlog::error("Static files require a root and safe relative index path");
        return false;
    }
    return true;
}

bool validate_website(const WebsiteConfig& website) {
    if (!validate_static_files(website.static_files)) return false;
    for (const auto& [code, path] : website.error_pages) {
        if (!is_valid_status_code(code) || !is_safe_relative_path(path)) {
            spdlog::error("Website error pages require 4xx/5xx codes and relative paths");
            return false;
        }
    }
    return true;
}

bool validate_config(const DomHttpConfig& config) {
    if (config.server.address.empty() || config.server.max_request_size == 0 ||
        config.server.connection_timeout <= 0) {
        spdlog::error("Invalid server address, request size, or connection timeout");
        return false;
    }
    if (config.tls.enabled &&
        (config.tls.cert_file.empty() || config.tls.key_file.empty())) {
        spdlog::error("TLS requires both certificate and private key files");
        return false;
    }
    if (!validate_static_files(config.static_files)) return false;
    for (const auto& website : config.websites) {
        if (!validate_website(website)) return false;
    }
    return true;
}

template <typename T>
void assign_if_present(const toml::table& tbl, const char* key, T& out) {
    if (auto* node = tbl.get(key)) {
        if (auto value = node->value<T>()) {
            out = *value;
        }
    }
}

template <typename T>
void assign_if_present(const nlohmann::json& object, const char* key, T& out) {
    if (object.is_object() && object.contains(key) && !object.at(key).is_null()) {
        try {
            out = object.at(key).get<T>();
        } catch (const nlohmann::json::exception&) {
            spdlog::warn("Ignoring invalid JSON configuration value '{}'", key);
        }
    }
}

template <typename T>
void assign_if_present(const toml::table& tbl, const char* key, std::unordered_map<int, T>& out) {
    if (const auto* node = tbl.get(key)) {
        if (const auto* table = node->as_table()) {
            out.clear();
            for (const auto& [raw_key, value_node] : *table) {
                int code = 0;
                try {
                    code = std::stoi(std::string(raw_key.str()));
                } catch (...) {
                    spdlog::warn("Ignoring invalid HTTP error code '{}'", raw_key.str());
                    continue;
                }
                if (!is_valid_status_code(code)) {
                    spdlog::warn("Ignoring unsupported HTTP error code '{}'", raw_key.str());
                    continue;
                }
                if (auto value = value_node.value<T>()) {
                    out[code] = *value;
                }
            }
        }
    }
}

template <typename T>
void assign_if_present(const nlohmann::json& object, const char* key, std::unordered_map<int, T>& out) {
    if (object.is_object() && object.contains(key) && object.at(key).is_object()) {
        out.clear();
        for (const auto& [raw_key, raw_value] : object.at(key).items()) {
            try {
                const int code = std::stoi(raw_key);
                if (!is_valid_status_code(code)) {
                    throw std::invalid_argument("unsupported HTTP error code");
                }
                out[code] = raw_value.get<T>();
            } catch (const std::exception&) {
                spdlog::warn("Ignoring invalid HTTP error mapping '{}'", raw_key);
            }
        }
    }
}

void load_static_files(const toml::table& tbl, StaticFilesConfig& out) {
    assign_if_present(tbl, "enabled", out.enabled);
    assign_if_present(tbl, "root", out.root);
    assign_if_present(tbl, "index", out.index);
    assign_if_present(tbl, "enable_compression", out.enable_compression);
    assign_if_present(tbl, "cache_control", out.cache_control);
    assign_if_present(tbl, "template_directory", out.template_directory);
}

void load_static_files(const nlohmann::json& object, StaticFilesConfig& out) {
    assign_if_present(object, "enabled", out.enabled);
    assign_if_present(object, "root", out.root);
    assign_if_present(object, "index", out.index);
    assign_if_present(object, "enable_compression", out.enable_compression);
    assign_if_present(object, "cache_control", out.cache_control);
    assign_if_present(object, "template_directory", out.template_directory);
}

void load_website(const toml::table& tbl, WebsiteConfig& out) {
    assign_if_present(tbl, "name", out.name);
    assign_if_present(tbl, "host", out.host);
    if (const auto* site_tbl = tbl["static_files"].as_table()) {
        load_static_files(*site_tbl, out.static_files);
    }
    assign_if_present(tbl, "error_pages", out.error_pages);
}

void load_website(const nlohmann::json& object, WebsiteConfig& out) {
    assign_if_present(object, "name", out.name);
    assign_if_present(object, "host", out.host);
    if (object.is_object() && object.contains("static_files") && object.at("static_files").is_object()) {
        load_static_files(object.at("static_files"), out.static_files);
    }
    assign_if_present(object, "error_pages", out.error_pages);
}

} // namespace

std::optional<DomHttpConfig> DomHttpConfig::from_file(std::string_view path) {
    try {
        DomHttpConfig cfg;
        if (std::filesystem::path(path).extension() == ".json") {
            std::ifstream file{std::string(path)};
            if (!file) {
                spdlog::error("Failed to open configuration '{}'", path);
                return std::nullopt;
            }
            nlohmann::json root;
            file >> root;

            const auto server = root.value("server", nlohmann::json::object());
            assign_if_present(server, "address", cfg.server.address);
            assign_if_present(server, "port", cfg.server.port);
            assign_if_present(server, "threads", cfg.server.threads);
            assign_if_present(server, "max_request_size", cfg.server.max_request_size);
            assign_if_present(server, "connection_timeout", cfg.server.connection_timeout);

            const auto tls = root.value("tls", nlohmann::json::object());
            assign_if_present(tls, "enabled", cfg.tls.enabled);
            assign_if_present(tls, "cert", cfg.tls.cert_file);
            assign_if_present(tls, "key", cfg.tls.key_file);

            const auto programs = root.value("programs", nlohmann::json::object());
            assign_if_present(programs, "runtime", cfg.programs.default_runtime);
            assign_if_present(programs, "directory", cfg.programs.directory);

            const auto logging = root.value("logging", nlohmann::json::object());
            assign_if_present(logging, "level", cfg.logging.level);
            assign_if_present(logging, "file", cfg.logging.file);

            assign_if_present(root, "websites_directory", cfg.websites_directory);

            const auto static_files = root.value("static_files", nlohmann::json::object());
            load_static_files(static_files, cfg.static_files);

            if (root.contains("websites") && root.at("websites").is_array()) {
                cfg.websites.clear();
                for (const auto& item : root.at("websites")) {
                    if (!item.is_object()) continue;
                    WebsiteConfig website;
                    load_website(item, website);
                    cfg.websites.push_back(std::move(website));
                }
            }
        } else {
            toml::table tbl = toml::parse_file(std::string(path));

            if (auto* server = tbl["server"].as_table()) {
                assign_if_present(*server, "address", cfg.server.address);
                assign_if_present(*server, "port", cfg.server.port);
                assign_if_present(*server, "threads", cfg.server.threads);
                assign_if_present(*server, "max_request_size", cfg.server.max_request_size);
                assign_if_present(*server, "connection_timeout", cfg.server.connection_timeout);
            }

            if (auto* tls = tbl["tls"].as_table()) {
                assign_if_present(*tls, "enabled", cfg.tls.enabled);
                assign_if_present(*tls, "cert", cfg.tls.cert_file);
                assign_if_present(*tls, "key", cfg.tls.key_file);
            }

            if (auto* programs = tbl["programs"].as_table()) {
                assign_if_present(*programs, "runtime", cfg.programs.default_runtime);
                assign_if_present(*programs, "directory", cfg.programs.directory);
            }

            if (auto* logging = tbl["logging"].as_table()) {
                assign_if_present(*logging, "level", cfg.logging.level);
                assign_if_present(*logging, "file", cfg.logging.file);
            }

            assign_if_present(tbl, "websites_directory", cfg.websites_directory);

            if (auto* sf = tbl["static_files"].as_table()) {
                load_static_files(*sf, cfg.static_files);
            }

            if (auto* websites = tbl["websites"].as_array()) {
                cfg.websites.clear();
                for (const auto& item : *websites) {
                    if (const auto* site = item.as_table()) {
                        WebsiteConfig website;
                        load_website(*site, website);
                        cfg.websites.push_back(std::move(website));
                    }
                }
            }
        }

        if (!validate_config(cfg)) return std::nullopt;
        if (cfg.server.threads == 0) {
            spdlog::warn("Server thread count was zero; using one worker");
            cfg.server.threads = 1;
        }
        spdlog::info("Loaded configuration from {}", path);
        return cfg;
    } catch (const toml::parse_error& e) {
        spdlog::error("Failed to parse config '{}': {}", path, e.what());
        return std::nullopt;
    } catch (const nlohmann::json::exception& e) {
        spdlog::error("Failed to parse config '{}': {}", path, e.what());
        return std::nullopt;
    }
}

std::optional<WebsiteConfig> WebsiteConfig::from_file(std::string_view path) {
    try {
        WebsiteConfig cfg;
        if (std::filesystem::path(path).extension() == ".json") {
            std::ifstream file{std::string(path)};
            if (!file) {
                spdlog::error("Failed to open website manifest '{}'", path);
                return std::nullopt;
            }
            nlohmann::json root;
            file >> root;
            load_website(root, cfg);
        } else {
            toml::table tbl = toml::parse_file(std::string(path));
            load_website(tbl, cfg);
        }
        if (!validate_website(cfg)) return std::nullopt;
        return cfg;
    } catch (const toml::parse_error& e) {
        spdlog::error("Failed to parse website manifest '{}': {}", path, e.what());
        return std::nullopt;
    } catch (const nlohmann::json::exception& e) {
        spdlog::error("Failed to parse website manifest '{}': {}", path, e.what());
        return std::nullopt;
    }
}

} // namespace domhttp
