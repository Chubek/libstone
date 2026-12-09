#include "marble.hpp"
#include "manifest_data.hpp"
#include "mulib-sha.h"
#include "toml.h"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

extern const char tilly_marble_schema[];

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using tilly_marble::Execution;
constexpr std::size_t manifest_limit = 64 * 1024;
constexpr std::size_t file_limit = 1024 * 1024;
constexpr std::size_t total_limit = 8 * 1024 * 1024;
constexpr std::size_t package_limit = 64;
constexpr std::size_t module_limit = 128;
constexpr std::array names{"Marble.toml", "Marble.yaml", "Marble.yml", "Marble.json"};

[[noreturn]] void fail(const std::string &message) { throw std::runtime_error(message); }

bool present(const fs::path &p) {
    std::error_code ec;
    const auto status = fs::symlink_status(p, ec);
    if (status.type() == fs::file_type::not_found) return false;
    if (ec) throw fs::filesystem_error("inspect Marble path", p, ec);
    return fs::exists(status);
}

std::string read(const fs::path &path, std::size_t limit) {
    if (!fs::is_regular_file(path)) fail("not a regular file: " + path.string());
    std::ifstream in(path, std::ios::binary);
    if (!in) fail("cannot read " + path.string());
    std::string bytes(limit, '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(limit));
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    if (in.bad() || in.peek() != EOF) fail("unreadable or oversized file: " + path.string());
    if (bytes.find('\0') != std::string::npos) fail("NUL in " + path.string());
    return bytes;
}

fs::path manifest_in(const fs::path &dir) {
    fs::path found;
    for (const auto *name : names) {
        const auto p = dir / name;
        if (!present(p)) continue;
        if (!found.empty()) fail("multiple Marble manifests in " + dir.string());
        found = p;
    }
    if (!found.empty() && fs::is_symlink(found))
        fail("Marble manifest must not be a symlink: " + found.string());
    return found;
}

Json strict_json(const std::string &bytes) {
    std::map<int, std::set<std::string>> keys;
    return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json &value) {
        if (depth > 64) fail("JSON nesting limit exceeded");
        switch (event) {
        case Json::parse_event_t::object_start: keys[depth + 1].clear(); break;
        case Json::parse_event_t::object_end: keys.erase(depth + 1); break;
        case Json::parse_event_t::key:
            if (!keys[depth].insert(value.get<std::string>()).second)
                fail("duplicate JSON key: " + value.get<std::string>());
            break;
        default: break;
        }
        return true;
    });
}

Json toml_scalar(toml_raw_t raw) {
    char *s = nullptr;
    if (toml_rtos(raw, &s) == 0) {
        const std::unique_ptr<char, decltype(&std::free)> owned(s, std::free);
        return std::string(s);
    }
    int boolean{};
    if (toml_rtob(raw, &boolean) == 0) return boolean != 0;
    int64_t number{};
    if (toml_rtoi(raw, &number) == 0) return number;
    fail("Marble TOML supports strings, booleans, integers, arrays and tables");
}

Json toml_table(const toml_table_t *, unsigned);
Json toml_array(const toml_array_t *arr, unsigned depth) {
    if (depth > 64) fail("TOML nesting limit exceeded");
    Json out = Json::array();
    for (int i = 0; i < toml_array_nelem(arr); ++i) {
        if (const auto *t = toml_table_at(arr, i)) out.push_back(toml_table(t, depth + 1));
        else if (const auto *a = toml_array_at(arr, i)) out.push_back(toml_array(a, depth + 1));
        else out.push_back(toml_scalar(toml_raw_at(arr, i)));
    }
    return out;
}

Json toml_table(const toml_table_t *tab, unsigned depth) {
    if (depth > 64) fail("TOML nesting limit exceeded");
    Json out = Json::object();
    for (int i = 0; const char *key = toml_key_in(tab, i); ++i) {
        if (const auto *t = toml_table_in(tab, key)) out[key] = toml_table(t, depth + 1);
        else if (const auto *a = toml_array_in(tab, key)) out[key] = toml_array(a, depth + 1);
        else out[key] = toml_scalar(toml_raw_in(tab, key));
    }
    return out;
}

// tomlc99 parses inline containers recursively. Bound them before parsing,
// and reject values/keys it would otherwise truncate at a decoded NUL.
void guard_toml(std::string_view text) {
    unsigned depth = 0;
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i++];
        if (c == '#') {
            const auto end = text.find('\n', i);
            i = end == text.npos ? text.size() : end;
        } else if (c == '\'' || c == '"') {
            const bool multi = i + 1 < text.size() && text[i] == c && text[i+1] == c;
            if (multi) i += 2;
            while (i < text.size()) {
                if (c == '"' && text[i] == '\\') {
                    if (text.substr(i, 6) == "\\u0000" || text.substr(i, 10) == "\\U00000000")
                        fail("TOML Unicode NUL is not allowed");
                    i += (i + 1 < text.size() ? 2 : 1);
                } else if (text[i++] == c) {
                    if (!multi) break;
                    if (i + 1 < text.size() && text[i] == c && text[i+1] == c) {
                        i += 2;
                        for (unsigned extra = 0; extra < 2 && i < text.size() && text[i] == c; ++extra)
                            ++i;
                        break;
                    }
                }
            }
        } else if (c == '[' || c == '{') {
            if (++depth > 64) fail("TOML nesting limit exceeded");
        } else if ((c == ']' || c == '}') && depth) {
            --depth;
        }
    }
}

Json manifest_data(const fs::path &path) {
    try {
        auto bytes = read(path, manifest_limit);
        const auto ext = path.extension();
        Json data;
        if (ext == ".json") data = strict_json(bytes);
        else if (ext == ".toml") {
            guard_toml(bytes);
            char diagnostic[256]{};
            const std::unique_ptr<toml_table_t, decltype(&toml_free)>
                table(toml_parse(bytes.data(), diagnostic, sizeof diagnostic), toml_free);
            if (!table) fail(diagnostic);
            data = toml_table(table.get(), 0);
        } else data = tilly_manifest_data::yaml(bytes);
        tilly_manifest_data::validate(data, tilly_marble_schema, "Marble manifest");
        return data;
    } catch (const std::exception &error) {
        fail(path.string() + ": " + error.what());
    }
}

std::string sha256(std::string_view bytes) {
    unsigned char digest[32];
    if (!mulib_sha256(bytes.data(), bytes.size(), digest)) fail("SHA-256 failed");
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const unsigned char byte : digest) {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 15]);
    }
    return result;
}

fs::path relative_path(const std::string &text, bool parents) {
    const fs::path path(text);
    if (path.is_absolute() || text.empty() || text.find_first_of("\\\r\n:") != text.npos ||
        text.find('\0') != text.npos) fail("expected a relative path: " + text);
    if (!parents)
        for (const auto &part : path)
            if (part == "..") fail("package file escapes its directory: " + text);
    return path;
}

fs::path package_file(const fs::path &root, const std::string &name, const char *extension) {
    const auto path = relative_path(name, false);
    if (path.extension() != extension) fail("expected " + std::string(extension) + " file: " + name);
    const auto real = fs::canonical(root / path);
    const auto rel = real.lexically_relative(root);
    if (rel.empty() || rel == "." || *rel.begin() == "..")
        fail("package file escapes its directory: " + name);
    return real;
}

struct Package {
    fs::path directory;
    std::string version;
    bool visiting;
};
class Resolver {
    fs::path root_;
    std::map<std::string, Package> packages_;
    std::set<std::string> modules_;
    std::size_t total_{};
    bool snapshot_;
    Execution execution_;
    Json records_ = Json::object();

    std::string source(const fs::path &path) {
        auto bytes = read(path, file_limit);
        total_ += bytes.size();
        if (total_ > total_limit) fail("package source budget exceeded");
        return bytes;
    }
    std::string visit(const fs::path &directory, const std::string &expected_name,
                      const std::string &expected_version, unsigned depth) {
        if (depth >= package_limit) fail("dependency depth limit exceeded");
        const auto manifest = manifest_in(directory);
        if (manifest.empty()) fail("no Marble manifest in " + directory.string());
        const auto data = manifest_data(manifest);
        const auto name = data.at("name").get<std::string>();
        const auto version = data.at("version").get<std::string>();
        if (!expected_name.empty() && name != expected_name)
            fail("dependency " + expected_name + " declares itself as " + name);
        if (!expected_version.empty() && version != expected_version)
            fail("dependency " + name + ": expected version " + expected_version + ", got " + version);
        if (const auto it = packages_.find(name); it != packages_.end()) {
            if (it->second.directory != directory || it->second.version != version)
                fail("conflicting local packages named " + name);
            if (it->second.visiting) fail("dependency cycle through " + name);
            return name;
        }
        if (packages_.size() >= package_limit) fail("package count limit exceeded");
        auto &pkg = packages_.emplace(name, Package{directory, version, true}).first->second;
        const auto relative = directory.lexically_relative(root_);
        if (relative.empty()) fail("cannot describe a dependency relative to the project");
        Json record{{"version", version}, {"path", relative.generic_string()},
                    {"manifestSha256", sha256(data.dump())},
                    {"dependencies", Json::array()}, {"modules", Json::object()}};
        const auto deps = data.value("dependencies", Json::object());
        for (const auto &[dep, spec] : deps.items()) {
            const auto path = fs::canonical(directory / relative_path(spec.at("path"), true));
            if (!fs::is_directory(path)) fail("dependency path is not a directory: " + path.string());
            record["dependencies"].push_back(visit(path, dep, spec.at("version"), depth + 1));
        }
        if (data.contains("entrypoint")) {
            const auto file = package_file(directory, data.at("entrypoint"), ".tly");
            auto bytes = source(file);
            record["entrypoint"] = {{"path", file.lexically_relative(directory).generic_string()},
                                    {"sha256", sha256(bytes)}};
            if (depth == 0 && snapshot_) {
                execution_.entrypoint = file.string();
                execution_.source = std::move(bytes);
            }
        }
        const auto modules = data.value("modules", Json::object());
        for (const auto &[module, specification] : modules.items()) {
            if (module.size() > 128 || module.starts_with("std.") || module.starts_with("symbols."))
                fail("reserved or oversized Tilly module name: " + module);
            if (modules_.size() >= module_limit) fail("module count limit exceeded");
            if (!modules_.insert(module).second) fail("duplicate Tilly module: " + module);
            const auto file = package_file(directory, specification, ".lua");
            auto bytes = source(file);
            record["modules"][module] = {{"path", file.lexically_relative(directory).generic_string()},
                                        {"sha256", sha256(bytes)}};
            if (snapshot_) execution_.modules.push_back({module, std::move(bytes)});
        }
        records_[name] = std::move(record);
        pkg.visiting = false;
        return name;
    }

public:
    Resolver(fs::path root, bool snapshot) : root_(std::move(root)), snapshot_(snapshot) {}
    Json resolve() {
        const auto name = visit(root_, {}, {}, 0);
        return {{"lockVersion", 1}, {"project", name}, {"packages", std::move(records_)}};
    }
    Execution &execution() { return execution_; }
};

void atomic_write(const fs::path &file, const std::string &bytes, bool replace) {
    if (present(file) && (!replace || !fs::is_regular_file(file) || fs::is_symlink(file)))
        fail("refusing to overwrite " + file.string());
    std::string temporary = (file.parent_path() / ".marble-write-XXXXXX").string();
    const int fd = ::mkstemp(temporary.data());
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "create Marble temporary file");
    struct Cleanup {
        std::string &path;
        ~Cleanup() { ::unlink(path.c_str()); }
    } cleanup{temporary};
    std::size_t done = 0;
    int error = 0;
    while (done < bytes.size()) {
        const auto n = ::write(fd, bytes.data() + done, bytes.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { error = n < 0 ? errno : EIO; break; }
        done += static_cast<std::size_t>(n);
    }
    if (::close(fd) != 0 && !error) error = errno;
    if (!error && (replace ? ::rename(temporary.c_str(), file.c_str()) :
                            ::link(temporary.c_str(), file.c_str())) != 0) error = errno;
    if (error) throw std::system_error(error, std::generic_category(), file.string());
}

void init(const fs::path &cwd, const std::string &name) {
    static const std::regex slug("^[a-z][a-z0-9-]{0,63}$");
    if (!std::regex_match(name, slug)) fail("package name must be lower-case (letters, digits, hyphens)");
    if (!manifest_in(cwd).empty()) fail("a Marble manifest already exists");
    const auto entry = cwd / "Main.tly";
    if (!present(entry)) {
        atomic_write(entry,
            "G:Declare(Program, type: CLI, specs: YAML)\n{\n"
            "  $schema: \"CLISpecs.schema.json@v1\"\n"
            "  name: \"" + name + "\"\n};\n\nExpr:Eval{40 + 2};\n", false);
    } else {
        (void)package_file(cwd, "Main.tly", ".tly");
        if (!fs::is_regular_file(entry)) fail("Main.tly is not a regular file");
    }
    atomic_write(cwd / "Marble.toml",
                 "\"$schema\" = \"Marble.schema.json@v1\"\nname = \"" + name +
                 "\"\nversion = \"0.1.0\"\nentrypoint = \"Main.tly\"\n", false);
    std::cout << "Created Marble.toml\n";
}

// A venv stores one atomic snapshot of the verified sources, not a second
// resolver or a copy of the interpreter. Hex preserves non-UTF-8 source bytes.
constexpr std::size_t snapshot_limit = 2 * total_limit + 3 * file_limit;
constexpr const char *venv_variable = "MARBLE_VENV";

std::string quote_sh(std::string_view value) {
    std::string quoted = "'";
    for (char c : value) {
        if (c == '\'') quoted += "'\"'\"'";
        else quoted += c;
    }
    return quoted + "'";
}

void mkdir_private(const fs::path &path) {
    if (::mkdir(path.c_str(), 0700) != 0)
        throw std::system_error(errno, std::generic_category(), "create " + path.string());
}

Json venv_config(const fs::path &root) {
    return {{"venvVersion", 1}, {"projectRoot", root.string()}};
}

fs::path venv_path(fs::path path) {
    while (path.has_relative_path() && path.filename().empty()) path = path.parent_path();
    if (path.filename().empty() || path.filename() == "." || path.filename() == "..")
        fail("expected a named Marble venv directory");
    return fs::canonical(path.parent_path().empty() ? "." : path.parent_path()) / path.filename();
}

void create_venv(const fs::path &root, const fs::path &requested) {
    const auto manifest = manifest_in(root);
    if (manifest.empty()) fail("no Marble manifest in " + root.string());
    (void)manifest_data(manifest);
    const auto path = venv_path(requested);
    if (present(path)) fail("venv path already exists: " + path.string());
    mkdir_private(path);
    try {
        mkdir_private(path / "bin");
        atomic_write(path / "bin/activate",
            "# Source from a POSIX-compatible shell, then run deactivate to leave.\n"
            "if [ \"${MARBLE_VENV+x}\" = x ]; then\n"
            "    printf '%s\\n' 'Deactivate the current Marble venv first.' >&2\n"
            "    return 1\n"
            "fi\n"
            "export MARBLE_VENV=" + quote_sh(path.string()) + "\n"
            "deactivate() { unset MARBLE_VENV; unset -f deactivate; }\n", false);
        atomic_write(path / "marble-venv.json", venv_config(root).dump() + '\n', false);
    } catch (...) {
        // Only remove paths created inside our new directory.
        std::error_code ignored;
        fs::remove(path / "bin/activate", ignored);
        fs::remove(path / "bin", ignored);
        fs::remove(path / "marble-venv.json", ignored);
        fs::remove(path, ignored);
        throw;
    }
    std::cout << "Created Marble venv " << path.string() << '\n';
}

fs::path open_venv(const fs::path &requested, const fs::path &root) {
    const auto path = venv_path(requested);
    if (!fs::is_directory(path) || fs::is_symlink(path))
        fail("not a Marble venv directory: " + path.string());
    const auto config = path / "marble-venv.json";
    if (!fs::is_regular_file(config) || fs::is_symlink(config))
        fail("not a Marble venv: " + path.string());
    if (strict_json(read(config, manifest_limit)) != venv_config(root))
        fail("Marble venv belongs to another project or has an unsupported format");
    return path;
}

std::string hex_source(std::string_view bytes) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 15]);
    }
    return result;
}

Json pack_venv(const Json &lock, const Execution &execution) {
    auto modules = Json::object();
    for (const auto &module : execution.modules)
        modules[module.name] = hex_source(module.source);
    return {{"snapshotVersion", 1}, {"lock", lock}, {"modules", std::move(modules)},
            {"entrypoint", execution.entrypoint.empty() ? Json(nullptr)
                                                        : Json(hex_source(execution.source))}};
}

Execution unpack_venv(const fs::path &path, const fs::path &root, const Json *expected_lock = nullptr) {
    const auto file = path / "snapshot.json";
    if (!fs::is_regular_file(file) || fs::is_symlink(file))
        fail("a regular venv snapshot is required; run tilly marble install --venv DIR");
    const auto data = strict_json(read(file, snapshot_limit));
    if (data.at("snapshotVersion") != 1) fail("unsupported Marble venv snapshot");
    const auto &lock = data.at("lock");
    if (expected_lock && lock != *expected_lock)
        fail("Marble venv snapshot is stale; run tilly marble install --venv DIR");
    if (lock.at("lockVersion") != 1) fail("unsupported lock version in Marble venv");
    const auto &packages = lock.at("packages");
    const auto &payloads = data.at("modules");
    if (!packages.is_object() || packages.size() > package_limit ||
        !payloads.is_object() || payloads.size() > module_limit)
        fail("invalid package or module catalogue in Marble venv");
    const auto &project = packages.at(lock.at("project").get<std::string>());
    if (project.at("path") != ".") fail("invalid project path in Marble venv");

    std::size_t total = 0;
    const auto decode = [&](const Json &value, const Json &record) {
        const auto &hex = value.get_ref<const std::string &>();
        if (hex.size() % 2 != 0 || hex.size() > 2 * file_limit)
            fail("invalid source size in Marble venv");
        total += hex.size() / 2;
        if (total > total_limit) fail("venv source budget exceeded");
        const auto digit = [](char c) -> unsigned {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            fail("invalid source encoding in Marble venv");
        };
        std::string source;
        source.reserve(hex.size() / 2);
        for (std::size_t i = 0; i < hex.size(); i += 2)
            source.push_back(static_cast<char>(16 * digit(hex[i]) + digit(hex[i + 1])));
        if (source.find('\0') != source.npos || record.at("sha256") != sha256(source))
            fail("source hash mismatch in Marble venv");
        return source;
    };

    Execution execution;
    if (project.contains("entrypoint")) {
        const auto &record = project.at("entrypoint");
        const auto entry = relative_path(record.at("path").get<std::string>(), false);
        if (entry.extension() != ".tly") fail("invalid entrypoint path in Marble venv");
        execution.entrypoint = (root / entry).string(); // diagnostic label, not a disk read
        execution.source = decode(data.at("entrypoint"), record);
    } else if (!data.at("entrypoint").is_null()) {
        fail("unexpected entrypoint in Marble venv");
    }
    std::set<std::string> seen;
    for (const auto &package : packages) {
        const auto &modules = package.at("modules");
        if (!modules.is_object()) fail("invalid module catalogue in Marble venv");
        for (const auto &[name, record] : modules.items()) {
            if (name.empty() || name.size() > 128 || name.starts_with("std.") ||
                name.starts_with("symbols.") || !seen.insert(name).second)
                fail("invalid or duplicate module in Marble venv: " + name);
            execution.modules.push_back({name, decode(payloads.at(name), record)});
        }
    }
    if (seen.size() != payloads.size()) fail("unexpected module payload in Marble venv");
    return execution;
}

int launch(Execution &plan, int argc, char **argv, tilly_marble::Execute execute) {
    if (plan.entrypoint.empty()) fail("the root package has no entrypoint");
    char tilly[] = "tilly", run[] = "run";
    std::vector<char *> args{tilly, run, plan.entrypoint.data()};
    for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    return execute(static_cast<int>(args.size() - 1), args.data(), &plan);
}

int usage() {
    std::cerr << "usage: tilly marble init NAME\n"
                 "       tilly marble check\n"
                 "       tilly marble venv [DIR]\n"
                 "       tilly marble install [--locked] [--venv DIR]\n"
                 "       tilly marble run [--venv DIR] [--] [PROCEDURE [ARG...]]\n";
    return 2;
}
} // namespace

int tilly_marble::command(int argc, char **argv, Execute execute) {
    if (!argc) return usage();
    try {
        const std::string_view op(argv[0]);
        const auto root = fs::canonical(fs::current_path());
        if (op == "init" && argc == 2) { init(root, argv[1]); return 0; }
        if (op == "venv" && argc <= 2) {
            create_venv(root, argc == 2 ? argv[1] : ".venv");
            return 0;
        }
        const bool running = op == "run", installing = op == "install";
        bool locked = false;
        int pos = 1;
        fs::path requested;
        if (running || installing) {
            while (pos < argc) {
                const std::string_view option(argv[pos]);
                if (option == "--venv" && requested.empty()) {
                    if (pos + 1 >= argc || !*argv[pos + 1]) return usage();
                    requested = argv[pos + 1];
                    pos += 2;
                } else if (option == "--locked" && installing && !locked) {
                    locked = true;
                    ++pos;
                } else if (option == "--" && running) {
                    ++pos;
                    break;
                } else {
                    if (installing || option == "--venv") return usage();
                    break;
                }
            }
            if (requested.empty()) {
                const auto *active = std::getenv(venv_variable);
                if (active && *active) requested = active;
            }
        } else if (op != "check" || argc != 1) {
            return usage();
        }
        const auto env = requested.empty() ? fs::path{} : open_venv(requested, root);
        if (running && !env.empty()) {
            auto plan = unpack_venv(env, root);
            return launch(plan, argc - pos, argv + pos, execute);
        }

        Resolver resolver(root, running || (installing && !env.empty() && !locked));
        const auto graph = resolver.resolve();
        const auto lock = root / "Marble.lock";
        if (running || locked || !env.empty()) {
            if (!present(lock) || fs::is_symlink(lock))
                fail("a regular Marble.lock is required; run tilly marble install outside the venv");
            if (strict_json(read(lock, file_limit)) != graph)
                fail("Marble.lock is stale; review changes and run tilly marble install outside the venv");
        }
        if (running)
            return launch(resolver.execution(), argc - pos, argv + pos, execute);
        if (!env.empty()) {
            if (locked) {
                (void)unpack_venv(env, root, &graph);
                std::cout << "OK (" << graph.at("packages").size() << " packages in venv)\n";
            } else {
                const auto bytes = pack_venv(graph, resolver.execution()).dump();
                if (bytes.size() >= snapshot_limit) fail("venv snapshot budget exceeded");
                atomic_write(env / "snapshot.json", bytes + '\n', true);
                std::cout << "Installed " << graph.at("packages").size() << " packages into "
                          << env.string() << '\n';
            }
            return 0;
        }
        if (op == "install" && !locked) {
            atomic_write(lock, graph.dump(2) + '\n', true);
            std::cout << "Wrote Marble.lock\n";
        } else {
            std::cout << "OK (" << graph.at("packages").size() << " packages)\n";
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "marble: " << error.what() << '\n';
        return 1;
    }
}
