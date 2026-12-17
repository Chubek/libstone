#include "image/manifest.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace image {

ImageManifest ImageManifest::from_json(const nlohmann::json &j) {
    ImageManifest m{};
    m.schema_version = j.value("schemaVersion", 2);
    m.media_type = j.value("mediaType", "");

    if (j.contains("platform") && j["platform"].is_object()) {
        m.platform.architecture = j["platform"].value("architecture", "");
        m.platform.os = j["platform"].value("os", "");
        m.platform.variant = j["platform"].value("variant", "");
    }
    if (j.contains("config") && j["config"].is_object()) {
        m.config.media_type = j["config"].value("mediaType", "");
        m.config.digest = j["config"].value("digest", "");
        m.config.size = j["config"].value("size", 0);
    }

    if (j.contains("layers") && j["layers"].is_array()) {
        for (const auto &layer : j["layers"]) {
            if (!layer.is_object()) continue;
            LayerDescriptor ld{};
            ld.media_type = layer.value("mediaType", "");
            ld.digest = layer.value("digest", "");
            ld.size = layer.value("size", 0);
            if (!ld.digest.empty()) {
                if (layer.contains("urls") && layer["urls"].is_array())
                    ld.urls = layer["urls"].get<std::vector<std::string>>();
                m.layers.push_back(std::move(ld));
            }
        }
    }
    if (j.contains("annotations") && j["annotations"].is_object()) {
        for (auto it = j["annotations"].begin(); it != j["annotations"].end(); ++it)
            m.annotations.push_back(it.key() + "=" + it.value().get<std::string>());
    }

    return m;
}

nlohmann::json ImageManifest::to_json() const {
    nlohmann::json j;
    j["schemaVersion"] = schema_version;
    j["mediaType"] = media_type;
    if (!platform.os.empty() || !platform.architecture.empty()) {
        j["platform"] = {{"architecture", platform.architecture}, {"os", platform.os}};
        if (!platform.variant.empty()) j["platform"]["variant"] = platform.variant;
    }
    if (!config.media_type.empty() || !config.digest.empty() || config.size != 0) {
        j["config"]["mediaType"] = config.media_type;
        j["config"]["digest"] = config.digest;
        j["config"]["size"] = config.size;
    }
    for (const auto &layer : layers) {
        nlohmann::json lj;
        lj["mediaType"] = layer.media_type;
        lj["digest"] = layer.digest;
        lj["size"] = layer.size;
        if (!layer.urls.empty()) lj["urls"] = layer.urls;
        j["layers"].push_back(lj);
    }
    if (!annotations.empty()) {
        nlohmann::json a = nlohmann::json::object();
        for (const auto &entry : annotations) {
            auto pos = entry.find('=');
            if (pos != std::string::npos) a[entry.substr(0, pos)] = entry.substr(pos + 1);
        }
        if (!a.empty()) j["annotations"] = std::move(a);
    }
    return j;
}

ManifestList ManifestList::from_json(const nlohmann::json &j) {
    ManifestList ml{};
    ml.schema_version = j.value("schemaVersion", 2);
    ml.media_type = j.value("mediaType", "");
    if (j.contains("manifests") && j["manifests"].is_array()) {
        for (const auto &m : j["manifests"]) {
            ml.manifests.push_back(ImageManifest::from_json(m));
        }
    }
    return ml;
}

nlohmann::json ManifestList::to_json() const {
    nlohmann::json j;
    j["schemaVersion"] = schema_version;
    j["mediaType"] = media_type;
    for (const auto &m : manifests) {
        j["manifests"].push_back(m.to_json());
    }
    return j;
}

} // namespace image
} // namespace dompod
