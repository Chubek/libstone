#include "runtime.hpp"
#include "archbox_default_config.hpp"

#include <confuse.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace archbox {
namespace {

constexpr auto config_name = "ArchBox.conf";
constexpr auto local_name = ".archbox";
thread_local char parser_diagnostic[512];

void parse_error(cfg_t *cfg, const char *format, va_list arguments)
{
    const int prefix = std::snprintf(parser_diagnostic, sizeof(parser_diagnostic),
                                     "line %d: ", cfg->line);
    if (prefix >= 0 && static_cast<size_t>(prefix) < sizeof(parser_diagnostic))
        std::vsnprintf(parser_diagnostic + prefix, sizeof(parser_diagnostic) - prefix,
                       format, arguments);
}

class Directory {
public:
    Directory(int parent, const fs::path &path)
        : fd_(openat(parent, path.c_str(), O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW))
    {
        if (fd_ == -1)
            throw std::system_error(errno, std::generic_category(), "open " + path.string());
    }

    ~Directory() { close(fd_); }
    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;

    int fd() const { return fd_; }

private:
    int fd_;
};

void make_directory(int parent, const char *name)
{
    if (mkdirat(parent, name, 0777) == -1 && errno != EEXIST)
        throw std::system_error(errno, std::generic_category(), std::string("mkdir ") + name);
}

void write_new_file(int parent, const char *name, std::string_view contents)
{
    const int fd = openat(parent, name, O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL, 0666);
    if (fd == -1) {
        if (errno == EEXIST)
            return;
        throw std::system_error(errno, std::generic_category(), std::string("create ") + name);
    }

    int error = 0;
    while (!contents.empty()) {
        const auto written = write(fd, contents.data(), contents.size());
        if (written == -1 && errno == EINTR)
            continue;
        if (written <= 0) {
            error = written == 0 ? EIO : errno;
            break;
        }
        contents.remove_prefix(static_cast<std::size_t>(written));
    }
    if (close(fd) == -1 && error == 0)
        error = errno;
    if (error != 0) {
        unlinkat(parent, name, 0);
        throw std::system_error(error, std::generic_category(), std::string("write ") + name);
    }
}

fs::path nearest(const fs::path &start, const char *name, fs::file_type type)
{
    for (auto directory = start;; directory = directory.parent_path()) {
        const auto candidate = directory / name;
        if (fs::status(candidate).type() == type)
            return candidate;
        if (directory == directory.root_path() || directory.empty())
            return {};
    }
}

const char *getenv_nonempty(const char *name)
{
    const auto *value = std::getenv(name);
    return value && *value ? value : nullptr;
}

fs::path config_home()
{
    if (const auto *home = getenv_nonempty("ARCHBOX_HOME"))
        return fs::absolute(home);
    if (const auto *xdg = getenv_nonempty("XDG_CONFIG_HOME"))
        return fs::absolute(xdg) / "archbox";
    if (const auto *home = getenv_nonempty("HOME"))
        return fs::absolute(home) / ".config" / "archbox";
    throw std::runtime_error("set ARCHBOX_HOME, XDG_CONFIG_HOME, or HOME to locate ArchBox configuration");
}

fs::path declared_path(const fs::path &file, const fs::path &value)
{
    if (value.empty() || value.is_absolute())
        return value;
    return (file.parent_path() / value).lexically_normal();
}

cfg_opt_t config_option(const char *name, cfg_type_t type, cfg_flag_t flags = CFGF_NONE)
{
    cfg_opt_t option{};
    option.name = name;
    option.type = type;
    option.flags = flags | CFGF_NODEFAULT;
    return option;
}

void overlay(Settings &settings, const fs::path &file)
{
    if (file.empty() || !fs::exists(file))
        return;
    if (!fs::is_regular_file(file))
        throw std::runtime_error("ArchBox config is not a regular file: " + file.string());

    // The vendored libconfuse scanner has shared state.
    static std::mutex parser_mutex;
    const std::lock_guard lock(parser_mutex);
    cfg_opt_t options[] = {
        config_option("backend", CFGT_STR),
        config_option("network", CFGT_STR),
        config_option("whitelist", CFGT_STR, CFGF_LIST),
        config_option("blacklist", CFGT_STR, CFGF_LIST),
        config_option("proxy", CFGT_STR),
        config_option("virtual_env", CFGT_STR),
        config_option("environment", CFGT_STR, CFGF_LIST),
        config_option("plugins", CFGT_STR, CFGF_LIST),
        config_option("extensions", CFGT_STR, CFGF_LIST),
        config_option("bpf_plugins", CFGT_STR, CFGF_LIST),
        config_option("cgroup_parent", CFGT_STR),
        config_option("dbus", CFGT_BOOL),
        config_option("dbus_address", CFGT_STR),
        config_option("script", CFGT_STR),
        {}
    };
    const std::unique_ptr<cfg_t, decltype(&cfg_free)> cfg(cfg_init(options, CFGF_NONE), cfg_free);
    if (!cfg)
        throw std::bad_alloc();
    parser_diagnostic[0] = '\0';
    cfg_set_error_function(cfg.get(), parse_error);
    const int parsed = cfg_parse(cfg.get(), file.c_str());
    if (parsed == CFG_FILE_ERROR)
        throw std::system_error(errno, std::generic_category(), "read " + file.string());
    if (parsed != CFG_SUCCESS)
        throw std::runtime_error(file.string() + ": " +
                                 (*parser_diagnostic ? parser_diagnostic : "invalid ArchBox config"));

    // An explicitly empty list still replaces the inherited list.
    const auto supplied = [&](const char *name) {
        return (cfg_getopt(cfg.get(), name)->flags & CFGF_MODIFIED) != 0;
    };
    const auto string = [&](const char *name, auto &destination) {
        if (supplied(name))
            destination = cfg_getstr(cfg.get(), name);
    };
    const auto path = [&](const char *name, fs::path &destination) {
        if (supplied(name))
            destination = declared_path(file, cfg_getstr(cfg.get(), name));
    };
    const auto list = [&](const char *name, std::vector<std::string> &destination) {
        if (!supplied(name))
            return;
        const auto count = cfg_size(cfg.get(), name);
        destination.clear();
        destination.reserve(count);
        for (unsigned int index = 0; index < count; ++index)
            destination.emplace_back(cfg_getnstr(cfg.get(), name, index));
    };

    string("backend", settings.backend);
    string("network", settings.network);
    list("whitelist", settings.whitelist);
    list("blacklist", settings.blacklist);
    string("proxy", settings.proxy);
    path("virtual_env", settings.virtual_env);
    list("environment", settings.environment);
    list("plugins", settings.plugins);
    list("extensions", settings.extensions);
    list("bpf_plugins", settings.bpf_plugins);
    path("cgroup_parent", settings.cgroup_parent);
    if (supplied("dbus"))
        settings.dbus = cfg_getbool(cfg.get(), "dbus") == cfg_true;
    string("dbus_address", settings.dbus_address);
    path("script", settings.script);
}

bool safe_relative(const fs::path &path)
{
    return !path.empty() && !path.has_root_path() &&
           path.native().find('\0') == std::string::npos &&
           std::none_of(path.begin(), path.end(), [](const fs::path &part) {
               return part.empty() || part == "." || part == "..";
           });
}

bool is_inside(const fs::path &base, const fs::path &path)
{
    const auto [base_end, path_end] = std::mismatch(base.begin(), base.end(), path.begin(), path.end());
    return base_end == base.end() && path_end != path.end();
}

} // namespace

Paths resolve_paths(const fs::path &project)
{
    const auto start = fs::canonical(project.empty() ? fs::current_path() : project);
    const auto local = nearest(start, local_name, fs::file_type::directory);
    const auto config = nearest(start, config_name, fs::file_type::regular);
    const auto root = !local.empty() ? local.parent_path() :
        (!config.empty() ? config.parent_path() : start);
    return {root, config_home(), local, config};
}

Settings load_settings(const Paths &paths)
{
    Settings settings;
    if (!paths.home.empty())
        overlay(settings, paths.home / config_name);
    overlay(settings, paths.root_config);
    if (!paths.local.empty())
        overlay(settings, paths.local / config_name);
    return settings;
}

void init_local(const fs::path &project)
{
    const Directory start(AT_FDCWD, fs::canonical(project.empty() ? fs::current_path() : project));
    make_directory(start.fd(), local_name);
    const Directory local(start.fd(), local_name);
    make_directory(local.fd(), "plugins");
    make_directory(local.fd(), "extensions");
    const Directory extensions(local.fd(), "extensions");
    write_new_file(local.fd(), config_name, default_config);
    write_new_file(local.fd(), "script.lua", R"(-- Enable this file with script = "script.lua" in ArchBox.conf.
local archbox = require("larchbox")
-- archbox.set_env("EDITOR", "vi")
)");
    write_new_file(extensions.fd(), "example.lua", R"(-- Enable with extensions = { "example.lua" } in ArchBox.conf.
local archbox = require("larchbox")
-- archbox.set_env("MY_SETTING", "value")
)");
}

fs::path find_addon(const Paths &paths, const char *directory, const std::string &name)
{
    if (!directory || !safe_relative(directory) || !safe_relative(name))
        throw std::runtime_error("invalid ArchBox addon path: " + name);

    for (const auto &location : {paths.local, paths.home}) {
        if (location.empty())
            continue;
        const auto addon_dir = location / directory;
        if (!fs::exists(fs::symlink_status(addon_dir)))
            continue;
        const auto root = fs::canonical(addon_dir);
        if (!is_inside(fs::canonical(location), root) || !fs::is_directory(root))
            throw std::runtime_error("invalid ArchBox addon directory: " + addon_dir.string());

        const auto candidate = root / name;
        if (!fs::exists(fs::symlink_status(candidate)))
            continue;
        const auto resolved = fs::canonical(candidate);
        if (!is_inside(root, resolved) || !fs::is_regular_file(resolved))
            throw std::runtime_error("invalid ArchBox addon file: " + candidate.string());
        return resolved;
    }
    return {};
}

} // namespace archbox
