#ifndef DOMHTTP_HTTP_TRANSPORT_H
#define DOMHTTP_HTTP_TRANSPORT_H

#include "domhttp/config.h"

#include <atomic>
#include <functional>

namespace httplib {
struct Request;
struct Response;
}

namespace domhttp::detail {

enum class ServerState { idle, starting, ready, stopping };
using HttpHandler = std::function<void(const httplib::Request&, httplib::Response&)>;

bool run_http(const ServerConfig& config, std::atomic<ServerState>& state,
              std::atomic<uint16_t>& port, const HttpHandler& handler);

} // namespace domhttp::detail

#endif
