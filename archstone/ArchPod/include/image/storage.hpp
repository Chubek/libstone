#ifndef DOMPOD_IMAGE_STORAGE_HPP
#define DOMPOD_IMAGE_STORAGE_HPP

#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace dompod {
namespace image {

class Storage {
public:
    explicit Storage(const std::string &root_path);
    std::string store_blob(const std::string &digest, const std::vector<uint8_t> &data);
    bool has_blob(const std::string &digest) const;
    std::vector<uint8_t> get_blob(const std::string &digest) const;
    std::string store_manifest(const std::string &name, const std::string &reference,
                               const nlohmann::json &manifest);
    nlohmann::json get_manifest(const std::string &name, const std::string &reference);
    std::vector<std::string> list_images();
    void delete_image(const std::string &name, bool force = false);

private:
    std::string root_;
    std::string blob_path(const std::string &digest) const;
    std::string manifest_path(const std::string &name) const;
};

} // namespace image
} // namespace dompod

#endif
