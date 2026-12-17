#include "image/storage.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <algorithm>

namespace dompod {
namespace image {

Storage::Storage(const std::string &root_path) : root_(root_path) {
    util::create_directories(root_ + "/blobs");
    util::create_directories(root_ + "/manifests");
}

static bool safe_component(const std::string &value) {
    if (value.empty() || value == "." || value == "..") return false;
    if (value.find('/') != std::string::npos || value.find('\\') != std::string::npos) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return c >= 0x20 && c != 0x7f;
    });
}

std::string Storage::store_blob(const std::string &digest,
                                 const std::vector<uint8_t> &data) {
    if (!safe_component(digest)) return {};
    auto path = blob_path(digest);
    return util::write_binary_file(path, data) == 0 ? digest : std::string{};
}

bool Storage::has_blob(const std::string &digest) const {
    return safe_component(digest) && util::file_exists(blob_path(digest));
}

std::vector<uint8_t> Storage::get_blob(const std::string &digest) const {
    return has_blob(digest) ? util::read_binary_file(blob_path(digest)) : std::vector<uint8_t>{};
}

std::string Storage::store_manifest(const std::string &name,
                                     const std::string &reference,
                                     const nlohmann::json &manifest) {
    if (!safe_component(name) || (!reference.empty() && !safe_component(reference))) return {};
    auto path = manifest_path(name + "@" + (reference.empty() ? "latest" : reference));
    if (util::write_file(path, manifest.dump(2)) != 0) return {};
    return name;
}

nlohmann::json Storage::get_manifest(const std::string &name,
                                      const std::string &reference) {
    if (!safe_component(name) || (!reference.empty() && !safe_component(reference))) return {};
    auto content = util::read_file(manifest_path(name + "@" + (reference.empty() ? "latest" : reference)));
    if (content.empty()) return {};
    try { return nlohmann::json::parse(content); } catch (...) { return {}; }
}

std::vector<std::string> Storage::list_images() {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto &e : std::filesystem::directory_iterator(root_ + "/manifests", ec))
        if (e.is_regular_file()) out.push_back(e.path().filename().string());
    return out;
}

void Storage::delete_image(const std::string &name, bool force) {
    if (!safe_component(name)) return;
    if (force) {
        std::error_code ec;
        for (const auto &e : std::filesystem::directory_iterator(root_ + "/manifests", ec)) {
            if (!ec && e.path().filename().string().rfind(name + "@", 0) == 0)
                std::filesystem::remove(e.path(), ec);
        }
    } else {
        util::remove_file(manifest_path(name + "@latest"));
    }
}

std::string Storage::blob_path(const std::string &digest) const {
    return root_ + "/blobs/" + digest;
}

std::string Storage::manifest_path(const std::string &name) const {
    return root_ + "/manifests/" + name;
}

} // namespace image
} // namespace dompod
