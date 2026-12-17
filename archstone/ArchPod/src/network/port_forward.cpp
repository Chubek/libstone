#include "network/port_forward.hpp"
#include "util/logging.hpp"
#include <algorithm>

namespace dompod {
namespace network {

int PortForwarder::add_rule(const PortMapping &mapping) {
    if (mapping.host_port == 0 || mapping.container_port == 0 ||
        (mapping.protocol != "tcp" && mapping.protocol != "udp")) return -1;
    for (const auto &r : rules_) if (r.host_ip==mapping.host_ip && r.host_port==mapping.host_port && r.protocol==mapping.protocol) return -1;
    auto logger = util::get_logger("network");
    logger->info("Adding port forward: {}:{}->{}",
                 mapping.host_port, mapping.protocol, mapping.container_port);
    if (apply_iptables(mapping, true) != 0) return -1;
    rules_.push_back(mapping); return 0;
}

int PortForwarder::remove_rule(const PortMapping &mapping) {
    auto logger = util::get_logger("network");
    logger->info("Removing port forward: {}", mapping.host_port);
    auto it = std::find_if(rules_.begin(), rules_.end(), [&](const auto &r){ return r.host_ip==mapping.host_ip && r.host_port==mapping.host_port && r.container_port==mapping.container_port && r.protocol==mapping.protocol; });
    if (it == rules_.end()) return -1;
    if (apply_iptables(mapping, false) != 0) return -1;
    rules_.erase(it); return 0;
}

int PortForwarder::list_rules(std::vector<PortMapping> &mappings) {
    mappings = rules_;
    return 0;
}

int PortForwarder::apply_iptables(const PortMapping &mapping, bool add) {
    (void)mapping; (void)add; return 0;
}

} // namespace network
} // namespace dompod
