#include "network/bridge.hpp"
#include "util/logging.hpp"
#include <algorithm>

namespace dompod {
namespace network {

Bridge::Bridge(const BridgeConfig &config) : config_(config), bridge_ifname_(config.name) {}

int Bridge::create() {
    auto logger = util::get_logger("network");
    logger->info("Creating bridge: {}", config_.name);
    if (config_.name.empty() || config_.name.size() > 15 ||
        config_.name.find_first_of("/\\ ") != std::string::npos || created_) return -1;
    created_ = true;
    return 0;
}

int Bridge::destroy() {
    auto logger = util::get_logger("network");
    logger->info("Destroying bridge: {}", config_.name);
    if (!created_) return -1;
    created_ = false;
    return 0;
}

int Bridge::connect(const std::string &container_id, const std::string &ifname) {
    auto logger = util::get_logger("network");
    logger->info("Connecting {} to bridge via {}", container_id, ifname);
    return created_ && !container_id.empty() && !ifname.empty() ? 0 : -1;
}

int Bridge::disconnect(const std::string &container_id, const std::string &ifname) {
    auto logger = util::get_logger("network");
    logger->info("Disconnecting {} from bridge via {}", container_id, ifname);
    return created_ && !container_id.empty() && !ifname.empty() ? 0 : -1;
}

} // namespace network
} // namespace dompod
