#ifndef SKEMATA_STDLIB_NNG_HPP
#define SKEMATA_STDLIB_NNG_HPP

#include "skemata/stdlib/rpc.hpp"

#include <chrono>
#include <memory>

namespace skemata::rpc {

bool nng_available() noexcept;

class TransportError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Synchronous, cooked NNG REQ/REP for trusted endpoints (e.g. inproc://,
// ipc:// or tcp://). RPC provides no authentication or encryption.
// Constructing either endpoint throws TransportError if NNG was disabled.
// Use each endpoint from one thread at a time.
class NngClient {
public:
    // Dial asynchronously. The positive timeout applies to each send and
    // receive separately; a timeout does not imply the handler did not run.
    explicit NngClient(std::string_view url,
        std::chrono::milliseconds timeout = std::chrono::seconds{5});
    ~NngClient();

    Result call(std::string_view method, std::string_view payload = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class NngServer {
public:
    explicit NngServer(std::string_view url,
        std::chrono::milliseconds timeout = std::chrono::seconds{5});
    ~NngServer();

    // Wait for and dispatch one request. Return false on idle timeout.
    // The timeout also applies to the reply send, but not to handler execution.
    bool serve_once(const Dispatcher& dispatcher);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace skemata::rpc

#endif
