#include "util/file.hpp"
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <fstream>
#include <cstdio>
#include <cerrno>
#include <filesystem>

namespace dompod {
namespace util {

bool file_exists(const std::string &path) {
    if (path.empty()) return false;
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

bool is_directory(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

int create_directory(const std::string &path, mode_t mode) {
    if (path.empty()) return -1;
    if (mkdir(path.c_str(), mode) != 0) {
        if (errno != EEXIST) return -1;
        return is_directory(path) ? 0 : -1;
    }
    return 0;
}

int create_directories(const std::string &path, mode_t mode) {
    if (path.empty()) return -1;
    // mkdir applies the requested mode and umask to every new component.
    // Existing directories retain their permissions.
    std::filesystem::path current;
    for (const auto &part : std::filesystem::path(path)) {
        current /= part;
        if (create_directory(current.string(), mode) != 0) return -1;
    }
    return 0;
}

int remove_file(const std::string &path) {
    if (path.empty()) return -1;
    return unlink(path.c_str());
}

int remove_directory(const std::string &path) {
    if (path.empty()) return -1;
    return rmdir(path.c_str());
}

std::string read_file(const std::string &path) {
    if (path.empty()) return {};
    std::ifstream ifs(path);
    return std::string((std::istreambuf_iterator<char>(ifs)),
                       std::istreambuf_iterator<char>());
}

int write_file(const std::string &path, const std::string &data) {
    if (path.empty()) return -1;
    auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty() && create_directories(parent.string()) != 0) return -1;
    std::ofstream ofs(path);
    ofs << data;
    ofs.close();
    return ofs.good() ? 0 : -1;
}

std::vector<uint8_t> read_binary_file(const std::string &path) {
    if (path.empty()) return {};
    std::ifstream ifs(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(ifs)),
                                 std::istreambuf_iterator<char>());
}

int write_binary_file(const std::string &path, const std::vector<uint8_t> &data) {
    if (path.empty()) return -1;
    auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty() && create_directories(parent.string()) != 0) return -1;
    std::ofstream ofs(path, std::ios::binary);
    ofs.write(reinterpret_cast<const char *>(data.data()), data.size());
    ofs.close();
    return ofs.good() ? 0 : -1;
}

std::string temp_directory() {
    char tmpl[] = "/tmp/dompod-XXXXXX";
    if (mkdtemp(tmpl)) return tmpl;
    return "";
}

std::string temp_file(const std::string &prefix) {
    std::string tmpl = "/tmp/" + prefix + "-XXXXXX";
    int fd = mkstemp(tmpl.data());
    if (fd >= 0) {
        close(fd);
        return tmpl;
    }
    return "";
}

} // namespace util
} // namespace dompod
