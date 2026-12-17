#include "network/slirp.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace network {

struct SlirpNetwork::Impl {
    std::string netns;
    bool running = false;
};

SlirpNetwork::SlirpNetwork() : impl_(std::make_unique<Impl>()) {}

SlirpNetwork::~SlirpNetwork() = default;

int SlirpNetwork::start(const std::string &netns_path) {
    auto logger = util::get_logger("network");
    logger->info("Starting slirp network for: {}", netns_path);
    if (netns_path.empty() || impl_->running) return -1;
    impl_->netns = netns_path;
    impl_->running = true;
    return 0;
}

int SlirpNetwork::stop() {
    auto logger = util::get_logger("network");
    logger->info("Stopping slirp network");
    if (!impl_->running) return -1;
    impl_->running = false;
    impl_->netns.clear();
    return 0;
}

int SlirpNetwork::add_hostfwd(const std::string &proto, uint16_t host_port,
                               uint16_t guest_port) {
    auto logger = util::get_logger("network");
    logger->info("Slirp hostfwd: {}:{}->{}", proto, host_port, guest_port);
    if (!impl_->running || (proto != "tcp" && proto != "udp") ||
        host_port == 0 || guest_port == 0) return -1;
    return 0;
}

} // namespace network
} // namespace dompod
