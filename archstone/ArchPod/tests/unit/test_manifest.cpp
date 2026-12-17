#include "image/manifest.hpp"
#include <cassert>
#include <iostream>

int main() {
    nlohmann::json j;
    j["schemaVersion"] = 2;
    j["mediaType"] = "application/vnd.oci.image.manifest.v1+json";
    j["config"]["mediaType"] = "application/vnd.oci.image.config.v1+json";
    j["config"]["digest"] = "sha256:abc123";
    j["config"]["size"] = 1024;

    auto manifest = dompod::image::ImageManifest::from_json(j);
    assert(manifest.schema_version == 2);
    assert(manifest.config.digest == "sha256:abc123");

    auto roundtrip = manifest.to_json();
    assert(roundtrip["schemaVersion"] == 2);

    std::cout << "test_manifest: PASSED" << std::endl;
    return 0;
}
