#include <shiba30/frontend_providers.hpp>
#include <stdexcept>

namespace shiba30::frontend {
provider_install process_parser(std::string, std::vector<std::string>, provider_limits) {
    throw std::runtime_error("external parser processes unavailable in this build");
}
provider_install process_checker(std::string, std::vector<std::string>, provider_limits) {
    throw std::runtime_error("external checker processes unavailable in this build");
}
}
