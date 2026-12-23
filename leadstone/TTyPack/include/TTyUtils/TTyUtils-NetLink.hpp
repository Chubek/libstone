#pragma once

#include <TTyUtils/TTyUtils-EventLoop.hpp>

#include <algorithm>
#include <chrono>
#include <climits>
#include <memory>
#include <poll.h>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <netdb.h>
#include <optional>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>
#include <vector>

#ifdef TTYPACK_WITH_TLS
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509v3.h>
#include <arpa/inet.h>
#endif

namespace ttyutils::net {

struct Addr {
    std::string host{"127.0.0.1"};
    std::uint16_t port{};
};

namespace detail {

struct Addresses {
    ::addrinfo* entries{};
    ~Addresses() { if (entries) ::freeaddrinfo(entries); }
};

inline auto prepare(const int fd) noexcept -> bool {
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0 ||
        ::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) return false;
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) return false;
#endif
    return true;
}

inline auto socket(const int family, const int type, const int protocol) noexcept -> int {
#ifdef SOCK_CLOEXEC
    return ::socket(family, type | SOCK_CLOEXEC, protocol);
#else
    const int fd = ::socket(family, type, protocol);
    if (fd >= 0 && ::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) { (void)::close(fd); return -1; }
    return fd;
#endif
}

inline auto unix_address(const std::string_view path, ::sockaddr_un& target) noexcept -> ::socklen_t {
    if (path.empty() || path.size() >= sizeof(target.sun_path) ||
        path.find('\0') != std::string_view::npos) return 0;
    target.sun_family = AF_UNIX;
    std::memcpy(target.sun_path, path.data(), path.size());
    const auto size = static_cast<::socklen_t>(offsetof(::sockaddr_un, sun_path) + path.size() + 1);
#ifdef __APPLE__
    target.sun_len = static_cast<unsigned char>(size);
#endif
    return size;
}

}  // namespace detail

/// Owning stream socket with non-blocking I/O and a bounded output queue.
class Link {
public:
    Link() = default;
    explicit Link(const int fd) : fd_(fd) { if (fd_ >= 0 && !detail::prepare(fd_)) close(); }
    Link(const Link&) = delete;
    auto operator=(const Link&) -> Link& = delete;
    Link(Link&& other) noexcept { *this = std::move(other); }
    auto operator=(Link&& other) noexcept -> Link& {
        if (this != &other) {
            close();
            other.detach();
            fd_ = std::exchange(other.fd_, -1);
            pending_ = std::exchange(other.pending_, {});
            sent_ = std::exchange(other.sent_, 0);
            callback_ = std::move(other.callback_);
        }
        return *this;
    }
    ~Link() { close(); }

    /// Resolve and connect synchronously. The returned link performs non-blocking I/O.
    [[nodiscard]] static auto connect(const Addr& address) -> std::optional<Link> {
        if (address.host.empty() || address.host.find('\0') != std::string::npos) return std::nullopt;
        const auto service = std::to_string(address.port);
        ::addrinfo hints{};
        hints.ai_socktype = SOCK_STREAM;
        detail::Addresses addresses;
        if (::getaddrinfo(address.host.c_str(), service.c_str(), &hints, &addresses.entries) != 0)
            return std::nullopt;
        for (auto* item = addresses.entries; item; item = item->ai_next) {
            if (auto link = open(item->ai_family, item->ai_socktype, item->ai_protocol,
                                 item->ai_addr, item->ai_addrlen)) return link;
        }
        return std::nullopt;
    }
    [[nodiscard]] static auto connect_unix(const std::string_view path) -> std::optional<Link> {
        ::sockaddr_un target{};
        const auto size = detail::unix_address(path, target);
        return size == 0 ? std::nullopt :
            open(AF_UNIX, SOCK_STREAM, 0, reinterpret_cast<const ::sockaddr*>(&target), size);
    }

    [[nodiscard]] auto fd() const noexcept -> int { return fd_; }
    /// Returns bytes read, zero for EOF, or nullopt with errno set.
    [[nodiscard]] auto read(void* buffer, const std::size_t size) -> std::optional<std::size_t> {
        ssize_t count;
        do { count = ::recv(fd_, buffer, size, 0); } while (count < 0 && errno == EINTR);
        if (count < 0) return std::nullopt;
        return static_cast<std::size_t>(count);
    }
    /// Queue the whole input, or reject it if the queue has reached its size limit.
    [[nodiscard]] auto write(const std::string_view data) -> bool {
        if (fd_ < 0 || data.size() > queue_limit - pending_bytes()) return false;
        if (sent_ != 0) { pending_.erase(0, sent_); sent_ = 0; }
        pending_.append(data);
        (void)flush();
        return fd_ >= 0;
    }
    [[nodiscard]] auto pending_bytes() const noexcept -> std::size_t { return pending_.size() - sent_; }
    /// Retry queued data; false means blocked or closed.
    [[nodiscard]] auto flush() -> bool {
        if (fd_ < 0) return false;
        while (pending_bytes() != 0) {
#ifdef MSG_NOSIGNAL
            constexpr int flags = MSG_NOSIGNAL;
#else
            constexpr int flags = 0;
#endif
            const auto count = ::send(fd_, pending_.data() + sent_, pending_bytes(), flags);
            if (count > 0) sent_ += static_cast<std::size_t>(count);
            else if (count < 0 && errno == EINTR) continue;
            else if (count == 0 || errno == EAGAIN || errno == EWOULDBLOCK) {
                watch_.set_events(loop::Readable | loop::Writable);
                return false;
            }
            else { close(); return false; }
        }
        pending_.clear();
        sent_ = 0;
        watch_.set_events(loop::Readable);
        return true;
    }
    void close() noexcept {
        detach();
        if (fd_ >= 0) (void)::close(std::exchange(fd_, -1));
        pending_.clear();
        sent_ = 0;
    }
    void on_data(std::function<void(std::string)> callback) { callback_ = std::move(callback); }
    /// Register input delivery and automatically flush queued output on readiness.
    /// Moving the link detaches it from the loop.
    void attach(loop::Loop& loop) {
        detach();
        if (fd_ >= 0) watch_ = loop.watch(fd_, pending_bytes() ? loop::Readable | loop::Writable : loop::Readable,
            [this](const loop::Event& event) {
                if (event.kind == loop::Event::Kind::writable) (void)flush();
                else pump();
            });
    }
    void detach() noexcept { watch_.cancel(); }
    void pump() {
        char bytes[8192];
        const auto count = read(bytes, sizeof(bytes));
        if (!count) {
            if (errno != EAGAIN && errno != EWOULDBLOCK) close();
        } else if (*count == 0) close();
        else if (auto callback = callback_) callback(std::string(bytes, *count));
    }

private:
    static auto open(const int family, const int type, const int protocol, const ::sockaddr* address,
                     const ::socklen_t size) -> std::optional<Link> {
        const int fd = detail::socket(family, type, protocol);
        if (fd < 0) return std::nullopt;
        if (::connect(fd, address, size) == 0) {
            Link link{fd};
            if (link.fd() >= 0) return link;
        } else (void)::close(fd);
        return std::nullopt;
    }

    static constexpr std::size_t queue_limit = 1024 * 1024;
    int fd_{-1};
    std::string pending_;
    std::size_t sent_{};
    std::function<void(std::string)> callback_{};
    loop::FdWatch watch_;
};

/// Owning TCP or Unix listener; accept never blocks.
class Listener {
public:
    Listener() = default;
    explicit Listener(const int fd) : fd_(fd) { if (fd_ >= 0 && !detail::prepare(fd_)) close(); }
    Listener(const Listener&) = delete;
    auto operator=(const Listener&) -> Listener& = delete;
    Listener(Listener&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    auto operator=(Listener&& other) noexcept -> Listener& {
        if (this != &other) { close(); fd_ = std::exchange(other.fd_, -1); }
        return *this;
    }
    ~Listener() { close(); }
    /// Bind exactly the requested address; an empty host explicitly requests a wildcard.
    [[nodiscard]] static auto bind(const Addr& address) -> std::optional<Listener> {
        if (address.host.find('\0') != std::string::npos) return std::nullopt;
        const auto service = std::to_string(address.port);
        ::addrinfo hints{};
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_flags = AI_PASSIVE;
        detail::Addresses addresses;
        if (::getaddrinfo(address.host.empty() ? nullptr : address.host.c_str(), service.c_str(),
                          &hints, &addresses.entries) != 0) return std::nullopt;
        for (auto* item = addresses.entries; item; item = item->ai_next) {
            if (auto listener = open(item->ai_family, item->ai_socktype, item->ai_protocol,
                                     item->ai_addr, item->ai_addrlen)) return listener;
        }
        return std::nullopt;
    }
    /// Bind a filesystem socket. The caller owns unlinking its pathname.
    [[nodiscard]] static auto bind_unix(const std::string_view path) -> std::optional<Listener> {
        ::sockaddr_un target{};
        const auto size = detail::unix_address(path, target);
        return size == 0 ? std::nullopt :
            open(AF_UNIX, SOCK_STREAM, 0, reinterpret_cast<const ::sockaddr*>(&target), size);
    }
    [[nodiscard]] auto accept() -> std::optional<Link> {
        int fd;
#ifdef __linux__
        do { fd = ::accept4(fd_, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK); }
        while (fd < 0 && errno == EINTR);
#else
        do { fd = ::accept(fd_, nullptr, nullptr); } while (fd < 0 && errno == EINTR);
#endif
        if (fd < 0) return std::nullopt;
        Link link{fd};
        return link.fd() < 0 ? std::nullopt : std::optional<Link>{std::move(link)};
    }
    [[nodiscard]] auto fd() const noexcept -> int { return fd_; }
    void close() noexcept { if (fd_ >= 0) (void)::close(std::exchange(fd_, -1)); }

private:
    static auto open(const int family, const int type, const int protocol, const ::sockaddr* address,
                     const ::socklen_t size) -> std::optional<Listener> {
        const int fd = detail::socket(family, type, protocol);
        if (fd < 0) return std::nullopt;
        Listener listener{fd};
        if (listener.fd() < 0) return std::nullopt;
        if (family != AF_UNIX) {
            const int enabled = 1;
            (void)::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled));
        }
        if (::bind(fd, address, size) != 0 || ::listen(fd, 16) != 0) return std::nullopt;
        return listener;
    }
    int fd_{-1};
};

// All secure backends are compile-time opt-in. Mixing feature macros between
// translation units in one program is unsupported.
inline constexpr bool tls_available =
#ifdef TTYPACK_WITH_TLS
    true;
#else
    false;
#endif

namespace detail {
using Clock = std::chrono::steady_clock;
using Timeout = std::chrono::milliseconds;
inline auto deadline(Timeout timeout) -> Clock::time_point {
    const auto now = Clock::now();
    const auto room = std::chrono::duration_cast<Timeout>(Clock::time_point::max() - now);
    return now + std::clamp(timeout, Timeout::zero(), room);
}
inline auto wait_fd(int fd, short events, Clock::time_point end) -> bool {
    for (;;) {
        if (Clock::now() >= end) { errno = ETIMEDOUT; return false; }
        const auto remaining = std::chrono::ceil<Timeout>(end - Clock::now()).count();
        ::pollfd pfd{fd, events, 0};
        const auto n = ::poll(&pfd, 1, static_cast<int>(std::clamp<decltype(remaining)>(remaining, 0, INT_MAX)));
        if (n > 0) return (pfd.revents & (events | POLLHUP | POLLERR)) != 0;
        if (n == 0) { errno = ETIMEDOUT; return false; }
        if (errno != EINTR) return false;
        if (Clock::now() >= end) { errno = ETIMEDOUT; return false; }
    }
}
inline auto no_nul(std::string_view value) -> bool {
    return value.find('\0') == std::string_view::npos;
}
#ifdef TTYPACK_WITH_TLS
// Use a socket BIO with nonblocking, SIGPIPE-suppressed writes. SSL owns
// the BIO; Link owns the actual descriptor.
inline auto socket_bio_method() -> BIO_METHOD* {
    struct Method {
        BIO_METHOD* value = BIO_meth_new(BIO_TYPE_SOURCE_SINK | BIO_get_new_index(), "TTyPack socket");
        Method() {
            if (!value) return;
            if (!BIO_meth_set_write(value, [](BIO* b, const char* data, int size) -> int {
                    BIO_clear_retry_flags(b);
                    if (size <= 0) return 0;
                    const int fd = static_cast<int>(reinterpret_cast<std::intptr_t>(BIO_get_data(b))) - 1;
#ifdef MSG_NOSIGNAL
                    constexpr int flags = MSG_NOSIGNAL;
#else
                    constexpr int flags = 0;
#endif
                    ssize_t count;
                    do { count = ::send(fd, data, static_cast<std::size_t>(size), flags); }
                    while (count < 0 && errno == EINTR);
                    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) BIO_set_retry_write(b);
                    return static_cast<int>(count);
                }) || !BIO_meth_set_read(value, [](BIO* b, char* data, int size) -> int {
                    BIO_clear_retry_flags(b);
                    if (size <= 0) return 0;
                    const int fd = static_cast<int>(reinterpret_cast<std::intptr_t>(BIO_get_data(b))) - 1;
                    ssize_t count;
                    do { count = ::recv(fd, data, static_cast<std::size_t>(size), 0); }
                    while (count < 0 && errno == EINTR);
                    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) BIO_set_retry_read(b);
                    return static_cast<int>(count);
                }) || !BIO_meth_set_ctrl(value, [](BIO*, int command, long, void*) -> long {
                    return command == BIO_CTRL_FLUSH ? 1L : 0L;
                })) { BIO_meth_free(value); value = nullptr; }
        }
        ~Method() { BIO_meth_free(value); }
    };
    // A global TlsStream may outlive this function's first call.
    static const Method* method = new Method;
    return method->value;
}
#endif
} // namespace detail

/// Shared TLS configuration. A client always authenticates the peer; servers
/// may additionally require a client certificate. No insecure verification mode.
class TlsContext {
public:
    bool enabled{}; // compatibility marker; valid() checks the actual context
    [[nodiscard]] auto valid() const noexcept -> bool {
#ifdef TTYPACK_WITH_TLS
        return static_cast<bool>(context_);
#else
        return false;
#endif
    }
    [[nodiscard]] auto is_server() const noexcept -> bool { return server_; }

    [[nodiscard]] static auto client(std::string_view ca_file = {},
                                    std::string_view certificate = {},
                                    std::string_view private_key = {}) -> TlsContext {
        return create(false, ca_file, certificate, private_key);
    }
    [[nodiscard]] static auto server(std::string_view certificate, std::string_view private_key,
                                    std::string_view client_ca = {}) -> TlsContext {
        return create(true, client_ca, certificate, private_key);
    }

private:
    friend class TlsStream;
    static auto create(bool server, std::string_view ca, std::string_view cert,
                       std::string_view key) -> TlsContext {
        TlsContext result;
#ifdef TTYPACK_WITH_TLS
        if (!detail::no_nul(ca) || !detail::no_nul(cert) || !detail::no_nul(key) ||
            cert.empty() != key.empty() || (server && cert.empty())) return result;
        result.context_.reset(SSL_CTX_new(server ? TLS_server_method() : TLS_client_method()), SSL_CTX_free);
        auto* ctx = result.context_.get();
        if (!ctx || SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) != 1) return {};
        // Disable compression, obsolete renegotiation and session tickets (no
        // sharing credentials or early data in resumed sessions).
        SSL_CTX_set_options(ctx, SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION | SSL_OP_NO_TICKET);
        SSL_CTX_set_session_cache_mode(ctx, SSL_SESS_CACHE_OFF);
        if (SSL_CTX_set_num_tickets(ctx, 0) != 1) return {};
        if (!cert.empty() &&
            (SSL_CTX_use_certificate_chain_file(ctx, std::string(cert).c_str()) != 1 ||
             SSL_CTX_use_PrivateKey_file(ctx, std::string(key).c_str(), SSL_FILETYPE_PEM) != 1 ||
             SSL_CTX_check_private_key(ctx) != 1)) return {};
        if (!server || !ca.empty()) {
            if ((ca.empty() ? SSL_CTX_set_default_verify_paths(ctx) :
                SSL_CTX_load_verify_locations(ctx, std::string(ca).c_str(), nullptr)) != 1) return {};
            SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | (server ? SSL_VERIFY_FAIL_IF_NO_PEER_CERT : 0), nullptr);
        }
        result.enabled = true;
        result.server_ = server;
#else
        (void)server; (void)ca; (void)cert; (void)key;
#endif
        return result;
    }
    bool server_{};
#ifdef TTYPACK_WITH_TLS
    std::shared_ptr<SSL_CTX> context_;
#endif
};

/// Owning encrypted byte stream. Synchronous operations have a bounded
/// handshake/I/O deadline; use a worker thread instead of a UI event callback.
/// One thread at a time may operate on a stream.
class TlsStream {
public:
    using Timeout = detail::Timeout;
    static constexpr Timeout default_timeout{10000};
    TlsStream() = default;
    TlsStream(const TlsStream&) = delete;
    auto operator=(const TlsStream&) -> TlsStream& = delete;
    TlsStream(TlsStream&&) noexcept = default;
    auto operator=(TlsStream&& other) noexcept -> TlsStream& {
        if (this != &other) {
            close();
            link_ = std::move(other.link_);
#ifdef TTYPACK_WITH_TLS
            ssl_ = std::move(other.ssl_);
#endif
        }
        return *this;
    }
    [[nodiscard]] static auto connect(const TlsContext& context, const Addr& addr,
                                     std::string_view identity, Timeout timeout = default_timeout)
        -> std::optional<TlsStream> {
        if (!context.valid() || context.is_server() || identity.empty()) return std::nullopt;
        auto link = Link::connect(addr);
        return link ? client(context, std::move(*link), identity, timeout) : std::nullopt;
    }
    [[nodiscard]] static auto client(const TlsContext& context, Link link, std::string_view identity,
                                    Timeout timeout = default_timeout) -> std::optional<TlsStream> {
        if (context.is_server() || identity.empty() || !detail::no_nul(identity)) return std::nullopt;
        return establish(context, std::move(link), identity, timeout);
    }
    [[nodiscard]] static auto accept(const TlsContext& context, Link link,
                                    Timeout timeout = default_timeout) -> std::optional<TlsStream> {
        if (!context.is_server()) return std::nullopt;
        return establish(context, std::move(link), {}, timeout);
    }
    [[nodiscard]] auto connected() const noexcept -> bool {
#ifdef TTYPACK_WITH_TLS
        return ssl_ && link_.fd() >= 0;
#else
        return false;
#endif
    }
    [[nodiscard]] auto fd() const noexcept -> int { return connected() ? link_.fd() : -1; }
    [[nodiscard]] auto protocol() const -> std::string {
#ifdef TTYPACK_WITH_TLS
        if (connected()) return SSL_get_version(ssl_.get());
#endif
        return {};
    }
    [[nodiscard]] auto read(void* buffer, std::size_t size, Timeout timeout = default_timeout)
        -> std::optional<std::size_t> {
#ifdef TTYPACK_WITH_TLS
        if (!connected() || (!buffer && size)) return std::nullopt;
        if (!size) return 0;
        const auto end = detail::deadline(timeout);
        for (;;) {
            std::size_t count{};
            ERR_clear_error();
            const auto code = SSL_read_ex(ssl_.get(), buffer, size, &count);
            if (code == 1) return count;
            const auto error = SSL_get_error(ssl_.get(), code);
            if (error == SSL_ERROR_ZERO_RETURN) { close(); return 0; }
            if (!retry(error, end)) { close(); return std::nullopt; }
        }
#else
        (void)buffer; (void)size; (void)timeout; return std::nullopt;
#endif
    }
    [[nodiscard]] auto read_exact(void* buffer, std::size_t size, Timeout timeout = default_timeout) -> bool {
        if (!connected() || (!buffer && size)) return false;
        const auto end = detail::deadline(timeout);
        auto* bytes = static_cast<char*>(buffer);
        while (size) {
            const auto count = read(bytes, size, std::chrono::ceil<Timeout>(end - detail::Clock::now()));
            if (!count || !*count) { close(); return false; }
            bytes += *count; size -= *count;
            if (size && detail::Clock::now() >= end) { close(); return false; }
        }
        return true;
    }
    [[nodiscard]] auto write(std::string_view data, Timeout timeout = default_timeout) -> bool {
#ifdef TTYPACK_WITH_TLS
        if (!connected()) return false;
        const auto end = detail::deadline(timeout);
        while (!data.empty()) {
            std::size_t count{};
            ERR_clear_error();
            const auto code = SSL_write_ex(ssl_.get(), data.data(), data.size(), &count);
            if (code == 1 && count) {
                data.remove_prefix(count);
                if (!data.empty() && detail::Clock::now() >= end) { close(); return false; }
            }
            else if (!retry(SSL_get_error(ssl_.get(), code), end)) { close(); return false; }
        }
        return true;
#else
        (void)data; (void)timeout; return false;
#endif
    }
    /// Send close_notify. A timeout or transport failure aborts the connection.
    [[nodiscard]] auto shutdown(Timeout timeout = default_timeout) -> bool {
#ifdef TTYPACK_WITH_TLS
        if (!connected()) return false;
        const auto end = detail::deadline(timeout);
        for (;;) {
            ERR_clear_error();
            const int result = SSL_shutdown(ssl_.get());
            if (result == 1) { close(); return true; }
            if (result == 0 && detail::Clock::now() < end) continue;
            if (result == 0) break;
            if (!retry(SSL_get_error(ssl_.get(), result), end)) break;
        }
#else
        (void)timeout;
#endif
        close(); return false;
    }
    void close() noexcept {
#ifdef TTYPACK_WITH_TLS
        ssl_.reset();
#endif
        link_.close();
    }

private:
    static auto establish(const TlsContext& context, Link link, std::string_view identity,
                          Timeout timeout) -> std::optional<TlsStream> {
#ifdef TTYPACK_WITH_TLS
        if (!context.valid() || link.fd() < 0 || link.pending_bytes()) return std::nullopt;
        TlsStream stream;
        stream.link_ = std::move(link);
        stream.ssl_.reset(SSL_new(context.context_.get()));
        if (!stream.ssl_ || !detail::socket_bio_method()) return std::nullopt;
        auto* bio = BIO_new(detail::socket_bio_method());
        if (!bio) return std::nullopt;
        BIO_set_data(bio, reinterpret_cast<void*>(static_cast<std::intptr_t>(stream.link_.fd()) + 1));
        BIO_set_init(bio, 1);
        SSL_set_bio(stream.ssl_.get(), bio, bio);
        if (!context.is_server()) {
            const std::string host(identity);
            unsigned char ip[16];
            if (::inet_pton(AF_INET, host.c_str(), ip) == 1 || ::inet_pton(AF_INET6, host.c_str(), ip) == 1) {
                if (X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(stream.ssl_.get()), host.c_str()) != 1)
                    return std::nullopt;
            } else {
                SSL_set_hostflags(stream.ssl_.get(), X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
                if (SSL_set_tlsext_host_name(stream.ssl_.get(), host.c_str()) != 1 ||
                    SSL_set1_host(stream.ssl_.get(), host.c_str()) != 1) return std::nullopt;
            }
        }
        const auto end = detail::deadline(timeout);
        for (;;) {
            ERR_clear_error();
            const int code = context.is_server() ? SSL_accept(stream.ssl_.get()) : SSL_connect(stream.ssl_.get());
            if (code == 1) break;
            if (!stream.retry(SSL_get_error(stream.ssl_.get(), code), end)) return std::nullopt;
        }
        if (SSL_get_verify_result(stream.ssl_.get()) != X509_V_OK) return std::nullopt;
        return stream;
#else
        (void)context; (void)link; (void)identity; (void)timeout; return std::nullopt;
#endif
    }
#ifdef TTYPACK_WITH_TLS
    auto retry(int error, detail::Clock::time_point end) -> bool {
        if (error == SSL_ERROR_WANT_READ) return detail::wait_fd(link_.fd(), POLLIN, end);
        if (error == SSL_ERROR_WANT_WRITE) return detail::wait_fd(link_.fd(), POLLOUT, end);
        return false;
    }
#endif
    Link link_;
#ifdef TTYPACK_WITH_TLS
    struct Deleter { void operator()(SSL* ssl) const noexcept { SSL_free(ssl); } };
    std::unique_ptr<SSL, Deleter> ssl_;
#endif
};

class Resolver {
public:
    /// Resolve unique numerical endpoints in the platform's preferred order.
    [[nodiscard]] static auto resolve(const std::string_view host, const std::uint16_t port) -> std::vector<Addr> {
        std::vector<Addr> result;
        if (host.empty() || host.find('\0') != std::string_view::npos) return result;
        ::addrinfo hints{};
        hints.ai_socktype = SOCK_STREAM;
        detail::Addresses addresses;
        const auto service = std::to_string(port);
        if (::getaddrinfo(std::string(host).c_str(), service.c_str(), &hints, &addresses.entries) != 0)
            return result;
        for (auto* item = addresses.entries; item; item = item->ai_next) {
            char numeric[NI_MAXHOST];
            if (::getnameinfo(item->ai_addr, item->ai_addrlen, numeric, sizeof(numeric),
                              nullptr, 0, NI_NUMERICHOST) == 0 &&
                std::none_of(result.begin(), result.end(), [&](const Addr& addr) { return addr.host == numeric; }))
                result.push_back({numeric, port});
        }
        return result;
    }
};

}  // namespace ttyutils::net
