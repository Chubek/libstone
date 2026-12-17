#include "storage/layer.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <filesystem>
#include <algorithm>

namespace dompod {
namespace storage {

static bool valid_layer_id(const std::string &id) {
    return !id.empty() && id != "." && id != ".." &&
           id.find_first_of("/\\") == std::string::npos &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) {
               return c >= 0x20 && c != 0x7f;
           });
}

LayerStore::LayerStore(const std::string &root_path) : root_(root_path) { util::create_directories(root_); }
int LayerStore::extract_layer(const std::string &digest, const std::string &target_dir) {
    if (!valid_layer_id(digest) || target_dir.empty()) return -1;
    auto src = root_ + "/blobs/" + digest;
    if (!util::file_exists(src) || util::create_directories(target_dir) != 0) return -1;
    std::error_code ec;
    std::filesystem::copy(src, std::filesystem::path(target_dir) / digest,
                          std::filesystem::copy_options::overwrite_existing, ec);
    return ec ? -1 : 0;
}
int LayerStore::apply_layer(const std::string &layer_id, const std::string &mountpoint) {
    if (!valid_layer_id(layer_id) ||
        !util::is_directory(layer_path(layer_id)) || util::create_directories(mountpoint) != 0) return -1;
    std::error_code ec;
    std::filesystem::copy(layer_path(layer_id), mountpoint,
                          std::filesystem::copy_options::recursive |
                          std::filesystem::copy_options::copy_symlinks |
                          std::filesystem::copy_options::overwrite_existing, ec);
    return ec ? -1 : 0;
}
int LayerStore::remove_layer(const std::string &layer_id) {
    if (!valid_layer_id(layer_id)) return -1;
    std::error_code ec;
    return std::filesystem::remove_all(layer_path(layer_id), ec) > 0 && !ec ? 0 : -1;
}
std::vector<LayerInfo> LayerStore::list_layers() {
    std::vector<LayerInfo> out; std::error_code ec;
    for (const auto &e : std::filesystem::directory_iterator(root_, ec))
        if (e.is_directory() && e.path().filename() != "blobs")
            out.push_back({e.path().filename().string(), "", "", 0, ""});
    return out;
}
std::string LayerStore::layer_path(const std::string &id) const { return root_ + "/" + id; }

} // namespace storage
} // namespace dompod
