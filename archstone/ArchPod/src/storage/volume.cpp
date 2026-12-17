#include "storage/volume.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <filesystem>
#include <algorithm>

namespace dompod {
namespace storage {

VolumeManager::VolumeManager(const std::string &root_path) : root_(root_path) { util::create_directories(root_); }
static bool valid_name(const std::string &name) {
    return !name.empty() && name != "." && name != ".." &&
           name.find('/') == std::string::npos && name.find('\\') == std::string::npos &&
           std::all_of(name.begin(), name.end(), [](unsigned char c){ return c >= 0x20 && c != 0x7f; });
}
int VolumeManager::create(const std::string &name, const std::string &driver) {
    if (!valid_name(name) || driver.empty() || driver.find_first_of("/\\") != std::string::npos) return -1;
    auto p = volume_path(name); if (util::file_exists(p)) return -1;
    return util::create_directories(p) == 0 ? util::write_file(p + "/driver", driver) : -1;
}
int VolumeManager::remove(const std::string &name, bool force) {
    if (!valid_name(name)) return -1;
    std::error_code ec; auto p = volume_path(name);
    if (!std::filesystem::exists(p, ec)) return -1;
    if (force) { std::filesystem::remove_all(p, ec); return ec ? -1 : 0; }
    if (!std::filesystem::is_empty(p, ec)) return -1;
    return std::filesystem::remove(p, ec) && !ec ? 0 : -1;
}
std::string VolumeManager::mountpoint(const std::string &name) const { return volume_path(name); }
std::vector<VolumeInfo> VolumeManager::list() {
    std::vector<VolumeInfo> out; std::error_code ec;
    for (const auto &e : std::filesystem::directory_iterator(root_, ec)) if (e.is_directory()) {
        auto n=e.path().filename().string(); out.push_back({n, util::read_file((e.path()/ "driver").string()), e.path().string(), 0});
    } return out;
}
std::string VolumeManager::volume_path(const std::string &id) const { return root_ + "/" + id; }

} // namespace storage
} // namespace dompod
