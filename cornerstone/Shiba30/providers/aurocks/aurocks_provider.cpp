#include <shiba30/frontend_providers.hpp>
namespace shiba30::frontend {
provider_install aurocks_parser(std::string name,std::string executable,provider_limits limits) {
    return process_parser(std::move(name),{std::move(executable)},limits);
}
}
