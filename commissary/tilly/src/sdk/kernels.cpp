#include "kernels.hpp"
#include "ccamr/state.hpp"
#include <span>
#include <stdexcept>

#if defined(__linux__) && defined(__x86_64__)
#include "ccamr/vm.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <optional>
#include <spawn.h>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

extern char **environ;

namespace {
namespace fs = std::filesystem;
using ccamr::Value;
using Args = std::span<const Value>;
constexpr std::size_t arity_limit = 8;
constexpr std::size_t exports_limit = 256;
constexpr unsigned default_timeout_seconds = 120;
constexpr unsigned maximum_timeout_seconds = 3600;

std::string setting(const char *key, std::string fallback = {}) {
    const char *value = std::getenv(key);
    return value && *value ? value : std::move(fallback);
}
unsigned timeout_seconds() {
    const auto text = setting("TILLY_KERNEL_TIMEOUT");
    if (text.empty()) return default_timeout_seconds;
    unsigned value{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size() || value == 0 ||
        value > maximum_timeout_seconds)
        throw std::runtime_error("TILLY_KERNEL_TIMEOUT must be an integer from 1 to " +
                                 std::to_string(maximum_timeout_seconds) + " seconds");
    return value;
}
bool letter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}
bool identifier(std::string_view s) {
    if (s.empty() || !letter(s.front())) return false;
    for (char c : s) if (!letter(c) && !(c >= '0' && c <= '9')) return false;
    return true;
}
bool below(const fs::path &file, const fs::path &root) {
    auto part = file.begin();
    for (const auto &expected : root) {
        if (part == file.end() || *part++ != expected) return false;
    }
    return part != file.end();
}

struct Options {
    std::vector<std::string> defines, include_dirs, link, companions, export_from;
    std::string inline_mode, export_prefix, header;
    bool link_declarations = false;
    bool implementation = true;
};
struct Root {
    fs::path path;
    std::string name_space, prefix, suffix, impl_prefix, library_root;
    bool dash = false;
    Options defaults;
    std::unordered_map<std::string, Options> overrides;
};
struct Header {
    fs::path path;
    std::vector<std::string> defines, link;
    std::vector<fs::path> include_dirs, companions, export_from;
    std::string inline_mode, export_prefix;
    bool link_declarations = false;
};

std::string read(const fs::path &, std::size_t, bool excerpt = false);

bool qualified(std::string_view s) {
    for (;;) {
        const auto dot = s.find('.');
        if (!identifier(s.substr(0, dot))) return false;
        if (dot == std::string_view::npos) return true;
        s.remove_prefix(dot + 1);
    }
}
const ccamr::Table &table(const Value &v) {
    const auto *obj = ccamr::as_table_object(v);
    if (!obj) throw std::runtime_error("expected a table");
    return obj->table;
}
std::string string_value(const Value &v) {
    const auto *s = v.as_string();
    if (!s || s->size() > 1024 || s->find('\0') != std::string::npos)
        throw std::runtime_error("expected a string of at most 1024 bytes without NUL");
    return *s;
}
bool bool_value(const Value &v) {
    if (const auto *b = std::get_if<bool>(&v.storage())) return *b;
    throw std::runtime_error("expected a boolean");
}
template<typename F>
void fields(const ccamr::Table &t, F visit) {
    Value key, value, next;
    if (t.size() > 256) throw std::runtime_error("too many manifest entries");
    while (t.next(key, next, value)) {
        key = next;
        const auto name = string_value(key);
        try { visit(name, value); }
        catch (const std::exception &e) {
            throw std::runtime_error(name + ": " + e.what());
        }
    }
}
std::vector<std::string> strings(const Value &v) {
    const auto &t = table(v);
    if (t.size() > 64) throw std::runtime_error("too many list entries");
    std::vector<std::string> out;
    for (std::size_t i = 1; i <= t.size(); ++i)
        out.push_back(string_value(t.raw_get_int(static_cast<std::int64_t>(i))));
    return out;
}
bool filename_chars(std::string_view s) {
    return s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") ==
        std::string_view::npos;
}
bool macro(std::string_view s) {
    const auto eq = s.find('=');
    return identifier(s.substr(0, eq)) &&
        (eq == std::string_view::npos || (!s.substr(eq+1).empty() && filename_chars(s.substr(eq+1))));
}
fs::path relative_path(const std::string &s, bool parent = false);
bool option(Options &o, const std::string &key, const Value &v, bool per_kernel) {
    if (key == "defines") {
        auto defs = strings(v);
        for (const auto &d : defs)
            if (!macro(d)) throw std::runtime_error("invalid macro definition: " + d);
        o.defines.insert(o.defines.end(), defs.begin(), defs.end());
    } else if (key == "include_dirs") {
        auto dirs = strings(v);
        for (const auto &dir : dirs) relative_path(dir);
        o.include_dirs.insert(o.include_dirs.end(), dirs.begin(), dirs.end());
    } else if (key == "link") {
        auto libs = strings(v);
        for (const auto &lib : libs)
            if (lib.empty() || !letter(lib[0]) || !filename_chars(lib))
                throw std::runtime_error("invalid library name: " + lib);
        o.link.insert(o.link.end(), libs.begin(), libs.end());
    } else if (key == "inline") {
        o.inline_mode = string_value(v);
        if (o.inline_mode != "wrap" && o.inline_mode != "skip" && o.inline_mode != "extern")
            throw std::runtime_error("expected 'wrap', 'skip', or 'extern'");
    } else if (key == "export_prefix") {
        o.export_prefix = string_value(v);
        if (!o.export_prefix.empty() && !identifier(o.export_prefix))
            throw std::runtime_error("invalid C symbol prefix");
    } else if (per_kernel && key == "header") {
        o.header = string_value(v);
        relative_path(o.header);
    } else if (per_kernel && key == "export_from") {
        o.export_from = strings(v);
        for (const auto &entry : o.export_from) relative_path(entry);
    } else if (per_kernel && key == "implementation") {
        o.implementation = bool_value(v);
    } else if (per_kernel && key == "companions") {
        o.companions = strings(v);
        for (const auto &companion : o.companions) {
            relative_path(companion);
            const auto ext = fs::path(companion).extension();
            if (ext != ".c" && ext != ".o" && ext != ".a" && ext != ".so")
                throw std::runtime_error("companion must be .c, .o, .a, or .so: " + companion);
        }
    } else if (per_kernel && key == "link_declarations") {
        o.link_declarations = bool_value(v);
    } else {
        return false;
    }
    return true;
}
bool unsafe_include_path(const fs::path &path) {
    return path.string().find_first_of("\"\\\r\n") != std::string::npos;
}
fs::path relative_path(const std::string &s, bool parent) {
    fs::path p(s);
    if (p.empty() || p.is_absolute() || unsafe_include_path(p))
        throw std::runtime_error("expected a relative path: " + s);
    if (!parent)
        for (const auto &part : p)
            if (part == "..") throw std::runtime_error("parent path not allowed: " + s);
    return p;
}
fs::path file_under(const fs::path &root, const fs::path &relative, bool directory, bool optional = false) {
    auto entry = root / relative;
    std::error_code ec;
    auto status = fs::symlink_status(entry, ec);
    if (optional && status.type() == fs::file_type::not_found) return {};
    if (ec) throw std::runtime_error("cannot read path " + entry.string() + ": " + ec.message());
    auto resolved = fs::canonical(entry, ec);
    if (ec) throw std::runtime_error("cannot resolve path " + entry.string() + ": " + ec.message());
    if ((resolved != root || !directory) && !below(resolved, root))
        throw std::runtime_error("path escapes configured root: " + entry.string());
    if (unsafe_include_path(resolved) ||
        !(directory ? fs::is_directory(resolved) : fs::is_regular_file(resolved)))
        throw std::runtime_error("invalid kernel path: " + entry.string());
    return resolved;
}
// library_root may intentionally name a sibling directory such as ../library.
fs::path library_directory(const fs::path &root, const std::string &relative) {
    std::error_code ec;
    auto directory = fs::canonical(root / relative, ec);
    if (ec || !fs::is_directory(directory) || unsafe_include_path(directory))
        throw std::runtime_error("library_root is not a directory or does not exist: " +
                                 (root / relative).string());
    return directory;
}
// Cephyr normally emits absolute site paths, but compare normalized paths so a
// relative or lexically different spelling still matches export_from.
std::string normalized_file(const std::string &file) {
    std::error_code ec;
    auto path = fs::weakly_canonical(fs::path(file), ec);
    if (ec) return fs::path(file).lexically_normal().string();
    return path.string();
}

Root manifest(fs::path root) {
    const auto label = (root / ".tilly").string();
    try {
        const auto source = read(file_under(root, ".tilly", false), 64u * 1024u);
        ccamr::StateOptions limits;
        limits.limits.instructions = 100000;
        limits.heap_budget = 2u * 1024u * 1024u;
        // A fresh state: no Tilly callbacks or filesystem/process/module capabilities.
        const auto result = ccamr::run_retained(source, limits);
        const auto &config = table(result.value());
        const auto version = config.raw_get(std::string_view("version"));
        if (!version.as_integer() || *version.as_integer() != 1)
            throw std::runtime_error("expected manifest version = 1");
        Root r;
        r.path = std::move(root);
        r.suffix = ".h";
        r.defaults.inline_mode = "wrap";
        fields(config, [&](const std::string &key, const Value &v) {
            if (key == "version" || key == "overrides") return;
            if (key == "namespace") {
                r.name_space = string_value(v);
                if (!identifier(r.name_space)) throw std::runtime_error("expected a single identifier");
            } else if (key == "prefix" || key == "suffix") {
                auto s = string_value(v);
                if (!filename_chars(s) || (key == "suffix" && (s.empty() || s[0] != '.')))
                    throw std::runtime_error("invalid header filename affix");
                (key == "prefix" ? r.prefix : r.suffix) = std::move(s);
            } else if (key == "underscores_to_hyphens") {
                r.dash = bool_value(v);
            } else if (key == "implementation_prefix") {
                r.impl_prefix = string_value(v);
                if (!r.impl_prefix.empty() && !identifier(r.impl_prefix))
                    throw std::runtime_error("invalid macro prefix");
            } else if (key == "library_root") {
                const auto relative = relative_path(string_value(v), true);
                library_directory(r.path, relative.string());
                r.library_root = relative.string();
            } else if (!option(r.defaults, key, v, false)) {
                throw std::runtime_error("unknown manifest field");
            }
        });
        if (r.name_space.empty()) throw std::runtime_error("missing namespace");
        const auto overrides = config.raw_get(std::string_view("overrides"));
        if (!overrides.is_nil()) fields(table(overrides), [&](const std::string &key, const Value &v) {
            if (!qualified(key)) throw std::runtime_error("invalid override name");
            auto o = r.defaults;
            fields(table(v), [&](const std::string &k, const Value &value) {
                if (!option(o, k, value, true)) throw std::runtime_error("unknown override field");
            });
            if (!o.companions.empty() && r.library_root.empty())
                throw std::runtime_error("companions require library_root");
            if (o.link_declarations && o.companions.empty() && o.link.empty())
                throw std::runtime_error("link_declarations requires a companion or link library");
            r.overrides.emplace(key, std::move(o));
        });
        return r;
    } catch (const std::exception &e) {
        throw std::runtime_error(label + ": " + e.what());
    }
}

std::vector<Root> roots() {
    const auto list = setting("TILLY_KERNEL_PATH");
    if (list.empty())
        throw std::runtime_error("set TILLY_KERNEL_PATH to directories containing .tilly manifests");
    std::vector<Root> out;
    std::string_view remaining(list);
    for (unsigned count = 0;; ++count) {
        const auto colon = remaining.find(':');
        const auto part = remaining.substr(0, colon);
        if (part.empty()) throw std::runtime_error("empty directory in TILLY_KERNEL_PATH");
        if (count == 64) throw std::runtime_error("too many TILLY_KERNEL_PATH directories");
        std::error_code ec;
        auto root = fs::canonical(fs::path(part), ec);
        if (ec) throw std::runtime_error("cannot resolve kernel directory " + std::string(part) +
                                        ": " + ec.message());
        if (!fs::is_directory(root)) throw std::runtime_error("not a kernel directory: " + root.string());
        if (std::none_of(out.begin(), out.end(), [&](const Root &r) { return r.path == root; }))
            out.push_back(manifest(std::move(root)));
        if (colon == std::string_view::npos) return out;
        remaining.remove_prefix(colon + 1);
    }
}
Header resolve(const std::string &name, const std::vector<Root> &configured) {
    std::string_view tail(name);
    if (name.size() > 256 || !tail.starts_with("kernels.") || !qualified(tail))
        throw std::runtime_error("expected kernels.NAMESPACE.NAME");
    tail.remove_prefix(8);
    const auto dot = tail.find('.');
    if (dot == std::string_view::npos) throw std::runtime_error("expected kernels.NAMESPACE.NAME");
    const auto ns = tail.substr(0, dot);
    const std::string logical(tail.substr(dot+1));
    for (const auto &r : configured) {
        if (r.name_space != ns) continue;
        const auto it = r.overrides.find(logical);
        const auto &o = it == r.overrides.end() ? r.defaults : it->second;
        auto segments = logical;
        // Keep the entire dotted name for overrides; only the final segment gets affixes.
        std::replace(segments.begin(), segments.end(), '.', '/');
        const fs::path filename(segments);
        auto stem = filename.filename().string();
        if (r.dash) std::replace(stem.begin(), stem.end(), '_', '-');
        auto relative = o.header.empty()
            ? filename.parent_path() / (r.prefix + stem + r.suffix) : relative_path(o.header);
        auto path = file_under(r.path, relative, false, o.header.empty());
        if (path.empty()) continue;
        Header h;
        h.path = std::move(path);
        h.defines = o.defines;
        h.export_from.push_back(h.path);
        for (const auto &extra : o.export_from)
            h.export_from.push_back(file_under(r.path, relative_path(extra), false));
        if (o.implementation && !r.impl_prefix.empty()) {
            auto base = relative.stem().string();
            if (base.starts_with(r.prefix)) base.erase(0, r.prefix.size());
            for (char &c : base)
                if (c == '-') c = '_';
                else if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
            auto define = r.impl_prefix + base;
            if (!identifier(define)) throw std::runtime_error("derived implementation macro is invalid");
            const auto eq = [&](const std::string &d) { return d.substr(0, d.find('=')) == define; };
            if (std::none_of(h.defines.begin(), h.defines.end(), eq)) h.defines.insert(h.defines.begin(), define);
        }
        h.include_dirs.push_back(r.path);
        for (const auto &dir : o.include_dirs)
            h.include_dirs.push_back(file_under(r.path, relative_path(dir), true));
        if (!o.companions.empty()) {
            const auto lib = library_directory(r.path, r.library_root);
            for (const auto &s : o.companions) {
                const auto p = file_under(lib, relative_path(s), false);
                const auto e = p.extension();
                if (e != ".c" && e != ".o" && e != ".a" && e != ".so")
                    throw std::runtime_error("companion must be .c, .o, .a, or .so: " + s);
                h.companions.push_back(p);
            }
        }
        h.link = o.link;
        h.inline_mode = o.inline_mode;
        h.export_prefix = o.export_prefix;
        h.link_declarations = o.link_declarations;
        return h;
    }
    throw std::runtime_error("kernel header not found on TILLY_KERNEL_PATH: " + name);
}

struct Temp {
    fs::path path;
    Temp() {
        std::string pattern = (fs::temp_directory_path() / "tilly-kernel-XXXXXX").string();
        if (!::mkdtemp(pattern.data())) throw std::runtime_error("cannot create kernel work directory");
        path = std::move(pattern);
    }
    ~Temp() { std::error_code ec; fs::remove_all(path, ec); }
    Temp(const Temp &) = delete;
    Temp &operator=(const Temp &) = delete;
};

void write(const fs::path &path, std::string_view data) {
    std::ofstream out(path, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out) throw std::runtime_error("cannot write kernel work file");
}
std::string read(const fs::path &path, std::size_t max, bool excerpt) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read file: " + path.string());
    std::string data(max, '\0');
    in.read(data.data(), static_cast<std::streamsize>(max));
    data.resize(static_cast<std::size_t>(in.gcount()));
    if (in.bad() || (!excerpt && in.peek() != EOF))
        throw std::runtime_error("invalid or oversized file: " + path.string());
    return data;
}

void tool(std::vector<std::string> command, const fs::path &log) {
    if (command.empty() || command.front().empty())
        throw std::runtime_error("empty kernel tool command");
    const auto limit = timeout_seconds();
    std::vector<char *> argv;
    for (auto &arg : command) argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions{};
    posix_spawnattr_t attributes{};
    bool actions_live = false, attributes_live = false;
    auto release = [&]() -> int {
        int first = 0;
        if (attributes_live) {
            const int error = posix_spawnattr_destroy(&attributes);
            attributes_live = false;
            if (error && !first) first = error;
        }
        if (actions_live) {
            const int error = posix_spawn_file_actions_destroy(&actions);
            actions_live = false;
            if (error && !first) first = error;
        }
        return first;
    };
    auto failure = [&](int error, const char *call) {
        release();
        throw std::runtime_error(std::string(call) + ": " + std::strerror(error));
    };
    int err = posix_spawn_file_actions_init(&actions);
    if (err) failure(err, "posix_spawn_file_actions_init");
    actions_live = true;
    if ((err = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0)))
        failure(err, "posix_spawn_file_actions_addopen");
    if ((err = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO,
                                                log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600)))
        failure(err, "posix_spawn_file_actions_addopen");
    if ((err = posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO)))
        failure(err, "posix_spawn_file_actions_adddup2");
    if ((err = posix_spawnattr_init(&attributes)))
        failure(err, "posix_spawnattr_init");
    attributes_live = true;
    if ((err = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP)))
        failure(err, "posix_spawnattr_setflags");
    // A fresh process group lets a timeout terminate the tool and its children.
    if ((err = posix_spawnattr_setpgroup(&attributes, 0)))
        failure(err, "posix_spawnattr_setpgroup");
    pid_t pid{};
    err = posix_spawnp(&pid, argv.front(), &actions, &attributes, argv.data(), environ);
    const int release_error = release();
    if (err) throw std::runtime_error(command.front() + ": " + std::strerror(err));

    int status = 0;
    bool timed_out = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(limit);
    for (;;) {
        const pid_t joined = waitpid(pid, &status, WNOHANG);
        if (joined == pid) break;
        if (joined < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error(command.front() + ": waitpid: " + std::strerror(errno));
        }
        if (std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        timed_out = true;
        const int group_kill = ::kill(-pid, SIGKILL);
        const int group_error = errno;
        // Fall back to the child itself if the group kill is unavailable; in
        // either case reap it below so a timed-out tool cannot become a zombie.
        if (group_kill != 0 && group_error != ESRCH &&
            ::kill(pid, SIGKILL) != 0 && errno != ESRCH)
            throw std::runtime_error(command.front() + ": cannot terminate timed-out process: " +
                                     std::strerror(errno));
        pid_t reaped;
        do { reaped = waitpid(pid, &status, 0); } while (reaped < 0 && errno == EINTR);
        if (reaped != pid)
            throw std::runtime_error(command.front() + ": cannot reap timed-out process: " +
                                     std::strerror(errno));
        break;
    }
    const auto report = [&]() { return read(log, 8192, true); };
    if (timed_out)
        throw std::runtime_error(command.front() + " timed out after " + std::to_string(limit) +
                                 " seconds: " + report());
    if (release_error)
        throw std::runtime_error("cannot release kernel spawn state: " +
                                 std::string(std::strerror(release_error)));
    if (WIFSIGNALED(status))
        throw std::runtime_error(command.front() + " terminated by signal " +
                                 std::to_string(WTERMSIG(status)) + ": " + report());
    if (!WIFEXITED(status))
        throw std::runtime_error(command.front() + " did not exit normally: " + report());
    if (WEXITSTATUS(status))
        throw std::runtime_error(command.front() + " failed: exit status " +
                                 std::to_string(WEXITSTATUS(status)) + ": " + report());
}

struct SExpr {
    std::string atom;
    std::vector<SExpr> kids;
    bool list = false;
    bool is(std::string_view name) const { return !list && atom == name; }
    bool tag(std::string_view name) const { return list && !kids.empty() && kids[0].is(name); }
    const SExpr *optional_at(std::size_t i) const { return i < kids.size() ? &kids[i] : nullptr; }
    const SExpr *find(std::string_view name) const {
        for (const auto &n : kids) if (n.tag(name)) return &n;
        return nullptr;
    }
    const SExpr &at(std::size_t i) const {
        if (i >= kids.size()) throw std::runtime_error("incomplete Cephyr interface");
        return kids[i];
    }
    const SExpr &field(std::string_view name) const {
        const auto *found = find(name);
        if (!found) throw std::runtime_error("missing Cephyr interface field " + std::string(name));
        return *found;
    }
};

struct Reader {
    std::string_view text;
    std::size_t pos = 0;
    void whitespace() {
        while (pos < text.size() && std::string_view(" \r\n\t").find(text[pos]) != std::string_view::npos) ++pos;
    }
    SExpr one(unsigned depth = 0) {
        whitespace();
        if (depth > 64 || pos == text.size() || text[pos] == ')')
            throw std::runtime_error("malformed Cephyr interface");
        SExpr out;
        if (text[pos] == '(') {
            out.list = true;
            ++pos;
            whitespace();
            while (pos < text.size() && text[pos] != ')') {
                out.kids.push_back(one(depth + 1));
                whitespace();
            }
            if (pos == text.size()) throw std::runtime_error("unterminated Cephyr interface list");
            ++pos;
        } else if (text[pos] == '"') {
            ++pos;
            while (pos < text.size() && text[pos] != '"') {
                char c = text[pos++];
                if (c == '\\') {
                    if (pos == text.size()) break;
                    c = text[pos++];
                    if (c == 'u') {
                        if (text.size() - pos < 4) break;
                        unsigned v = 0;
                        auto p = text.data() + pos;
                        auto [end, ec] = std::from_chars(p, p+4, v, 16);
                        if (ec != std::errc{} || end != p+4 || v > 255)
                            throw std::runtime_error("invalid Cephyr interface escape");
                        pos += 4;
                        c = static_cast<char>(v);
                    } else if (c != '"' && c != '\\') {
                        throw std::runtime_error("invalid Cephyr interface escape");
                    }
                }
                out.atom += c;
            }
            if (pos == text.size() || text[pos++] != '"')
                throw std::runtime_error("unterminated Cephyr interface string");
        } else {
            auto start = pos;
            while (pos < text.size() &&
                   std::string_view("() \r\n\t").find(text[pos]) == std::string_view::npos) ++pos;
            out.atom.assign(text.substr(start, pos-start));
        }
        return out;
    }
};

struct Scalar {
    std::string c;
    unsigned bits{};
    bool sign{};
    bool is_enum() const { return c.starts_with("enum "); }
};

bool unsigned_field(const SExpr &node, std::string_view name, unsigned &out) {
    const auto *field = node.find(name);
    if (!field || !field->list || field->kids.size() != 2 || field->kids[1].list) return false;
    const auto &text = field->kids[1].atom;
    if (text.empty()) return false;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && end == text.data() + text.size();
}
bool bool_field(const SExpr &node, std::string_view name, bool &out) {
    const auto *field = node.find(name);
    if (!field || !field->list || field->kids.size() != 2 || field->kids[1].list) return false;
    if (field->kids[1].is("true")) { out = true; return true; }
    if (field->kids[1].is("false")) { out = false; return true; }
    return false;
}
bool true_field(const SExpr &field) {
    return field.list && field.kids.size() > 1 && field.kids[1].is("true");
}
bool false_field(const SExpr &field) {
    return field.list && field.kids.size() > 1 && field.kids[1].is("false");
}

// Cephyr names C integer kinds with hyphenated atoms. The target interface is
// verified as x86_64 LP64, so each kind has a fixed width, rank and size.
struct ScalarKind { const char *c; unsigned bits; unsigned rank; unsigned size; };
using Tags = std::unordered_map<std::string, const SExpr *>;
Scalar scalar(const SExpr &input, bool result, const Tags &tags, unsigned depth = 0) {
    const SExpr *base = &input;
    if (input.tag("qualified")) {
        const auto *qualifiers = input.optional_at(1);
        base = input.optional_at(2);
        if (!qualifiers || !qualifiers->list || !base) return {};
        for (std::size_t i = 1; i < qualifiers->kids.size(); ++i)
            if (!qualifiers->kids[i].is("const") && !qualifiers->kids[i].is("volatile")) return {};
    }
    const auto &n = *base;
    if (result && n.is("void")) return {"void"};
    if (n.tag("tag-ref")) {
        // A named C enum is passed as an integer by the SysV ABI. Use the enum
        // type in the generated declaration so the host compiler's _Generic
        // check sees the same type as the header. The generated wrapper
        // range-checks against the host's compatible integer type.
        if (depth > 8) return {};
        const auto *id = n.optional_at(1);
        if (!id || id->list) return {};
        const auto found = tags.find(id->atom);
        if (found == tags.end()) return {};
        const auto &tag = *found->second;
        const auto *kind = tag.optional_at(2);
        const auto *name = tag.optional_at(3);
        if (!kind || !kind->is("enum") || !name || name->list ||
            name->atom.empty() || name->atom == "none" || !identifier(name->atom)) return {};
        const auto *underlying = tag.find("underlying");
        if (!underlying || !underlying->list || underlying->kids.size() < 2) return {};
        auto value = scalar(underlying->kids[1], false, tags, depth + 1);
        if (value.c.empty() || value.c == "void") return {};
        value.c = "enum " + name->atom;
        return value;
    }
    if (!n.tag("integer")) return {};
    static const std::unordered_map<std::string, ScalarKind> kinds = {
        {"bool", {"_Bool", 1, 0, 1}},
        {"char", {"char", 8, 1, 1}},
        {"signed-char", {"signed char", 8, 1, 1}},
        {"unsigned-char", {"unsigned char", 8, 1, 1}},
        {"short", {"short", 16, 2, 2}},
        {"unsigned-short", {"unsigned short", 16, 2, 2}},
        {"int", {"int", 32, 3, 4}},
        {"unsigned-int", {"unsigned int", 32, 3, 4}},
        {"long", {"long", 64, 4, 8}},
        {"unsigned-long", {"unsigned long", 64, 4, 8}},
        {"long-long", {"long long", 64, 5, 8}},
        {"unsigned-long-long", {"unsigned long long", 64, 5, 8}},
    };
    const auto *name = n.optional_at(1);
    if (!name || name->list || name->atom.empty()) return {};
    const auto kind = kinds.find(name->atom);
    if (kind == kinds.end()) return {};
    unsigned bits{};
    if (!unsigned_field(n, "bits", bits) || bits != kind->second.bits) return {};
    unsigned rank{};
    if (n.find("rank") && (!unsigned_field(n, "rank", rank) || rank != kind->second.rank)) return {};
    unsigned size{};
    if (n.find("size") && (!unsigned_field(n, "size", size) || size != kind->second.size)) return {};
    bool sign{};
    if (!bool_field(n, "signed", sign)) return {};
    // Plain char keeps Cephyr's signedness instead of assuming x86 char is signed.
    return {kind->second.c, bits, sign};
}

using Call = int (*)(const std::int64_t *, std::int64_t *);
struct Function {
    std::string name;
    Scalar result;
    std::vector<Scalar> args;
    bool extern_inline = false;
    Call call{};
};
bool same_scalar(const Scalar &a, const Scalar &b) {
    return a.c == b.c && a.bits == b.bits && a.sign == b.sign;
}
bool same_signature(const Function &a, const Function &b) {
    if (!same_scalar(a.result, b.result) || a.args.size() != b.args.size()) return false;
    for (std::size_t i = 0; i < a.args.size(); ++i)
        if (!same_scalar(a.args[i], b.args[i])) return false;
    return true;
}

// Convert one Cephyr function entry. An entry that is incomplete, unsupported,
// or outside the selected headers yields nullopt rather than aborting projection
// of its siblings; structural failures above this function remain fatal.
std::optional<Function> project(const SExpr &entry, const Header &header,
                                const std::vector<std::string> &export_files,
                                const Tags &tags) {
    if (!entry.tag("function")) return std::nullopt;
    const auto *name_expr = entry.optional_at(1);
    if (!name_expr || name_expr->list || name_expr->atom.size() > 256 ||
        !identifier(name_expr->atom)) return std::nullopt;
    const std::string name = name_expr->atom;
    if (!name.starts_with(header.export_prefix)) return std::nullopt;
    const auto *calling = entry.find("calling-convention");
    if (!calling || !calling->list || calling->kids.size() < 2 || !calling->kids[1].is("sysv"))
        return std::nullopt;
    const auto *definition = entry.find("definition");
    if (!definition || !definition->list || definition->kids.size() < 2) return std::nullopt;
    const bool inline_only = definition->kids[1].is("inline-only");
    const bool declared = definition->kids[1].is("declaration");
    const bool defined = definition->kids[1].is("defined");
    const auto *linkage = entry.find("linkage");
    const bool external = linkage && linkage->list && linkage->kids.size() > 1 &&
        linkage->kids[1].is("external");
    if (!defined && !(inline_only && header.inline_mode == "extern") &&
        !(declared && header.link_declarations && external)) return std::nullopt;
    const auto *declarations = entry.find("declarations");
    if (!declarations || !declarations->list) return std::nullopt;
    bool from_header = false;
    for (const auto &site : declarations->kids) {
        if (!site.tag("site")) continue;
        bool def = false;
        for (std::size_t i = 1; i < site.kids.size(); ++i)
            if (site.kids[i].tag("definition") && true_field(site.kids[i])) def = true;
        if (!(declared || def)) continue;
        const auto *file = site.find("file");
        if (!file || !file->list || file->kids.size() < 2 || file->kids[1].list) continue;
        const auto normalized = normalized_file(file->kids[1].atom);
        if (std::any_of(export_files.begin(), export_files.end(),
                        [&](const std::string &path) { return path == normalized; })) {
            from_header = true;
            break;
        }
    }
    if (!from_header) return std::nullopt;
    const auto *type = entry.find("type");
    if (!type || !type->list || type->kids.size() < 2) return std::nullopt;
    const auto &sig = type->kids[1];
    if (!sig.tag("function-type")) return std::nullopt;
    const auto *prototype = sig.find("prototype");
    const auto *variadic = sig.find("variadic");
    const auto *result = sig.find("result");
    const auto *parameters = sig.find("parameters");
    if (!prototype || !true_field(*prototype) || !variadic || !false_field(*variadic) ||
        !result || !result->list || result->kids.size() < 2 ||
        !parameters || !parameters->list) return std::nullopt;
    bool skip = false;
    const auto *specifiers = entry.find("specifiers");
    if (specifiers && specifiers->list)
        for (std::size_t i = 1; i < specifiers->kids.size(); ++i) {
            const auto &spec = specifiers->kids[i];
            if (spec.is("noreturn") || (spec.is("inline") && header.inline_mode == "skip"))
                skip = true;
        }
    if (skip) return std::nullopt;
    Function f;
    f.name = name;
    f.result = scalar(result->kids[1], true, tags);
    f.extern_inline = inline_only;
    if (f.result.c.empty()) return std::nullopt;
    if (parameters->kids.size() > arity_limit + 1) return std::nullopt;
    for (std::size_t i = 1; i < parameters->kids.size(); ++i) {
        auto argument = scalar(parameters->kids[i], false, tags);
        if (argument.c.empty()) return std::nullopt;
        f.args.push_back(std::move(argument));
    }
    return f;
}

std::vector<Function> exports(std::string_view document, const Header &header) {
    Reader reader{document};
    auto root = reader.one();
    reader.whitespace();
    if (reader.pos != document.size() || !root.tag("interface"))
        throw std::runtime_error("expected Cephyr interface version 1");
    const auto *version = root.optional_at(1);
    if (!version || !version->is("1"))
        throw std::runtime_error("expected Cephyr interface version 1");
    const auto atom_of = [](const SExpr *field) -> std::string {
        if (!field || !field->list || field->kids.size() < 2 || field->kids[1].list) return {};
        return field->kids[1].atom;
    };
    const auto target_name = atom_of(root.find("target"));
    const auto data_model = atom_of(root.find("data-model"));
    const auto target_arch = target_name.substr(0, target_name.find('-'));
    if (target_arch != "x86_64" || data_model != "LP64")
        throw std::runtime_error("kernel interface must be x86_64 LP64 (got target '" +
                                 target_name + "', data model '" + data_model + "')");

    Tags tags;
    for (const auto &entry : root.kids) {
        if (!entry.tag("tag")) continue;
        const auto *id = entry.optional_at(1);
        if (id && !id->list && !id->atom.empty()) tags.emplace(id->atom, &entry);
    }
    std::vector<std::string> export_files;
    for (const auto &path : header.export_from) {
        auto file = normalized_file(path.string());
        if (std::none_of(export_files.begin(), export_files.end(),
                         [&](const std::string &seen) { return seen == file; }))
            export_files.push_back(std::move(file));
    }
    std::vector<Function> functions;
    std::unordered_map<std::string, std::size_t> index;
    for (const auto &entry : root.kids) {
        if (!entry.tag("function")) continue;
        // project() deliberately returns nullopt for incomplete or unsupported
        // entries. It does not throw, so a real allocation or programmer error
        // is not silently mistaken for an unsupported function.
        const auto projected = project(entry, header, export_files, tags);
        if (!projected) continue;
        const auto existing = index.find(projected->name);
        if (existing != index.end()) {
            if (same_signature(functions[existing->second], *projected)) continue;
            throw std::runtime_error("conflicting C declarations for kernel function " +
                                     projected->name);
        }
        if (functions.size() == exports_limit) throw std::runtime_error("too many kernel exports");
        index.emplace(projected->name, functions.size());
        functions.push_back(*projected);
    }
    if (functions.empty()) throw std::runtime_error("kernel has no supported integer/void functions under the selected manifest policy");
    return functions;
}

constexpr std::string_view extension = R"LUA({!CephyrExtension:(v1, "TillyKernelInterface")}
local c = cephyr
c.directive("tilly_kernel_interface", function(ctx)
    if ctx.text ~= "1" then
        c.report("error", "tilly.kernel.version", "Expected Tilly kernel interface version 1")
    else
        c.define_integer("tilly_kernel_contract_v1", 1)
    end
end)
)LUA";

std::string include(const Header &h) {
    std::string out;
    // Keep auto-implementation macros in the selected TU, not companion TUs.
    for (auto it = h.defines.begin(); it != h.defines.end(); ++it) {
        const auto eq = it->find('=');
        const auto name = it->substr(0, eq);
        if (std::any_of(it+1, h.defines.end(), [&](const std::string &d) {
            return d.substr(0, d.find('=')) == name;
        })) continue; // last value wins
        out += "#define " + name + " " + (eq == std::string::npos ? "1" : it->substr(eq+1)) + "\n";
    }
    out += "#include \"" + h.path.string() + "\"\n";
    return out;
}
void include_args(std::vector<std::string> &command, const Header &h) {
    for (const auto &dir : h.include_dirs) {
        command.emplace_back("-I");
        command.push_back(dir.string());
    }
}
std::string symbol(std::size_t index) { return "tilly_kernel_entry_" + std::to_string(index); }
std::string wrappers(const Header &h, const std::vector<Function> &functions) {
    std::ostringstream s;
    s << include(h) << "#include <stdint.h>\n#include <limits.h>\n";
    for (std::size_t i = 0; i < functions.size(); ++i) {
        const auto &f = functions[i];
        std::ostringstream params;
        if (f.args.empty()) params << "void";
        for (std::size_t j = 0; j < f.args.size(); ++j) params << (j ? ", " : "") << f.args[j].c;
        // A non-inline declaration here gives a C11 external inline definition
        // in this TU. Do not select this mode when a companion defines it too.
        if (f.extern_inline)
            s << "extern " << f.result.c << ' ' << f.name << '(' << params.str() << ");\n";
        // Verify Cephyr and the native compiler see compatible declarations.
        s << "_Static_assert(_Generic(&" << f.name << ", " << f.result.c << " (*)("
          << params.str() << "): 1, default: 0), \"Cephyr/host signature mismatch\");\n";
        auto verify_representation = [&](const Scalar &a) {
            if (a.c == "_Bool" || a.c == "void") return;
            s << "_Static_assert(sizeof(" << a.c << ") * CHAR_BIT == " << a.bits
              << ", \"Cephyr/host width mismatch\");\n";
            if (a.c == "char")
                s << "_Static_assert((char)-1 " << (a.sign ? "<" : ">")
                  << " (char)0, \"Cephyr/host signedness mismatch\");\n";
        };
        verify_representation(f.result);
        for (const auto &arg : f.args) verify_representation(arg);
        s << "__attribute__((visibility(\"default\"))) int " << symbol(i)
          << "(const int64_t *a, int64_t *out) {\n";
        // C leaves the compatible integer type of an enum up to the compiler.
        // Check the conversion with the host compiler and report the argument
        // position (positive status); a negative status means result overflow.
        for (std::size_t j = 0; j < f.args.size(); ++j) {
            const auto &arg = f.args[j];
            if (!arg.is_enum()) continue;
            s << "if (((" << arg.c << ")-1 > (" << arg.c << ")0 && a[" << j
              << "] < 0) || (int64_t)(" << arg.c << ")a[" << j << "] != a[" << j
              << "]) return " << j + 1 << ";\n";
        }
        if (f.result.c != "void") s << f.result.c << " r = ";
        s << f.name << '(';
        for (std::size_t j = 0; j < f.args.size(); ++j)
            s << (j ? ", " : "") << '(' << f.args[j].c << ")a[" << j << ']';
        s << ");\n";
        if (f.result.c != "void") {
            if (f.result.bits == 64 && (f.result.is_enum() || !f.result.sign)) {
                s << "if (";
                if (f.result.is_enum())
                    s << "(" << f.result.c << ")-1 > (" << f.result.c << ")0 && ";
                s << "(uint64_t)r > INT64_MAX) return -1;\n";
            }
            s << "*out = (int64_t)r;\n";
        }
        s << "return 0;\n}\n";
    }
    return s.str();
}

struct Module {
    std::vector<Function> functions;
    void *handle = nullptr;
    ~Module() { if (handle) dlclose(handle); }
};
std::shared_ptr<Module> import(const Header &header, bool check_only) {
    Temp temp;
    const auto ext = temp.path / "kernel.ccamr";
    const auto input = temp.path / "interface.c";
    const auto output = temp.path / "interface.sexp";
    const auto log = temp.path / "diagnostics";
    write(ext, extension);
    write(input, "#pragma cephyr tilly_kernel_interface 1\n"
                 "typedef char tilly_kernel_extension_required[tilly_kernel_contract_v1 == 1 ? 1 : -1];\n" +
                 include(header));
    std::vector<std::string> cephyr{setting("TILLY_CEPHYR", "cephyr"), "--target=x86_64-linux-gnu",
        "-std=c11", "--no-factir", "--extension", ext.string(), "--emit-interface=sexp"};
    include_args(cephyr, header);
    cephyr.insert(cephyr.end(), {input.string(), "-o", output.string()});
    tool(std::move(cephyr), log);
    auto mod = std::make_shared<Module>();
    mod->functions = exports(read(output, 4u*1024u*1024u), header);
    if (check_only) return mod;
    const auto cfile = temp.path / "adapter.c";
    const auto object = temp.path / "adapter.so";
    write(cfile, wrappers(header, mod->functions));
    std::vector<std::string> cc{setting("TILLY_KERNEL_CC", "cc"), "-std=c11", "-O2",
        "-fPIC", "-shared", "-fvisibility=hidden", "-Wl,-z,defs", "-Wl,-z,relro,-z,now"};
    include_args(cc, header);
    cc.push_back(cfile.string());
    for (const auto &companion : header.companions) {
        cc.push_back(companion.string());
        // A shared companion may advertise a SONAME rather than its full path.
        if (companion.extension() == ".so")
            cc.insert(cc.end(), {"-Xlinker", "-rpath", "-Xlinker", companion.parent_path().string()});
    }
    for (const auto &lib : header.link) cc.push_back("-l" + lib);
    cc.insert(cc.end(), {"-o", object.string()});
    tool(std::move(cc), log);
    mod->handle = dlopen(object.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!mod->handle) {
        const char *error = dlerror();
        throw std::runtime_error(std::string("cannot load kernel: ") +
                                 (error ? error : "unknown dlopen error"));
    }
    for (std::size_t i = 0; i < mod->functions.size(); ++i) {
        dlerror();
        auto address = dlsym(mod->handle, symbol(i).c_str());
        if (const char *error = dlerror())
            throw std::runtime_error(error);
        if (!address) throw std::runtime_error("kernel wrapper address is null");
        mod->functions[i].call = reinterpret_cast<Call>(address);
    }
    return mod;
}

std::string_view string_arg(Args a, std::size_t index) {
    if (index >= a.size() || !a[index].as_string())
        throw std::runtime_error("expected kernel string argument");
    return *a[index].as_string();
}

std::runtime_error range_error(const Function &f, std::size_t index) {
    return std::runtime_error("kernel " + f.name + " argument " + std::to_string(index + 1) +
                              " (" + f.args[index].c + ") out of range");
}
void range(std::int64_t v, const Function &f, std::size_t index) {
    const auto &type = f.args[index];
    if (type.is_enum()) return; // checked against the host representation by the wrapper
    const unsigned bits = type.bits;
    bool outside = false;
    if (type.sign) {
        if (bits < 64) {
            const auto upper = std::int64_t{1} << (bits - 1);
            outside = v < -upper || v >= upper;
        }
    } else {
        outside = v < 0 || (bits < 63 && v >= (std::int64_t{1} << bits));
    }
    if (outside) throw range_error(f, index);
}
} // namespace

namespace tilly_kernels {
struct Session::Impl {
    inline static thread_local Impl *active = nullptr;
    Impl *previous = nullptr;
    std::vector<Root> configured;
    bool check_only = false;
    std::unordered_map<std::string, std::shared_ptr<Module>> by_name, by_alias;

    static Value load(ccamr::State &, Args args, ccamr::Span) {
        if (!active) throw std::runtime_error("kernel callback invoked without an active Tilly kernel session");
        auto &self = *active;
        if (setting("TILLY_ALLOW_NATIVE_KERNELS") != "1")
            throw std::runtime_error("native kernel imports require TILLY_ALLOW_NATIVE_KERNELS=1 (trusted C code only)");
        std::string alias(string_arg(args, 0)), name(string_arg(args, 1));
        if (!identifier(alias) || self.by_alias.contains(alias) || self.by_alias.size() >= 64)
            throw std::runtime_error("invalid, duplicate, or excessive kernel imports");
        auto found = self.by_name.find(name);
        if (found == self.by_name.end()) {
            if (self.configured.empty()) self.configured = roots();
            auto mod = import(resolve(name, self.configured), self.check_only);
            found = self.by_name.emplace(name, std::move(mod)).first;
        }
        self.by_alias.emplace(alias, found->second);
        std::string list;
        for (const auto &f : found->second->functions)
            list += f.name + ":" + std::to_string(f.args.size()) + ",";
        return Value(list);
    }
    static Value call(ccamr::State &, Args args, ccamr::Span) {
        if (!active) throw std::runtime_error("kernel callback invoked without an active Tilly kernel session");
        auto &self = *active;
        const std::string alias(string_arg(args, 0));
        const auto name = string_arg(args, 1);
        auto it = self.by_alias.find(alias);
        if (self.check_only || it == self.by_alias.end())
            throw std::runtime_error("kernel not loaded");
        for (const auto &f : it->second->functions) {
            if (f.name != name) continue;
            if (args.size() != f.args.size() + 2)
                throw std::runtime_error("kernel " + f.name + " argument count mismatch: expected " +
                                         std::to_string(f.args.size()) + ", got " +
                                         std::to_string(args.size() >= 2 ? args.size() - 2 : 0));
            std::array<std::int64_t, arity_limit> values{};
            for (std::size_t i = 0; i < f.args.size(); ++i) {
                if (!args[i+2].is_integer())
                    throw std::runtime_error("kernel " + f.name + " argument " +
                                             std::to_string(i + 1) + " must be an integer (" +
                                             f.args[i].c + ")");
                values[i] = std::get<std::int64_t>(args[i+2].storage());
                range(values[i], f, i);
            }
            std::int64_t result{};
            const int status = f.call(values.data(), &result);
            if (status > 0) throw range_error(f, static_cast<std::size_t>(status - 1));
            if (status < 0)
                throw std::runtime_error("kernel " + f.name + " result exceeds Tilly integer range");
            return f.result.c == "void" ? Value() : Value(result);
        }
        throw std::runtime_error("kernel function " + std::string(name) + " is not exported");
    }
};
Session::Session(ccamr::State &state, bool check_only)
    : impl_(std::make_unique<Impl>()) {
    impl_->check_only = check_only;
    if (!state.register_function("tilly_kernel_import", Impl::load))
        throw std::runtime_error("cannot register kernel callback tilly_kernel_import");
    if (!state.register_function("tilly_kernel_call", Impl::call)) {
        state.libraries().remove("tilly_kernel_import");
        throw std::runtime_error("cannot register kernel callback tilly_kernel_call");
    }
    impl_->previous = std::exchange(Impl::active, impl_.get());
}
Session::~Session() { Impl::active = impl_->previous; }
}
#else
namespace tilly_kernels {
struct Session::Impl {};
Session::Session(ccamr::State &state, bool) {
    const auto unsupported = [](ccamr::State &, std::span<const ccamr::Value>, ccamr::Span) -> ccamr::Value {
        throw std::runtime_error("native kernel imports and calls currently require Linux x86-64");
    };
    if (!state.register_function("tilly_kernel_import", unsupported))
        throw std::runtime_error("cannot register kernel callback tilly_kernel_import");
    if (!state.register_function("tilly_kernel_call", unsupported)) {
        state.libraries().remove("tilly_kernel_import");
        throw std::runtime_error("cannot register kernel callback tilly_kernel_call");
    }
}
Session::~Session() = default;
}
#endif
