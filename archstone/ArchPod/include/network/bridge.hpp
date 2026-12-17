#ifndef DOMPOD_NETWORK_BRIDGE_HPP
#define DOMPOD_NETWORK_BRIDGE_HPP

#include <string>
#include <vector>

namespace dompod {
namespace network {

struct BridgeConfig {
    std::string name;
    std::string subnet;
    std::string gateway;
    bool enable_ipv6 = false;
};

class Bridge {
public:
    explicit Bridge(const BridgeConfig &config);
    int create();
    int destroy();
    int connect(const std::string &container_id, const std::string &ifname);
    int disconnect(const std::string &container_id, const std::string &ifname);

private:
    BridgeConfig config_;
    std::string bridge_ifname_;
    bool created_ = false;
};

} // namespace network
} // namespace dompod

#endif
