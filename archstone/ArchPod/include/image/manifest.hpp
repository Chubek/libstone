#ifndef DOMPOD_IMAGE_MANIFEST_HPP
#define DOMPOD_IMAGE_MANIFEST_HPP

#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace dompod {
namespace image {

struct LayerDescriptor {
    std::string media_type;
    std::string digest;
    int64_t size;
    std::vector<std::string> urls;
};

struct Platform {
    std::string architecture;
    std::string os;
    std::string variant;
};

struct ImageManifest {
    int schema_version;
    std::string media_type;
    Platform platform;
    LayerDescriptor config;
    std::vector<LayerDescriptor> layers;
    std::vector<std::string> annotations;

    static ImageManifest from_json(const nlohmann::json &j);
    nlohmann::json to_json() const;
};

struct ManifestList {
    int schema_version;
    std::string media_type;
    std::vector<ImageManifest> manifests;

    static ManifestList from_json(const nlohmann::json &j);
    nlohmann::json to_json() const;
};

} // namespace image
} // namespace dompod

#endif
