#include "storage/overlay.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <filesystem>
#include <algorithm>

namespace dompod {
namespace storage {

OverlayFS::OverlayFS(const std::string &work_dir) : work_dir_(work_dir) { util::create_directories(work_dir_); }
int OverlayFS::mount(const std::string &lower_dir, const std::string &upper_dir, const std::string &target) {
    if (!util::is_directory(lower_dir) || !util::is_directory(upper_dir)) return -1;
    return util::create_directories(target);
}
int OverlayFS::umount(const std::string &target) { return util::is_directory(target) ? 0 : -1; }
int OverlayFS::snapshot(const std::string &source, const std::string &dest) {
    if (!util::is_directory(source) || dest.empty()) return -1;
    std::error_code ec;
    auto source_path = std::filesystem::weakly_canonical(source, ec);
    if (ec) return -1;
    auto dest_path = std::filesystem::weakly_canonical(dest, ec);
    if (ec) return -1;
    // Reject equality and containment in either direction before deleting
    // anything, including paths that alias each other through symlinks.
    auto [source_end, dest_end] = std::mismatch(source_path.begin(), source_path.end(),
                                               dest_path.begin(), dest_path.end());
    if (source_end == source_path.end() || dest_end == dest_path.end()) return -1;
    std::filesystem::remove_all(dest, ec);
    if (ec) return -1;
    std::filesystem::create_directories(dest, ec);
    if (ec) return -1;
    std::filesystem::copy(source, dest,
                          std::filesystem::copy_options::recursive |
                          std::filesystem::copy_options::copy_symlinks |
                          std::filesystem::copy_options::overwrite_existing, ec);
    return ec ? -1 : 0;
}

} // namespace storage
} // namespace dompod
