// domhttpctl.cpp - DomHTTP controller CLI
#include "domhttp/config.h"
#include "program_file.h"

extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <toml++/toml.hpp>
#include <spdlog/spdlog.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

struct ControllerConfig {
    std::string config_path = "domhttp.toml";
    std::string service_name = "domhttp.service";
};

bool copy_path_file(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    if (!dst.parent_path().empty()) {
        fs::create_directories(dst.parent_path(), ec);
    }
    ec.clear();
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
    return !ec;
}

bool write_text_file(const fs::path& path, std::string_view text) {
    std::error_code ec;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), ec);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file << text;
    return static_cast<bool>(file);
}

int run_process(const std::vector<std::string>& argv) {
    if (argv.empty()) return 1;
    std::vector<char*> raw;
    raw.reserve(argv.size() + 1);
    for (const auto& arg : argv) {
        raw.push_back(const_cast<char*>(arg.c_str()));
    }
    raw.push_back(nullptr);

    const pid_t pid = fork();
    if (pid == 0) {
        execvp(raw[0], raw.data());
        _exit(127);
    }
    if (pid < 0) {
        return 1;
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return 1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}

int systemd_control(const ControllerConfig& cfg, std::string_view verb) {
    const std::vector<std::string> args{
        "systemctl",
        std::string(verb),
        cfg.service_name,
    };
    return run_process(args);
}

std::string trim_extension(const fs::path& path) {
    auto stem = path.stem().string();
    return stem;
}

fs::path programs_dir(const domhttp::DomHttpConfig& cfg) {
    return fs::path(cfg.programs.directory);
}

fs::path websites_dir(const domhttp::DomHttpConfig& cfg) {
    return fs::path(cfg.websites_directory);
}

std::string escape_toml(std::string_view value) {
    std::string out = "\"";
    for (char c : value) {
        if (c == '\\' || c == '"') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string render_website_manifest(const domhttp::WebsiteConfig& site) {
    std::ostringstream out;
    out << "name = " << escape_toml(site.name) << '\n';
    out << "host = " << escape_toml(site.host) << '\n';
    out << "\n[static_files]\n";
    out << "enabled = " << (site.static_files.enabled ? "true" : "false") << '\n';
    out << "root = " << escape_toml(site.static_files.root) << '\n';
    out << "index = " << escape_toml(site.static_files.index) << '\n';
    out << "enable_compression = " << (site.static_files.enable_compression ? "true" : "false") << '\n';
    out << "cache_control = " << escape_toml(site.static_files.cache_control) << '\n';
    out << "template_directory = " << escape_toml(site.static_files.template_directory) << '\n';
    if (!site.error_pages.empty()) {
        out << "\n[error_pages]\n";
        for (const auto& [code, file] : site.error_pages) {
            out << code << " = " << escape_toml(file) << '\n';
        }
    }
    return out.str();
}

std::optional<domhttp::WebsiteConfig> load_website_manifest(const fs::path& path) {
    return domhttp::WebsiteConfig::from_file(path.string());
}

void lua_push_request(lua_State* L, std::string_view command, std::string_view name,
                      const std::vector<std::string>& args) {
    lua_newtable(L);
    lua_pushlstring(L, command.data(), command.size());
    lua_setfield(L, -2, "command");
    lua_pushlstring(L, name.data(), name.size());
    lua_setfield(L, -2, "name");
    lua_newtable(L);
    for (size_t i = 0; i < args.size(); ++i) {
        lua_pushlstring(L, args[i].data(), args[i].size());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    lua_setfield(L, -2, "args");
}

int lua_run_hook(const fs::path& hook_path, std::string_view command, std::string_view name,
                 const std::vector<std::string>& args) {
    lua_State* L = luaL_newstate();
    if (!L) return 1;
    luaL_openlibs(L);
    const int load = luaL_loadfile(L, hook_path.c_str());
    if (load != LUA_OK) {
        std::cerr << lua_tostring(L, -1) << "\n";
        lua_close(L);
        return 1;
    }
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        std::cerr << lua_tostring(L, -1) << "\n";
        lua_close(L);
        return 1;
    }
    lua_getglobal(L, "handle");
    if (!lua_isfunction(L, -1)) {
        lua_close(L);
        return 0;
    }
    lua_push_request(L, command, name, args);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        std::cerr << lua_tostring(L, -1) << "\n";
        lua_close(L);
        return 1;
    }
    int exit_code = 0;
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "status");
        if (lua_isinteger(L, -1)) exit_code = static_cast<int>(lua_tointeger(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, -1, "body");
        if (lua_isstring(L, -1)) {
            std::cout << lua_tostring(L, -1) << "\n";
        }
        lua_pop(L, 1);
    }
    lua_close(L);
    return exit_code;
}

std::optional<domhttp::DomHttpConfig> load_controller_config(const ControllerConfig& cfg) {
    return domhttp::DomHttpConfig::from_file(cfg.config_path);
}

int cmd_daemon(const ControllerConfig& cfg, const std::vector<std::string>& args) {
    if (args.empty()) return 1;
    const auto& verb = args[0];
    if (verb == "reset" || verb == "restart") return systemd_control(cfg, "restart");
    if (verb == "kill") return systemd_control(cfg, "kill");
    if (verb == "reload") return systemd_control(cfg, "reload");
    if (verb == "status") return systemd_control(cfg, "status");
    return 1;
}

int cmd_program(const ControllerConfig& cfg, const std::vector<std::string>& args) {
    if (args.empty()) return 1;
    const auto& verb = args[0];
    auto loaded = load_controller_config(cfg);
    if (!loaded) return 1;
    const auto& config = *loaded;
    const fs::path dir = programs_dir(config);

    if (verb == "install") {
        if (args.size() < 3) return 1;
        const auto& name = args[1];
        const fs::path src = args[2];
        if (!fs::exists(src)) return 1;
        auto runtime = domhttp::detail::program_file_runtime(src);
        if (runtime.empty()) runtime = "lua";
        const fs::path dst = dir / (name + "." + std::string(runtime));
        if (!copy_path_file(src, dst)) return 1;
        const fs::path hook_path = dir / (name + ".domhttpctl.lua");
        const fs::path manifest = dir / (name + ".domhttpctl.toml");
        std::ostringstream out;
        out << "name = " << escape_toml(name) << '\n';
        out << "runtime = " << escape_toml(runtime) << '\n';
        out << "source = " << escape_toml(dst.string()) << '\n';
        if (args.size() >= 4) {
            fs::path hook = args[3];
            if (!fs::exists(hook)) return 1;
            if (!copy_path_file(hook, hook_path)) return 1;
            out << "hook = " << escape_toml(hook_path.string()) << '\n';
        }
        if (!write_text_file(manifest, out.str())) return 1;
        return 0;
    }

    if (verb == "hook") {
        if (args.size() < 3) return 1;
        const auto& name = args[1];
        const fs::path manifest = dir / (name + ".domhttpctl.toml");
        if (!fs::exists(manifest)) return 1;
        auto table = toml::parse_file(manifest.string());
        auto hook = table["hook"].value<std::string>();
        if (!hook || hook->empty()) return 0;
        std::vector<std::string> hook_args(args.begin() + 2, args.end());
        return lua_run_hook(*hook, "hook", name, hook_args);
    }

    if (verb == "list") {
        std::error_code ec;
        fs::directory_iterator entries(dir, ec);
        if (ec) return 1;
        for (const auto& entry : entries) {
            if (entry.is_regular_file(ec) && !domhttp::detail::program_file_runtime(entry.path()).empty()) {
                std::cout << trim_extension(entry.path()) << "\n";
            }
        }
        return 0;
    }
    return 1;
}

int cmd_website(const ControllerConfig& cfg, const std::vector<std::string>& args) {
    if (args.empty()) return 1;
    const auto& verb = args[0];
    auto loaded = load_controller_config(cfg);
    if (!loaded) return 1;
    const auto& config = *loaded;
    const fs::path dir = websites_dir(config);

    if (verb == "install" || verb == "configure") {
        if (args.size() < 2) return 1;
        const auto& name = args[1];
        const fs::path manifest = dir / (name + ".toml");
        domhttp::WebsiteConfig site;
        if (fs::exists(manifest)) {
            auto existing = load_website_manifest(manifest);
            if (existing) site = *existing;
        }
        site.name = name;
        for (size_t i = 2; i < args.size(); ++i) {
            const auto& arg = args[i];
            if (arg == "--host" && i + 1 < args.size()) {
                site.host = args[++i];
            } else if (arg == "--root" && i + 1 < args.size()) {
                site.static_files.root = args[++i];
            } else if (arg == "--index" && i + 1 < args.size()) {
                site.static_files.index = args[++i];
            } else if (arg == "--template-directory" && i + 1 < args.size()) {
                site.static_files.template_directory = args[++i];
            } else if (arg == "--error" && i + 1 < args.size()) {
                const auto mapping = args[++i];
                const auto eq = mapping.find('=');
                if (eq == std::string::npos) return 1;
                try {
                    const int code = std::stoi(mapping.substr(0, eq));
                    site.error_pages[code] = mapping.substr(eq + 1);
                } catch (...) {
                    return 1;
                }
            }
        }
        if (site.host.empty()) return 1;
        if (!site.static_files.root.empty()) {
            std::error_code ec;
            fs::create_directories(site.static_files.root, ec);
        }
        if (!write_text_file(manifest, render_website_manifest(site))) return 1;
        return 0;
    }

    if (verb == "list") {
        std::error_code ec;
        fs::directory_iterator entries(dir, ec);
        if (ec) return 1;
        for (const auto& entry : entries) {
            if (entry.path().extension() != ".toml") continue;
            auto site = load_website_manifest(entry.path());
            if (site) std::cout << site->name << " " << site->host << "\n";
        }
        return 0;
    }
    return 1;
}

void usage(const char* argv0) {
    std::cout << "Usage: " << argv0 << " [--config FILE] [--service NAME] <command> ...\n";
}

} // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::warn);
    ControllerConfig cfg;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if ((arg == "-c" || arg == "--config") && i + 1 < argc) {
            cfg.config_path = argv[++i];
        } else if ((arg == "-s" || arg == "--service") && i + 1 < argc) {
            cfg.service_name = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            usage(argv[0]);
            return 0;
        } else {
            args.emplace_back(arg);
        }
    }

    if (args.empty()) {
        usage(argv[0]);
        return 1;
    }

    const auto& command = args[0];
    std::vector<std::string> tail(args.begin() + 1, args.end());
    if (command == "daemon") return cmd_daemon(cfg, tail);
    if (command == "program") return cmd_program(cfg, tail);
    if (command == "website") return cmd_website(cfg, tail);
    return 1;
}
