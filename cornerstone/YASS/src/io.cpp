#include "io.hpp"
#include "yass/sdk.hpp"
#include "mulib-atomicfile.h"
#include "mulib-hex.h"
#include "mulib-process.h"
#include "mulib-sha.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <unistd.h>
#ifdef __linux__
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#endif

namespace yass {
namespace fs = std::filesystem;

namespace {
void require_io(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

void write(const fs::path& path, std::string_view bytes) {
    require_io(mulib_atomicfile_write(path.c_str(), bytes.data(), bytes.size()) != 0,
               "cannot write " + path.string());
}

class TempFile {
    std::FILE* file_ = std::tmpfile();

public:
    TempFile() { require_io(file_ != nullptr, "tmpfile failed"); }
    ~TempFile() { std::fclose(file_); }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    int fd() const { return fileno(file_); }

    void load(std::string_view data) {
        require_io(data.empty() || std::fwrite(data.data(), 1, data.size(), file_) == data.size(),
                   "temporary input write failed");
        require_io(std::fflush(file_) == 0 && std::fseek(file_, 0, SEEK_SET) == 0,
                   "temporary input seek failed");
    }

    std::string read(size_t max) {
        require_io(std::fseek(file_, 0, SEEK_SET) == 0, "temporary output seek failed");
        std::string out;
        char buffer[8192];
        while (const size_t count = std::fread(buffer, 1, sizeof buffer, file_)) {
            require_io(count <= max - out.size(), "child output exceeds limit");
            out.append(buffer, count);
        }
        require_io(!std::ferror(file_), "child output failed");
        return out;
    }
};
}

std::string home() {
    if (const char* dir = std::getenv("YASS_HOME")) return fs::absolute(dir).string();
    return YASS_HOME;
}

std::string read_text(const std::string& path, size_t max) {
    std::ifstream file(path, std::ios::binary);
    require_io(bool(file), "cannot open " + path);
    std::string data;
    char buffer[8192];
    while (file) {
        file.read(buffer, sizeof buffer);
        const auto count = static_cast<size_t>(file.gcount());
        require_io(count <= max - data.size(), "input exceeds limit: " + path);
        data.append(buffer, count);
    }
    require_io(file.eof() && !file.bad(), "read failed: " + path);
    return data;
}

std::string sha(std::string_view data) {
    unsigned char hash[32];
    char hex[65];
    require_io(mulib_sha256(data.data(), data.size(), hash) != 0, "SHA-256 failed");
    require_io(mulib_hex_encode(hash, sizeof hash, hex, sizeof hex) == 64, "hex failed");
    return hex;
}

std::string process(const std::vector<std::string>& argv, std::string_view input,
                    size_t max, int seconds) {
    require_io(!argv.empty(), "missing tool command");
    TempFile in, out;
    in.load(input);
    std::vector<const char*> args;
    for (const auto& arg : argv) args.push_back(arg.c_str());

    mulib_process_t child;
    mulib_process_init(&child);
    mulib_process_io_t io{in.fd(), out.fd(), -1};
    require_io(mulib_process_spawn(&child, args.front(), args.data(), args.size(), &io) ==
                   MULIB_PROCESS_OK,
               "cannot spawn " + argv.front());
    mulib_process_status_t status{};
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    for (;;) {
        const int rc = mulib_process_wait(&child, &status, 1);
        if (rc == MULIB_PROCESS_OK) break;
        if (rc != MULIB_PROCESS_RUNNING || std::chrono::steady_clock::now() >= end) {
            if (child.pid) mulib_process_terminate(&child, &status);
            throw std::runtime_error("child failed or timed out: " + argv.front());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require_io(status.exited && status.exit_code == 0, "child rejected input: " + argv.front());
    return out.read(max);
}

std::string frontend(const char* grammar, std::string_view source) {
    require_io(source.size() <= 65536 && source.find('\0') == std::string_view::npos,
               "invalid or oversized source");
    const auto root = fs::path(home());
    return process({(root / "../NeoTMG/bin/neotmg").string(), "translate", "--full", "--steps",
                    "1000000", (root / "grammar" / grammar).string()}, source, 65536);
}

Bundle::Bundle(const std::string& output) : destination_(fs::absolute(output)) {
    while (destination_.has_relative_path() && destination_.filename().empty())
        destination_ = destination_.parent_path();
    require_io(fs::symlink_status(destination_).type() == fs::file_type::not_found,
               "output path already exists: " + destination_.string());
    staging_ = (destination_.parent_path() / ".yass-stage-XXXXXX").string();
    if (!mkdtemp(staging_.data())) {
        const int error = errno;
        throw std::system_error(error, std::generic_category(),
                                "cannot stage output " + destination_.string());
    }
    try {
        path_ = fs::path(staging_) / "bundle";
        require_io(fs::create_directory(path_), "cannot create staged bundle");
    } catch (...) {
        cleanup();
        throw;
    }
}

Bundle::~Bundle() { cleanup(); }

void Bundle::cleanup() const {
    std::error_code error;
    fs::remove_all(staging_, error);
}

void Bundle::require_unused(std::string_view name) const {
    require_io(name != "SHA256SUMS" && fs::symlink_status(path_ / name).type() == fs::file_type::not_found,
               "artifact name already in use: " + std::string(name));
}

void Bundle::add(std::string_view name, std::string_view bytes) {
    require_unused(name);
    write(path_ / name, bytes);
    files_.emplace_back(name);
}

void Bundle::add_executable(std::string_view name) {
    const auto executable = path_ / name;
    require_io(fs::is_regular_file(fs::symlink_status(executable)) && access(executable.c_str(), X_OK) == 0,
               "missing generated executable: " + std::string(name));
    files_.emplace_back(name);
}

void Bundle::publish() const {
    const auto checksum = path_ / "SHA256SUMS";
    require_io(fs::symlink_status(checksum).type() == fs::file_type::not_found,
               "artifact name already in use: SHA256SUMS");
    std::string manifest;
    for (const auto& file : files_)
        manifest += sha(read_text((path_ / file).string())) + "  " + file + "\n";
    write(checksum, manifest);

    // A prior existence check alone cannot protect a concurrent writer.
#if defined(__linux__) && defined(SYS_renameat2)
    if (syscall(SYS_renameat2, AT_FDCWD, path_.c_str(), AT_FDCWD, destination_.c_str(), RENAME_NOREPLACE) == 0)
        return;
#elif defined(__APPLE__) && defined(RENAME_EXCL)
    if (renamex_np(path_.c_str(), destination_.c_str(), RENAME_EXCL) == 0) return;
#else
    throw std::runtime_error("atomic no-replace directory publication is unavailable");
#endif
    const int error = errno;
    throw std::system_error(error, std::generic_category(), "cannot publish output " + destination_.string());
}
}
