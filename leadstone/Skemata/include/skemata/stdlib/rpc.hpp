#ifndef SKEMATA_STDLIB_RPC_HPP
#define SKEMATA_STDLIB_RPC_HPP

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace skemata::rpc {

// Strings carry uninterpreted bytes, including NULs, as in skemata::Engine.
inline constexpr std::size_t max_payload_size = 1024 * 1024;
inline constexpr std::size_t max_method_size = 255;
inline constexpr std::size_t frame_header_size = 22;
inline constexpr std::size_t max_frame_size = frame_header_size + max_method_size + max_payload_size;

enum class Status : std::uint16_t {
    ok = 0,
    bad_request = 1,
    method_not_found = 2,
    invalid_argument = 3,
    internal_error = 4,
    resource_exhausted = 5,
};

struct Request {
    std::uint64_t id;
    std::string method;
    std::string payload;
};

struct Result {
    Status status = Status::ok;
    std::string payload;
};

struct Reply {
    std::uint64_t id;
    Result result;
};

class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Wire v1: "SKRP", u8 version, u8 kind (1 request / 2 reply), u16 status,
// u64 id, u16 method length, u32 payload length, then method and payload.
// Integers are big endian. Requests have status ok and a nonzero id. Their
// method names use visible ASCII (0x21..0x7e). Replies have no method; id 0
// is reserved for bad_request when the request id could not be read.
std::string encode_request(const Request& request);
std::string encode_reply(const Reply& reply);
Request decode_request(std::string_view frame);
Reply decode_reply(std::string_view frame);

class Dispatcher {
public:
    using Handler = std::function<Result(std::string_view payload)>;

    // Reject invalid names, empty handlers, or duplicate registrations.
    void register_method(std::string name, Handler handler);
    // Execute a handler synchronously. Its payload view expires on return.
    // The dispatcher may be shared if registration is complete and handlers
    // support concurrent invocation.
    std::string dispatch(std::string_view frame) const;

private:
    std::map<std::string, Handler, std::less<>> methods_;
};

class Client {
public:
    using Exchange = std::function<std::string(std::string_view request_frame)>;

    explicit Client(Exchange exchange);
    // One outstanding call per client. Remote status is returned in Result;
    // invalid framing or a mismatched reply id throws ProtocolError.
    Result call(std::string_view method, std::string_view payload = {});

private:
    Exchange exchange_;
    std::uint64_t next_id_ = 1;
};

} // namespace skemata::rpc

#endif
