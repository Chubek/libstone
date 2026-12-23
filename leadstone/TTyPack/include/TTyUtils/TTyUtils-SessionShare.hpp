#pragma once

#include <TTyUtils/TTyUtils-Multiplex.hpp>
#include <TTyUtils/TTyUtils-P2P.hpp>
#include <TTyUtils/TTyUtils-NetLink.hpp>
#include <TTyUtils/TTyUtils-Terminal.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#ifdef TTYPACK_WITH_TLS
#include <openssl/rand.h>
#include <openssl/evp.h>
#endif

namespace ttyutils::share {

enum class Permissions { ReadOnly, ReadWrite };
struct Presence { std::string name{}; bool connected{}; };

namespace detail {
// TTS1 protocol: one-byte kind, four-byte network-order length, payload.
// Every connection begins with an invitation exchange inside verified TLS.
enum class Kind : unsigned char { Invite = 1, Permission, Output, Input, Resize };
inline constexpr std::size_t max_frame = 1024 * 1024;
inline auto send(net::TlsStream& stream, Kind kind, std::string_view data,
                 net::TlsStream::Timeout timeout) -> bool {
    if (data.size() > max_frame) return false;
    const auto n = static_cast<std::uint32_t>(data.size());
    std::string frame{static_cast<char>(kind), static_cast<char>(n >> 24), static_cast<char>(n >> 16),
                      static_cast<char>(n >> 8), static_cast<char>(n)};
    frame.append(data);
    return stream.write(frame, timeout);
}
struct Frame { Kind kind; std::string bytes; };
inline auto receive(net::TlsStream& stream, std::size_t limit, net::TlsStream::Timeout timeout)
    -> std::optional<Frame> {
    const auto end = net::detail::deadline(timeout);
    std::array<unsigned char, 5> head{};
    if (!stream.read_exact(head.data(), head.size(), timeout)) return std::nullopt;
    const auto n = (std::uint32_t(head[1]) << 24) | (std::uint32_t(head[2]) << 16) |
                   (std::uint32_t(head[3]) << 8) | std::uint32_t(head[4]);
    if (n > limit || n > max_frame || head[0] < 1 || head[0] > 5) { stream.close(); return std::nullopt; }
    Frame f{static_cast<Kind>(head[0]), std::string(n, '\0')};
    if (!stream.read_exact(f.bytes.data(), n,
        std::chrono::ceil<net::TlsStream::Timeout>(end - net::detail::Clock::now()))) return std::nullopt;
    return f;
}
inline auto token() -> std::string {
#ifdef TTYPACK_WITH_TLS
    std::array<unsigned char, 32> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) return {};
    constexpr char digits[] = "0123456789abcdef";
    std::string token;
    for (auto byte : bytes) { token += digits[byte >> 4]; token += digits[byte & 15]; }
    return token;
#else
    return {};
#endif
}
inline auto digest(std::string_view token) -> std::string {
#ifdef TTYPACK_WITH_TLS
    std::array<unsigned char, 32> hash{};
    unsigned length{};
    if (EVP_Digest(token.data(), token.size(), hash.data(), &length, EVP_sha256(), nullptr) != 1 ||
        length != hash.size()) return {};
    return {reinterpret_cast<const char*>(hash.data()), hash.size()};
#else
    (void)token; return {};
#endif
}
inline auto valid_token(std::string_view token) -> bool {
    return token.size() == 64 && token.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}
inline auto valid_dimensions(unsigned rows, unsigned columns) -> bool {
    return rows > 0 && columns > 0 && rows <= 1000 && columns <= 1000;
}
} // namespace detail

/// Host-side authenticated connection. Only the host chooses permission.
/// Every inbound message is checked independently, including against a
/// malicious guest bypassing the Guest API.
class Peer {
public:
    Peer() = default;
    [[nodiscard]] auto connected() const noexcept -> bool { return stream_.connected(); }
    [[nodiscard]] auto permission() const noexcept -> Permissions { return permission_; }
    [[nodiscard]] auto fd() const noexcept -> int { return stream_.fd(); }
    void close() noexcept { stream_.close(); }
    [[nodiscard]] auto output(std::string_view bytes, net::TlsStream::Timeout timeout = net::TlsStream::default_timeout)
        -> bool {
        return connected() && detail::send(stream_, detail::Kind::Output, bytes, timeout);
    }
    struct Input { std::string bytes; std::optional<ttytk::winsize::Size> size; };
    /// Read one guest input or resize. Invalid or unauthorized traffic disconnects the guest.
    [[nodiscard]] auto input(net::TlsStream::Timeout timeout = net::TlsStream::default_timeout) -> std::optional<Input> {
        auto frame = detail::receive(stream_, detail::max_frame, timeout);
        if (!frame) return std::nullopt;
        if (permission_ == Permissions::ReadWrite) {
            if (frame->kind == detail::Kind::Input) return Input{std::move(frame->bytes), {}};
            if (frame->kind == detail::Kind::Resize && frame->bytes.size() == 4) {
                const auto* p = reinterpret_cast<const unsigned char*>(frame->bytes.data());
                const auto rows = (static_cast<unsigned>(p[0]) << 8) | p[1];
                const auto cols = (static_cast<unsigned>(p[2]) << 8) | p[3];
                if (detail::valid_dimensions(rows, cols)) return Input{{}, ttytk::winsize::Size{rows, cols}};
            }
        }
        close(); return std::nullopt;
    }
    /// The caller explicitly attaches this capability to an already-owned terminal.
    [[nodiscard]] auto apply(term::Terminal& terminal, net::TlsStream::Timeout timeout = net::TlsStream::default_timeout)
        -> bool {
        auto event = input(timeout);
        return event && (event->size ? terminal.resize(*event->size) : terminal.write(event->bytes));
    }

private:
    friend class Host;
    Peer(net::TlsStream stream, Permissions permission) : stream_(std::move(stream)), permission_(permission) {}
    net::TlsStream stream_;
    Permissions permission_{Permissions::ReadOnly};
};

class Host {
public:
    Host() = default;
    explicit Host(p2p::Node&) {}
    /// Bind an explicit endpoint and install an authenticated TLS server context.
    [[nodiscard]] auto listen(const net::Addr& addr, net::TlsContext context) -> bool {
        if (!context.valid() || !context.is_server()) return false;
        auto listener = net::Listener::bind(addr);
        if (!listener) return false;
        std::lock_guard lock(mutex_);
        tickets_.clear();
        listener_ = std::move(*listener);
        context_ = std::move(context);
        return true;
    }
    [[nodiscard]] auto fd() const noexcept -> int { return listener_.fd(); }

    /// Issue an expiring, single-use, 256-bit bearer capability. Send it
    /// out of band to the intended guest; never log it or put it in a URL.
    [[nodiscard]] auto invite(Permissions permission, std::chrono::seconds lifetime = std::chrono::minutes(5)) const
        -> std::string {
        if (permission != Permissions::ReadOnly && permission != Permissions::ReadWrite) return {};
        if (lifetime <= std::chrono::seconds::zero() || lifetime > std::chrono::hours(24)) return {};
        std::lock_guard lock(mutex_);
        if (listener_.fd() < 0 || !context_.valid()) return {};
        const auto now = net::detail::Clock::now();
        for (auto it = tickets_.begin(); it != tickets_.end();)
            if (it->second.expires <= now) it = tickets_.erase(it); else ++it;
        if (tickets_.size() >= 1024) return {};
        auto token = detail::token();
        const auto hash = detail::digest(token);
        if (token.empty() || hash.empty() || !tickets_.emplace(hash, Ticket{permission, now + lifetime}).second) return {};
        return token;
    }
    /// Revoke an invitation before use. To revoke a connected guest, close its Peer.
    [[nodiscard]] auto revoke(std::string_view token) -> bool {
        std::lock_guard lock(mutex_);
        return detail::valid_token(token) && tickets_.erase(detail::digest(token)) != 0;
    }
    /// Call when the listener is readable. TLS and invitation validation have
    /// bounded deadlines. Accept multiple guests by retaining returned Peers.
    [[nodiscard]] auto accept(net::TlsStream::Timeout timeout = net::TlsStream::default_timeout) -> std::optional<Peer> {
        net::TlsContext context;
        std::optional<net::Link> link;
        {
            std::lock_guard lock(mutex_);
            context = context_;
            link = listener_.accept();
        }
        if (!link) return std::nullopt;
        auto stream = net::TlsStream::accept(context, std::move(*link), timeout);
        if (!stream) return std::nullopt;
        auto frame = detail::receive(*stream, 68, timeout);
        if (!frame || frame->kind != detail::Kind::Invite || !frame->bytes.starts_with("TTS1") ||
            !detail::valid_token(std::string_view(frame->bytes).substr(4))) return std::nullopt;
        Permissions permission;
        {
            std::lock_guard lock(mutex_);
            const auto it = tickets_.find(detail::digest(std::string_view(frame->bytes).substr(4)));
            if (it == tickets_.end() || it->second.expires <= net::detail::Clock::now()) return std::nullopt;
            permission = it->second.permission;
            tickets_.erase(it); // atomically consumed across simultaneous handshakes
        }
        const char mode = permission == Permissions::ReadWrite ? 1 : 0;
        if (!detail::send(*stream, detail::Kind::Permission, {&mode, 1}, timeout)) return std::nullopt;
        return Peer(std::move(*stream), permission);
    }
    void close() {
        std::lock_guard lock(mutex_);
        tickets_.clear();
        listener_.close();
        context_ = {};
    }

private:
    struct Ticket { Permissions permission; net::detail::Clock::time_point expires; };
    mutable std::mutex mutex_;
    mutable std::map<std::string, Ticket, std::less<>> tickets_;
    net::Listener listener_;
    net::TlsContext context_;
};

class Guest {
public:
    /// Legacy token-only join cannot establish the host's identity.
    [[nodiscard]] static auto join(const std::string&) -> Guest { return {}; }
    /// Require a verified server certificate and the intended server identity.
    [[nodiscard]] static auto join(const net::Addr& addr, const net::TlsContext& context,
                                   std::string_view identity, std::string_view token,
                                   net::TlsStream::Timeout timeout = net::TlsStream::default_timeout) -> Guest {
        if (!detail::valid_token(token)) return {};
        auto stream = net::TlsStream::connect(context, addr, identity, timeout);
        if (!stream || !detail::send(*stream, detail::Kind::Invite, "TTS1" + std::string(token), timeout)) return {};
        auto frame = detail::receive(*stream, 1, timeout);
        if (!frame || frame->kind != detail::Kind::Permission || frame->bytes.size() != 1 ||
            (frame->bytes[0] != 0 && frame->bytes[0] != 1)) return {};
        Guest guest;
        guest.permission_ = frame->bytes[0] == 1 ? Permissions::ReadWrite : Permissions::ReadOnly;
        guest.stream_ = std::move(*stream);
        return guest;
    }
    [[nodiscard]] auto connected() const noexcept -> bool { return stream_.connected(); }
    [[nodiscard]] auto permission() const noexcept -> Permissions { return permission_; }
    [[nodiscard]] auto fd() const noexcept -> int { return stream_.fd(); }
    void close() noexcept { stream_.close(); }
    [[nodiscard]] auto input(std::string_view bytes, net::TlsStream::Timeout timeout = net::TlsStream::default_timeout)
        -> bool {
        return connected() && permission_ == Permissions::ReadWrite &&
            detail::send(stream_, detail::Kind::Input, bytes, timeout);
    }
    [[nodiscard]] auto resize(unsigned rows, unsigned cols, net::TlsStream::Timeout timeout = net::TlsStream::default_timeout)
        -> bool {
        if (!connected() || permission_ != Permissions::ReadWrite || !detail::valid_dimensions(rows, cols)) return false;
        const std::string data{static_cast<char>(rows >> 8), static_cast<char>(rows), static_cast<char>(cols >> 8),
                               static_cast<char>(cols)};
        return detail::send(stream_, detail::Kind::Resize, data, timeout);
    }
    [[nodiscard]] auto output(net::TlsStream::Timeout timeout = net::TlsStream::default_timeout)
        -> std::optional<std::string> {
        auto frame = detail::receive(stream_, detail::max_frame, timeout);
        if (frame && frame->kind == detail::Kind::Output) return std::move(frame->bytes);
        stream_.close(); return std::nullopt;
    }
    [[nodiscard]] auto pump(term::Emulator& emulator, net::TlsStream::Timeout timeout = net::TlsStream::default_timeout)
        -> bool {
        auto bytes = output(timeout);
        if (!bytes) return false;
        emulator.feed(*bytes); return true;
    }
private:
    net::TlsStream stream_;
    Permissions permission_{Permissions::ReadOnly};
};

} // namespace ttyutils::share
