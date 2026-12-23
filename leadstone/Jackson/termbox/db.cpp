#include "catalogue.hpp"
#include <lmdb++.h>
#include <cstdlib>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
namespace fs = std::filesystem;
namespace tb {
bool valid_name(const std::string &name) {
    return !name.empty() && name.size() < 128 && name != "." && name != ".." &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
}
fs::path directory() {
    const char *p = std::getenv("TERMBOX_DIRECTORY");
    return p && *p ? p : "/var/termbox";
}
std::string endpoint() {
    if (const char *p = std::getenv("TERMBOX_ENDPOINT")) {
        if (std::string(p).rfind("ipc://", 0)) throw std::runtime_error("only local ipc:// endpoints are supported");
        if (!fs::path(std::string(p).substr(6)).is_absolute())
            throw std::runtime_error("TERMBOX_ENDPOINT must name an absolute socket path");
        return p;
    }
    const char *xdg = std::getenv("XDG_RUNTIME_DIR");
    fs::path base = xdg && *xdg ? fs::path(xdg) / "termbox" : fs::path("/tmp") / ("termbox-" + std::to_string(getuid()));
    if (mkdir(base.c_str(), 0700) && errno != EEXIST) throw std::runtime_error("cannot create IPC directory");
    struct stat st{};
    if (lstat(base.c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077))
        throw std::runtime_error("IPC directory must be owned by this user with mode 0700");
    return "ipc://" + (base / "server.sock").string();
}
fs::path endpoint_lock() {
    std::string url = endpoint();
    fs::path socket = url.substr(6);
    return socket.parent_path() / (socket.filename().string() + ".lock");
}
static lmdb::env open(const fs::path &dir) {
    fs::path catalogue = dir / "catalogue";
    fs::create_directories(catalogue);
    // LMDB recovers from crashes, but not from another user's writes. Refuse a
    // catalogue that is not ours or that is group/world writable.
    struct stat owned{};
    if (lstat(catalogue.c_str(), &owned) || !S_ISDIR(owned.st_mode) || owned.st_uid != getuid() || (owned.st_mode & 022))
        throw std::runtime_error("catalogue must be a directory owned by this user and not group/world writable");
    auto env = lmdb::env::create();
    env.set_mapsize(64UL * 1024 * 1024);
    env.open(catalogue.c_str(), 0, 0600);
    return env;
}
void publish(const fs::path &dir, const std::string &name, const fs::path &staged) {
    if (!valid_name(name)) throw std::runtime_error("invalid Termbox name");
    auto env = open(dir);
    auto txn = lmdb::txn::begin(env);
    auto db = lmdb::dbi::open(txn, nullptr);
    lmdb::val key{name}, previous;
    if (db.get(txn, key, previous)) throw std::runtime_error("Termbox name already exists");
    fs::path target = fs::absolute(dir / name);
    if (::link(staged.c_str(), target.c_str())) throw std::runtime_error("cannot publish ELF (name exists or filesystem error)");
    try {
        int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY);
        if (fd < 0) throw std::runtime_error("cannot open publication directory");
        int status = fsync(fd);
        close(fd);
        if (status) throw std::runtime_error("cannot sync publication directory");
        std::string path = target.string();
        lmdb::val value{path};
        if (!db.put(txn, key, value, MDB_NOOVERWRITE)) throw std::runtime_error("Termbox name already exists");
        txn.commit();
    } catch (...) { fs::remove(target); throw; }
}
fs::path lookup(const fs::path &dir, const std::string &name) {
    if (!valid_name(name)) throw std::runtime_error("invalid Termbox name");
    auto env = open(dir);
    auto txn = lmdb::txn::begin(env, nullptr, MDB_RDONLY);
    auto db = lmdb::dbi::open(txn, nullptr);
    lmdb::val key{name}, value;
    if (!db.get(txn, key, value)) throw std::runtime_error("unknown Termbox: " + name);
    fs::path path(std::string(value.data(), value.size()));
    // A relocated catalogue or a tampered entry must not resolve to an
    // arbitrary executable; the ELF is always a direct child of the directory.
    if (path.parent_path() != fs::absolute(dir))
        throw std::runtime_error("catalogue entry for " + name + " does not belong to this directory");
    struct stat image{};
    if (stat(path.c_str(), &image) || !S_ISREG(image.st_mode) || !(image.st_mode & S_IXUSR))
        throw std::runtime_error("Termbox ELF is missing or not executable: " + name);
    return path;
}
fs::path forget(const fs::path &dir, const std::string &name) {
    fs::path target = lookup(dir, name);
    auto env = open(dir);
    auto txn = lmdb::txn::begin(env);
    auto db = lmdb::dbi::open(txn, nullptr);
    lmdb::val key{name};
    // Commit the deletion before unlinking: a crash then leaves an unreferenced
    // ELF, never a catalogue entry pointing at nothing.
    if (!db.del(txn, key)) { txn.abort(); throw std::runtime_error("unknown Termbox: " + name); }
    txn.commit();
    std::error_code ignored;
    fs::remove(target, ignored);
    return target;
}
std::vector<std::string> list(const fs::path &dir) {
    auto env = open(dir);
    auto txn = lmdb::txn::begin(env, nullptr, MDB_RDONLY);
    auto db = lmdb::dbi::open(txn, nullptr);
    auto cursor = lmdb::cursor::open(txn, db);
    std::string key, value; std::vector<std::string> names;
    while (cursor.get(key, value, MDB_NEXT)) names.push_back(key);
    return names;
}
}
