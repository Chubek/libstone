#include "dombuild/dependencies.h"
#include "dombuild/documents.h"
#include "dombuild/service_internal.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
namespace fs = std::filesystem;
using json = nlohmann::json;
static void checked(dbld_store *store, int rc) {
    if (rc) throw std::runtime_error(dbld_error(store));
}
static std::string field(const json &p, const char *key, const std::string &fallback = "") {
    if (!p.contains(key)) return fallback;
    if (!p[key].is_string()) throw std::runtime_error(std::string(key) + " must be a string");
    auto value = p[key].get<std::string>();
    if (value.find('\0') != std::string::npos || value.find('\n') != std::string::npos || value.find('\r') != std::string::npos)
        throw std::runtime_error(std::string(key) + " contains an invalid character");
    return value;
}
static fs::path relative_subdir(const std::string &value) {
    fs::path path(value);
    if (path.is_absolute()) throw std::runtime_error("subdir must be relative");
    for (auto &part : path) if (part == "..") throw std::runtime_error("subdir escapes source");
    return path;
}
struct Temporary {
    fs::path path;
    ~Temporary() { std::error_code ec; fs::remove_all(path, ec); }
};
static void acquire(dbld_store *s, const fs::path &base, const std::string &name,
                    const json &p, bool offline, bool dry_run) {
    if (!p.is_object()) throw std::runtime_error(name + ": package must be an object");
    auto destination = field(p, "destination", "third_party/" + name);
    if (destination.empty()) throw std::runtime_error(name + ": empty destination");
    fs::path dest = fs::absolute(base / destination).lexically_normal();
    if (fs::exists(dest)) { std::printf("reuse %s -> %s\n", name.c_str(), dest.c_str()); return; }
    auto source = field(p, "source", field(p, "url"));
    auto git = field(p, "git", field(p, "github"));
    auto local = field(p, "local");
    auto revision = field(p, "revision", "HEAD");
    auto subdir = relative_subdir(field(p, "subdir"));
    auto sha = field(p, "sha256");
    if (!sha.empty() && (sha.size() != 64 || sha.find_first_not_of("0123456789abcdef") != std::string::npos))
        throw std::runtime_error(name + ": invalid sha256");
    bool use_local = !local.empty() && fs::exists(base / local);
    if (use_local) source = "monorepo:" + fs::absolute(base / local).string();
    else if (!git.empty()) source = "git+" + git + "#" + revision;
    else if (source.empty()) throw std::runtime_error(name + ": missing source and destination does not exist");
    else if (source.rfind("file:", 0) == 0) source = "file:" + fs::absolute(base / source.substr(5)).string();
    else if (source.rfind("monorepo:", 0) == 0) source = "monorepo:" + fs::absolute(base / source.substr(9)).string();
    else if (source.find(':') == std::string::npos) source = "monorepo:" + fs::absolute(base / source).string();
    std::printf("acquire %s: %s -> %s\n", name.c_str(), source.c_str(), dest.c_str());
    if (dry_run) return;
    // Cache identity includes the full source specification and checksum.
    // The pool's payload hash is distinct from an HTTP archive's input hash.
    char tmp[4096]; checked(s, dbld_temp(s, tmp));
    Temporary staging{std::string(tmp) + ".work"};
    Temporary tmp_file{tmp};
    fs::create_directories(staging.path);
    auto identity_path = staging.path / "identity";
    { std::ofstream out(identity_path); out << source << '\n' << sha; }
    char identity[65]; checked(s, dbld_sha256(identity_path.c_str(), identity));
    auto key = std::string("dep-") + identity;
    dbld_package cached{};
    auto payload = staging.path / "payload.tar.gz";
    auto tree = staging.path / "tree";
    if (!dbld_pool_get(s, key.c_str(), "1", &cached)) {
        checked(s, dbld_pool_verify(s, &cached));
        checked(s, dbld_extract(s, cached.path, tree.c_str()));
    } else {
        bool network = source.rfind("git+", 0) == 0 || source.rfind("http", 0) == 0 ||
                       source.rfind("ftp", 0) == 0 || source.rfind("registry+", 0) == 0;
        if (offline && network) throw std::runtime_error(name + ": offline cache miss");
        if (source.rfind("git+", 0) == 0) {
            auto pos = source.find_last_of('#');
            if (pos == std::string::npos) throw std::runtime_error("git source requires #revision");
            checked(s, dbld_git_checkout(s, source.substr(4, pos - 4).c_str(), source.substr(pos + 1).c_str(), tree.c_str()));
        } else if (source.rfind("monorepo:", 0) == 0 || source.rfind("file:", 0) == 0) {
            auto pos = source.find(':');
            checked(s, dbld_snapshot(s, source.substr(pos + 1).c_str(), payload.c_str()));
            checked(s, dbld_extract(s, payload.c_str(), tree.c_str()));
        } else if (source.rfind("pool:", 0) == 0 || source.rfind("venvfs:", 0) == 0) {
            checked(s, source.rfind("pool:", 0) == 0 ? dbld_fetch_pool(s, source.c_str() + 5, payload.c_str()) :
                      dbld_fetch_env(s, source.c_str() + 7, payload.c_str()));
            checked(s, dbld_extract(s, payload.c_str(), tree.c_str()));
        } else {
            const auto url = source.rfind("registry+", 0) == 0 ? source.substr(9) : source;
            checked(s, dbld_download(s, url.c_str(), payload.c_str()));
            if (!sha.empty()) {
                char actual[65]; checked(s, dbld_sha256(payload.c_str(), actual));
                if (sha != actual) throw std::runtime_error(name + ": download sha256 mismatch");
            }
            if (p.value("extract", true)) checked(s, dbld_extract(s, payload.c_str(), tree.c_str()));
            else {
                fs::create_directories(tree);
                auto filename = field(p, "filename", name);
                if (filename.empty() || fs::path(filename).filename() != fs::path(filename))
                    throw std::runtime_error("filename must be a single path component");
                fs::copy_file(payload, tree / filename);
            }
        }
        checked(s, dbld_pool_add(s, key.c_str(), "1", tree.c_str(), &cached));
    }
    auto selected = tree / subdir;
    if (!fs::is_directory(selected)) throw std::runtime_error(name + ": subdir is not a directory");
    fs::create_directories(dest.parent_path());
    // Stage next to the destination so rename is atomic across store filesystems.
    auto pattern = (dest.parent_path() / ".dombuild-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end()); buffer.push_back(0);
    if (!mkdtemp(buffer.data())) throw std::runtime_error("cannot stage destination");
    Temporary publish{buffer.data()};
    auto next = publish.path / "tree";
    // Snapshot uses pkgserve's symlink and source-boundary rules.
    checked(s, dbld_snapshot(s, selected.c_str(), payload.c_str()));
    checked(s, dbld_extract(s, payload.c_str(), next.c_str()));
    fs::rename(next, dest);
}
extern "C" int dbld_acquire_dependencies(dbld_store *s, const char *manifest,
                                         const char *selected, int offline, int dry_run) {
    try {
        char *raw = nullptr, error[1024];
        if (dbld_document_load(manifest, &raw, error, sizeof error)) throw std::runtime_error(error);
        std::unique_ptr<char, decltype(&std::free)> owned(raw, std::free);
        auto document = json::parse(raw);
        if (!document.is_object() || !document.contains("packages") || !document["packages"].is_object())
            throw std::runtime_error("manifest requires a packages object");
        auto base = fs::absolute(manifest).parent_path();
        auto &packages = document["packages"];
        if (selected && !packages.contains(selected)) throw std::runtime_error("unknown package: " + std::string(selected));
        for (auto it = packages.begin(); it != packages.end(); ++it)
            if (!selected || it.key() == selected) acquire(s, base, it.key(), it.value(), offline != 0, dry_run != 0);
        return 0;
    } catch (const std::exception &e) { return dbld_fail(s, "%s", e.what()); }
}
