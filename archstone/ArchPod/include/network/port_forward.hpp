#ifndef DOMPOD_NETWORK_PORT_FORWARD_HPP
#define DOMPOD_NETWORK_PORT_FORWARD_HPP

#include <string>
#include <vector>
#include <cstdint>

namespace dompod {
namespace network {

struct PortMapping {
    std::string host_ip;
    uint16_t host_port;
    uint16_t container_port;
    std::string protocol = "tcp";
};

class PortForwarder {
public:
    int add_rule(const PortMapping &mapping);
    int remove_rule(const PortMapping &mapping);
    int list_rules(std::vector<PortMapping> &mappings);

private:
    std::vector<PortMapping> rules_;
    int apply_iptables(const PortMapping &mapping, bool add);
};

} // namespace network
} // namespace dompod

#endif
