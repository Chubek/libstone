#ifndef DOMPOD_NETWORK_SLIRP_HPP
#define DOMPOD_NETWORK_SLIRP_HPP

#include <string>
#include <memory>
#include <cstdint>

namespace dompod {
namespace network {

class SlirpNetwork {
public:
    SlirpNetwork();
    ~SlirpNetwork();
    int start(const std::string &netns_path);
    int stop();
    int add_hostfwd(const std::string &proto, uint16_t host_port,
                    uint16_t guest_port);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace network
} // namespace dompod

#endif
