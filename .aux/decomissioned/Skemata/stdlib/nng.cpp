#include "skemata/stdlib/nng.hpp"

#ifdef SKEMATA_WITH_NNG

#include <nng/nng.h>
#if NNG_MAJOR_VERSION < 2
#include <nng/protocol/reqrep0/rep.h>
#include <nng/protocol/reqrep0/req.h>
#endif

#include <limits>

namespace skemata::rpc {
namespace {

void check(int error, const char* operation)
{
    if (error != 0)
        throw TransportError(std::string(operation) + ": " +
            nng_strerror(static_cast<decltype(NNG_ETIMEDOUT)>(error)));
}

class Socket {
public:
    explicit Socket(bool requester)
    {
        check(requester ? nng_req0_open(&socket) : nng_rep0_open(&socket),
            requester ? "Open NNG REQ socket" : "Open NNG REP socket");
    }

    ~Socket()
    {
#if NNG_MAJOR_VERSION >= 2
        nng_socket_close(socket);
#else
        nng_close(socket);
#endif
    }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    nng_socket socket{};
};

class Context {
public:
    explicit Context(nng_socket socket) { check(nng_ctx_open(&context, socket), "Open NNG context"); }
    ~Context() { nng_ctx_close(context); }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    nng_ctx context{};
};

using Message = std::unique_ptr<nng_msg, decltype(&nng_msg_free)>;
using Aio = std::unique_ptr<nng_aio, decltype(&nng_aio_free)>;

Aio make_aio(nng_duration timeout)
{
    nng_aio* aio = nullptr;
    check(nng_aio_alloc(&aio, nullptr, nullptr), "Allocate NNG I/O");
    nng_aio_set_timeout(aio, timeout);
    return {aio, nng_aio_free};
}

void send(nng_ctx context, nng_aio* aio, std::string_view bytes)
{
    nng_msg* message = nullptr;
    check(nng_msg_alloc(&message, 0), "Allocate NNG message");
    Message owned(message, nng_msg_free);
    check(nng_msg_append(message, bytes.data(), bytes.size()), "Build NNG message");
    nng_aio_set_msg(aio, message);
    nng_ctx_send(context, aio);
    nng_aio_wait(aio);
    const auto error = nng_aio_result(aio);
    nng_aio_set_msg(aio, nullptr);
    if (error == 0)
        owned.release(); // NNG owns the message after a successful send.
    check(error, "Send NNG message");
}

Message receive(nng_ctx context, nng_aio* aio, bool allow_idle = false)
{
    nng_ctx_recv(context, aio);
    nng_aio_wait(aio);
    const auto error = nng_aio_result(aio);
    if (!allow_idle || error != NNG_ETIMEDOUT)
        check(error, "Receive NNG message");
    Message message(nng_aio_get_msg(aio), nng_msg_free);
    nng_aio_set_msg(aio, nullptr);
    return message;
}

std::string_view body(const Message& message)
{
    const auto size = nng_msg_len(message.get());
    if (size == 0)
        return {};
    return {static_cast<const char*>(nng_msg_body(message.get())), size};
}

struct Endpoint {
    Endpoint(std::string_view url, std::chrono::milliseconds limit, bool requester)
        : socket(requester)
    {
        if (url.empty() || url.find('\0') != std::string_view::npos)
            throw std::invalid_argument("Invalid NNG endpoint URL");
        if (limit.count() <= 0 || limit.count() > std::numeric_limits<nng_duration>::max())
            throw std::invalid_argument("NNG timeout must be a positive NNG duration in milliseconds");
        timeout = static_cast<nng_duration>(limit.count());
        // Stream transports count the cooked REQ/REP request id in the wire length.
        check(nng_socket_set_size(socket.socket, NNG_OPT_RECVMAXSZ,
                  max_frame_size + sizeof(std::uint32_t)),
            "Set NNG receive size limit");

        const std::string address(url);
        if (requester) {
            check(nng_socket_set_ms(socket.socket, NNG_OPT_REQ_RESENDTIME, NNG_DURATION_INFINITE),
                "Disable NNG request retransmission timer");
            check(nng_dial(socket.socket, address.c_str(), nullptr, NNG_FLAG_NONBLOCK), "Dial NNG");
        } else {
            check(nng_listen(socket.socket, address.c_str(), nullptr, 0), "Listen on NNG");
        }
    }

    Socket socket;
    nng_duration timeout{};
};

} // namespace

struct NngClient::Impl {
    Impl(std::string_view url, std::chrono::milliseconds timeout)
        : endpoint(url, timeout, true), client([this](std::string_view frame) {
            const Context context(endpoint.socket.socket);
            const auto aio = make_aio(endpoint.timeout);
            send(context.context, aio.get(), frame);
            const auto reply = receive(context.context, aio.get());
            const auto bytes = body(reply);
            if (bytes.size() > max_frame_size)
                throw ProtocolError("NNG RPC reply exceeds the frame size limit");
            return std::string(bytes);
        }) {}

    Endpoint endpoint;
    Client client;
};

struct NngServer::Impl {
    Impl(std::string_view url, std::chrono::milliseconds timeout) : endpoint(url, timeout, false) {}
    Endpoint endpoint;
};

bool nng_available() noexcept { return true; }

NngClient::NngClient(std::string_view url, std::chrono::milliseconds timeout)
    : impl_(std::make_unique<Impl>(url, timeout)) {}

Result NngClient::call(std::string_view method, std::string_view payload)
{
    return impl_->client.call(method, payload);
}

NngServer::NngServer(std::string_view url, std::chrono::milliseconds timeout)
    : impl_(std::make_unique<Impl>(url, timeout)) {}

bool NngServer::serve_once(const Dispatcher& dispatcher)
{
    const auto& endpoint = impl_->endpoint;
    const Context context(endpoint.socket.socket);
    const auto aio = make_aio(endpoint.timeout);
    const auto request = receive(context.context, aio.get(), true);
    if (!request)
        return false;
    send(context.context, aio.get(), dispatcher.dispatch(body(request)));
    return true;
}

} // namespace skemata::rpc

#else

namespace skemata::rpc {
namespace {

[[noreturn]] void unavailable()
{
    throw TransportError("NNG transport is not available in this Skemata build");
}

} // namespace

struct NngClient::Impl {};
struct NngServer::Impl {};

bool nng_available() noexcept { return false; }

NngClient::NngClient(std::string_view, std::chrono::milliseconds) { unavailable(); }
Result NngClient::call(std::string_view, std::string_view) { unavailable(); }
NngServer::NngServer(std::string_view, std::chrono::milliseconds) { unavailable(); }
bool NngServer::serve_once(const Dispatcher&) { unavailable(); }

} // namespace skemata::rpc

#endif

namespace skemata::rpc {

NngClient::~NngClient() = default;
NngServer::~NngServer() = default;

} // namespace skemata::rpc
