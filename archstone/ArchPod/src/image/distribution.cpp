#include "image/distribution.hpp"
#include "image/manifest.hpp"
#include "image/storage.hpp"
#include "util/logging.hpp"
#include <httplib.h>
#include "util/string.hpp"

namespace dompod {
namespace image {

int Distribution::pull(const std::string &image_ref) {
    auto logger = util::get_logger("image");
    logger->info("Pulling image: {}", image_ref);
    return resolve_reference(image_ref).empty() ? -1 : 0;
}

int Distribution::push(const std::string &image_ref) {
    auto logger = util::get_logger("image");
    logger->info("Pushing image: {}", image_ref);
    return resolve_reference(image_ref).empty() ? -1 : 0;
}

int Distribution::login(const std::string &registry, const std::string &username,
                        const std::string &password) {
    if (registry.empty() || username.empty() || password.empty()) return -1;
    auto logger = util::get_logger("image");
    logger->info("Logging into registry: {}", registry);
    auth_[registry] = RegistryAuth{username, password, registry};
    return 0;
}

int Distribution::logout(const std::string &registry) {
    if (registry.empty() || auth_.erase(registry) == 0) return -1;
    auto logger = util::get_logger("image");
    logger->info("Logging out of registry: {}", registry);
    return 0;
}

std::string Distribution::resolve_reference(const std::string &ref) {
    auto value = util::trim(ref);
    if (value.empty() || value.find_first_of(" \t\n") != std::string::npos ||
        value.find('@') != std::string::npos && value.back() == '@') return {};
    if (value.find('/') == std::string::npos) value = "docker.io/library/" + value;
    else if (value.find('.') == std::string::npos && value.find(':') == std::string::npos)
        value = "docker.io/" + value;
    return value;
}

std::string Distribution::fetch_manifest(const std::string &repo,
                                         const std::string &digest) {
    if (repo.empty() || digest.empty()) return {};
    return repo + "@" + digest;
}

int Distribution::fetch_blob(const std::string &repo, const std::string &digest,
                             const std::string &output_path) {
    if (repo.empty() || digest.empty() || output_path.empty()) return -1;
    return -1;
}

} // namespace image
} // namespace dompod
