#ifndef DOMPOD_IMAGE_DISTRIBUTION_HPP
#define DOMPOD_IMAGE_DISTRIBUTION_HPP

#include <string>
#include <vector>
#include <map>
#include <nlohmann/json_fwd.hpp>

namespace dompod {
namespace image {

struct RegistryAuth {
    std::string username;
    std::string password;
    std::string registry;
};

class Distribution {
public:
    int pull(const std::string &image_ref);
    int push(const std::string &image_ref);
    int login(const std::string &registry, const std::string &username,
              const std::string &password);
    int logout(const std::string &registry);

private:
    std::map<std::string, RegistryAuth> auth_;
    std::string resolve_reference(const std::string &ref);
    std::string fetch_manifest(const std::string &repo, const std::string &digest);
    int fetch_blob(const std::string &repo, const std::string &digest,
                   const std::string &output_path);
};

} // namespace image
} // namespace dompod

#endif
