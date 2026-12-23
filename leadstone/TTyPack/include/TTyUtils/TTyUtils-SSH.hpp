#pragma once

#include <TTyUtils/TTyUtils-NetLink.hpp>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <utility>
#include <vector>

#ifdef TTYPACK_WITH_SSH
#include <libssh2.h>
#include <libssh2_sftp.h>
#endif

namespace ttyutils::ssh {

inline constexpr bool available =
#ifdef TTYPACK_WITH_SSH
    true;
#else
    false;
#endif

struct Auth {
    enum class Method { Password, KeyFile, Agent, KeyboardInteractive };
    using Prompt = std::function<std::string(std::string_view, bool)>;
    std::string user{}, password{};
    Method method{Method::Password};
    std::string private_key{}, public_key{}, passphrase{};
    Prompt prompt{};
    [[nodiscard]] static auto password_auth(std::string user, std::string password) -> Auth {
        Auth auth; auth.user = std::move(user); auth.password = std::move(password); return auth;
    }
    [[nodiscard]] static auto key_file(std::string user, std::string key, std::string passphrase = {},
                                       std::string public_key = {}) -> Auth {
        Auth auth; auth.method = Method::KeyFile; auth.user = std::move(user);
        auth.private_key = std::move(key); auth.public_key = std::move(public_key);
        auth.passphrase = std::move(passphrase); return auth;
    }
    [[nodiscard]] static auto agent(std::string user) -> Auth {
        Auth auth; auth.method = Method::Agent; auth.user = std::move(user); return auth;
    }
    [[nodiscard]] static auto keyboard_interactive(std::string user, Prompt prompt) -> Auth {
        Auth auth; auth.method = Method::KeyboardInteractive; auth.user = std::move(user);
        auth.prompt = std::move(prompt); return auth;
    }
};

/// SSH host trust. Name-only entries are legacy labels, never trust anchors.
/// Pins are the 64 hexadecimal digits of SHA-256 over the SSH host key.
class KnownHosts {
public:
    void add(std::string host) { if (!host.empty() && !contains(host)) hosts_.push_back(std::move(host)); }
    [[nodiscard]] auto contains(std::string_view host) const -> bool {
        return std::find(hosts_.begin(), hosts_.end(), host) != hosts_.end();
    }
    [[nodiscard]] auto pin(std::string host, std::uint16_t port, std::string fingerprint) -> bool {
        if (host.empty() || !net::detail::no_nul(host) || port == 0 || fingerprint.size() != 64) return false;
        for (auto& ch : fingerprint) {
            if (ch >= 'A' && ch <= 'F') ch = static_cast<char>(ch - 'A' + 'a');
            if (!(ch >= '0' && ch <= '9') && !(ch >= 'a' && ch <= 'f')) return false;
        }
        // Never silently replace an existing pin.
        for (const auto& entry : pins_) if (entry.host == host && entry.port == port)
            return entry.hash == fingerprint;
        pins_.push_back({std::move(host), port, std::move(fingerprint)});
        return true;
    }
    /// Read OpenSSH known_hosts at verification time. An unreadable file fails closed.
    void file(std::string path) { file_ = std::move(path); }
private:
    friend class Session;
    struct Pin { std::string host; std::uint16_t port; std::string hash; };
    std::vector<std::string> hosts_;
    std::vector<Pin> pins_;
    std::string file_;
};

struct PtyOptions {
    std::string term{"xterm-256color"};
    int cols{80}, rows{24};
};

namespace detail {
#ifdef TTYPACK_WITH_SSH
inline auto init() -> bool {
    // libssh2 initialization is global; deliberately keep it initialized for
    // process lifetime (other translation units may still own sessions).
    static const bool result = libssh2_init(0) == 0;
    return result;
}
struct State {
    net::Link link;
    LIBSSH2_SESSION* session{};
    bool verified{};
    std::string host;
    std::uint16_t port{};
    ~State() {
        if (session) {
            // Closing the transport avoids waiting for a peer in a destructor.
            link.close();
            libssh2_session_set_blocking(session, 0);
            (void)libssh2_session_free(session);
        }
    }
    [[nodiscard]] auto alive() const noexcept -> bool { return session && link.fd() >= 0; }
    [[nodiscard]] auto authenticated() const noexcept -> bool {
        return alive() && verified && libssh2_userauth_authenticated(session) != 0;
    }
};
inline auto text_ok(std::string_view text) -> bool {
    return text.size() <= UINT_MAX && net::detail::no_nul(text);
}
inline auto fingerprint(LIBSSH2_SESSION* session) -> std::string {
    const auto* hash = reinterpret_cast<const unsigned char*>(libssh2_hostkey_hash(session, LIBSSH2_HOSTKEY_HASH_SHA256));
    if (!hash) return {};
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (unsigned i = 0; i < 32; ++i) { result += digits[hash[i] >> 4]; result += digits[hash[i] & 15]; }
    return result;
}
inline auto modern_methods(LIBSSH2_SESSION* session) -> bool {
    constexpr auto kex = "curve25519-sha256,curve25519-sha256@libssh.org,ecdh-sha2-nistp256,ecdh-sha2-nistp384,ecdh-sha2-nistp521,diffie-hellman-group16-sha512,diffie-hellman-group14-sha256";
    constexpr auto host = "ssh-ed25519,ecdsa-sha2-nistp256,ecdsa-sha2-nistp384,ecdsa-sha2-nistp521,rsa-sha2-512,rsa-sha2-256";
    constexpr auto cipher = "chacha20-poly1305@openssh.com,aes256-gcm@openssh.com,aes128-gcm@openssh.com,aes256-ctr,aes192-ctr,aes128-ctr";
    constexpr auto mac = "hmac-sha2-256-etm@openssh.com,hmac-sha2-512-etm@openssh.com,hmac-sha2-256,hmac-sha2-512";
    return libssh2_session_method_pref(session, LIBSSH2_METHOD_KEX, kex) == 0 &&
           libssh2_session_method_pref(session, LIBSSH2_METHOD_HOSTKEY, host) == 0 &&
           libssh2_session_method_pref(session, LIBSSH2_METHOD_CRYPT_CS, cipher) == 0 &&
           libssh2_session_method_pref(session, LIBSSH2_METHOD_CRYPT_SC, cipher) == 0 &&
           libssh2_session_method_pref(session, LIBSSH2_METHOD_MAC_CS, mac) == 0 &&
           libssh2_session_method_pref(session, LIBSSH2_METHOD_MAC_SC, mac) == 0;
}
struct Interactive {
    const Auth::Prompt* prompt;
    bool failed{};
};
inline LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(answer) {
    (void)name; (void)name_len; (void)instruction; (void)instruction_len;
    auto* context = static_cast<Interactive*>(*abstract);
    for (int i = 0; i < num_prompts; ++i) {
        try {
            auto text = (*context->prompt)(std::string_view(reinterpret_cast<const char*>(prompts[i].text), prompts[i].length), prompts[i].echo != 0);
            if (!text_ok(text)) { context->failed = true; continue; }
            auto* buffer = static_cast<char*>(std::malloc(text.size() + 1));
            if (!buffer) { context->failed = true; continue; }
            std::memcpy(buffer, text.c_str(), text.size() + 1);
            responses[i].text = buffer;
            responses[i].length = static_cast<unsigned>(text.size());
        } catch (...) { context->failed = true; }
    }
}
#endif
} // namespace detail

/// A verified, authenticated SSH channel. Requests and reads use the session's
/// timeout. Serialize all operations on a session and its channels.
class Channel {
public:
    explicit Channel(net::Link = {}) {}
    Channel(const Channel&) = delete;
    auto operator=(const Channel&) -> Channel& = delete;
    Channel(Channel&& other) noexcept { *this = std::move(other); }
    auto operator=(Channel&& other) noexcept -> Channel& {
        if (this != &other) {
            close();
#ifdef TTYPACK_WITH_SSH
            state_ = std::move(other.state_);
            channel_ = std::exchange(other.channel_, nullptr);
#endif
        }
        return *this;
    }
    ~Channel() { close(); }
    [[nodiscard]] auto connected() const noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        return channel_ && state_ && state_->authenticated();
#else
        return false;
#endif
    }
    [[nodiscard]] auto request_pty(const PtyOptions& options = {}) -> bool {
#ifdef TTYPACK_WITH_SSH
        return connected() && options.cols > 0 && options.rows > 0 && detail::text_ok(options.term) &&
            libssh2_channel_request_pty_ex(channel_, options.term.c_str(), static_cast<unsigned>(options.term.size()),
                                           nullptr, 0, options.cols, options.rows, 0, 0) == 0;
#else
        (void)options; return false;
#endif
    }
    [[nodiscard]] auto resize(int cols, int rows) -> bool {
#ifdef TTYPACK_WITH_SSH
        return connected() && cols > 0 && rows > 0 && libssh2_channel_request_pty_size(channel_, cols, rows) == 0;
#else
        (void)cols; (void)rows; return false;
#endif
    }
    [[nodiscard]] auto shell() -> bool { return start("shell", {}); }
    [[nodiscard]] auto exec(std::string_view command) -> bool { return start("exec", command); }
    [[nodiscard]] auto subsystem(std::string_view name) -> bool { return start("subsystem", name); }
    [[nodiscard]] auto read(void* buffer, std::size_t size, bool stderr_stream = false) const
        -> std::optional<std::size_t> {
#ifdef TTYPACK_WITH_SSH
        if (!connected() || (!buffer && size)) return std::nullopt;
        if (!size) return 0;
        const auto count = libssh2_channel_read_ex(channel_, stderr_stream ? SSH_EXTENDED_DATA_STDERR : 0,
                                                   static_cast<char*>(buffer), size);
        if (count >= 0) return static_cast<std::size_t>(count);
#else
        (void)buffer; (void)size; (void)stderr_stream;
#endif
        return std::nullopt;
    }
    [[nodiscard]] auto write(std::string_view data) const -> bool {
#ifdef TTYPACK_WITH_SSH
        if (!connected()) return false;
        while (!data.empty()) {
            const auto count = libssh2_channel_write(channel_, data.data(), data.size());
            if (count <= 0) { state_->link.close(); return false; }
            data.remove_prefix(static_cast<std::size_t>(count));
        }
        return true;
#else
        (void)data; return false;
#endif
    }
    [[nodiscard]] auto send_eof() -> bool {
#ifdef TTYPACK_WITH_SSH
        return connected() && libssh2_channel_send_eof(channel_) == 0;
#else
        return false;
#endif
    }
    [[nodiscard]] auto eof() const noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        return !connected() || libssh2_channel_eof(channel_) != 0;
#else
        return true;
#endif
    }
    [[nodiscard]] auto exit_status() const noexcept -> std::optional<int> {
#ifdef TTYPACK_WITH_SSH
        if (connected() && eof()) return libssh2_channel_get_exit_status(channel_);
#endif
        return std::nullopt;
    }
    void close() noexcept {
#ifdef TTYPACK_WITH_SSH
        if (channel_ && libssh2_channel_free(std::exchange(channel_, nullptr)) != 0 && state_)
            state_->link.close();
        state_.reset();
#endif
    }
    /// Compatibility only: the encrypted transport cannot be exposed as a raw Link.
    [[nodiscard]] auto link() noexcept -> net::Link& { return dummy_; }
private:
    friend class Session;
    friend class ForwardListener;
    [[nodiscard]] auto start(std::string_view kind, std::string_view data) -> bool {
#ifdef TTYPACK_WITH_SSH
        return connected() && detail::text_ok(data) &&
            libssh2_channel_process_startup(channel_, kind.data(), static_cast<unsigned>(kind.size()),
                                             data.empty() ? nullptr : data.data(), static_cast<unsigned>(data.size())) == 0;
#else
        (void)kind; (void)data; return false;
#endif
    }
    net::Link dummy_;
#ifdef TTYPACK_WITH_SSH
    Channel(std::shared_ptr<detail::State> state, LIBSSH2_CHANNEL* channel)
        : state_(std::move(state)), channel_(channel) {}
    std::shared_ptr<detail::State> state_;
    LIBSSH2_CHANNEL* channel_{};
#endif
};

/// Remote forwarding requested explicitly on a chosen server bind address.
class ForwardListener {
public:
    ForwardListener() = default;
    ForwardListener(const ForwardListener&) = delete;
    auto operator=(const ForwardListener&) -> ForwardListener& = delete;
    ForwardListener(ForwardListener&& other) noexcept { *this = std::move(other); }
    auto operator=(ForwardListener&& other) noexcept -> ForwardListener& {
        if (this != &other) {
            close();
#ifdef TTYPACK_WITH_SSH
            state_ = std::move(other.state_);
            listener_ = std::exchange(other.listener_, nullptr);
            port_ = std::exchange(other.port_, 0);
#endif
        }
        return *this;
    }
    ~ForwardListener() { close(); }
    [[nodiscard]] auto connected() const noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        return listener_ && state_ && state_->authenticated();
#else
        return false;
#endif
    }
    [[nodiscard]] auto port() const noexcept -> int { return port_; }
    [[nodiscard]] auto accept() -> Channel {
#ifdef TTYPACK_WITH_SSH
        if (connected()) return Channel(state_, libssh2_channel_forward_accept(listener_));
#endif
        return Channel{};
    }
    void close() noexcept {
#ifdef TTYPACK_WITH_SSH
        if (listener_ && libssh2_channel_forward_cancel(std::exchange(listener_, nullptr)) != 0 && state_)
            state_->link.close();
        state_.reset();
#endif
        port_ = 0;
    }
private:
    friend class Session;
    int port_{};
#ifdef TTYPACK_WITH_SSH
    ForwardListener(std::shared_ptr<detail::State> state, LIBSSH2_LISTENER* listener, int port)
        : port_(port), state_(std::move(state)), listener_(listener) {}
    std::shared_ptr<detail::State> state_;
    LIBSSH2_LISTENER* listener_{};
#endif
};

struct FileInfo {
    std::uint64_t size{};
    unsigned long flags{}, permissions{}, uid{}, gid{}, mtime{};
};
struct DirectoryEntry { std::string name; FileInfo info; };

/// SFTP subsystem, bound to the authenticated session rather than a raw channel.
class Sftp {
public:
    explicit Sftp(Channel channel = Channel{}) : channel_(std::move(channel)) {}
    Sftp(const Sftp&) = delete;
    auto operator=(const Sftp&) -> Sftp& = delete;
    Sftp(Sftp&& other) noexcept { *this = std::move(other); }
    auto operator=(Sftp&& other) noexcept -> Sftp& {
        if (this != &other) {
            close(); channel_ = std::move(other.channel_);
#ifdef TTYPACK_WITH_SSH
            state_ = std::move(other.state_); sftp_ = std::exchange(other.sftp_, nullptr);
#endif
        }
        return *this;
    }
    ~Sftp() { close(); }
    [[nodiscard]] auto connected() const noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        return sftp_ && state_ && state_->authenticated();
#else
        return false;
#endif
    }
    [[nodiscard]] auto channel() noexcept -> Channel& { return channel_; }
    [[nodiscard]] auto stat(std::string_view path) -> std::optional<FileInfo> {
#ifdef TTYPACK_WITH_SSH
        LIBSSH2_SFTP_ATTRIBUTES attributes{};
        if (valid(path) && libssh2_sftp_stat_ex(sftp_, path.data(), static_cast<unsigned>(path.size()),
                                               LIBSSH2_SFTP_STAT, &attributes) == 0) return info(attributes);
#else
        (void)path;
#endif
        return std::nullopt;
    }
    [[nodiscard]] auto read(std::string_view path, std::size_t limit = 16 * 1024 * 1024)
        -> std::optional<std::string> {
#ifdef TTYPACK_WITH_SSH
        auto* handle = open(path, LIBSSH2_FXF_READ, 0, LIBSSH2_SFTP_OPENFILE);
        if (!handle) return std::nullopt;
        auto guard = guard_handle(handle);
        std::string result;
        char bytes[8192];
        for (;;) {
            const auto n = libssh2_sftp_read(handle, bytes, sizeof(bytes));
            if (n == 0) return result;
            if (n < 0 || static_cast<std::size_t>(n) > limit - result.size()) return std::nullopt;
            result.append(bytes, static_cast<std::size_t>(n));
        }
#else
        (void)path; (void)limit; return std::nullopt;
#endif
    }
    /// Refuse overwrite by default. A failed transfer may leave a partial file.
    [[nodiscard]] auto write(std::string_view path, std::string_view bytes, bool overwrite = false) -> bool {
#ifdef TTYPACK_WITH_SSH
        auto* handle = open(path, LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT |
                            (overwrite ? LIBSSH2_FXF_TRUNC : LIBSSH2_FXF_EXCL), 0600, LIBSSH2_SFTP_OPENFILE);
        if (!handle) return false;
        auto guard = guard_handle(handle);
        while (!bytes.empty()) {
            const auto n = libssh2_sftp_write(handle, bytes.data(), bytes.size());
            if (n <= 0) return false;
            bytes.remove_prefix(static_cast<std::size_t>(n));
        }
        const int result = libssh2_sftp_close_handle(guard.release());
        if (result != 0) state_->link.close();
        return result == 0;
#else
        (void)path; (void)bytes; (void)overwrite; return false;
#endif
    }
    [[nodiscard]] auto list(std::string_view path, std::size_t limit = 10000)
        -> std::optional<std::vector<DirectoryEntry>> {
#ifdef TTYPACK_WITH_SSH
        auto* handle = open(path, 0, 0, LIBSSH2_SFTP_OPENDIR);
        if (!handle) return std::nullopt;
        auto guard = guard_handle(handle);
        std::vector<DirectoryEntry> entries;
        char name[4096];
        for (;;) {
            LIBSSH2_SFTP_ATTRIBUTES attributes{};
            const int n = libssh2_sftp_readdir_ex(handle, name, sizeof(name), nullptr, 0, &attributes);
            if (n == 0) return entries;
            if (n < 0 || entries.size() >= limit || static_cast<std::size_t>(n) > sizeof(name)) return std::nullopt;
            entries.push_back({std::string(name, static_cast<std::size_t>(n)), info(attributes)});
        }
#else
        (void)path; (void)limit; return std::nullopt;
#endif
    }
    [[nodiscard]] auto remove(std::string_view path) -> bool {
#ifdef TTYPACK_WITH_SSH
        return valid(path) && libssh2_sftp_unlink_ex(sftp_, path.data(), static_cast<unsigned>(path.size())) == 0;
#else
        (void)path; return false;
#endif
    }
    [[nodiscard]] auto mkdir(std::string_view path, long mode = 0700) -> bool {
#ifdef TTYPACK_WITH_SSH
        return valid(path) && libssh2_sftp_mkdir_ex(sftp_, path.data(), static_cast<unsigned>(path.size()), mode) == 0;
#else
        (void)path; (void)mode; return false;
#endif
    }
    void close() noexcept {
#ifdef TTYPACK_WITH_SSH
        if (sftp_ && libssh2_sftp_shutdown(std::exchange(sftp_, nullptr)) != 0 && state_) state_->link.close();
        state_.reset();
#endif
    }
private:
    friend class Session;
    Channel channel_;
#ifdef TTYPACK_WITH_SSH
    Sftp(std::shared_ptr<detail::State> state, LIBSSH2_SFTP* sftp) : state_(std::move(state)), sftp_(sftp) {}
    [[nodiscard]] auto valid(std::string_view path) const -> bool {
        return connected() && !path.empty() && detail::text_ok(path);
    }
    auto open(std::string_view path, unsigned long flags, long mode, int type) -> LIBSSH2_SFTP_HANDLE* {
        return valid(path) ? libssh2_sftp_open_ex(sftp_, path.data(), static_cast<unsigned>(path.size()), flags, mode, type)
                           : nullptr;
    }
    struct HandleDeleter {
        detail::State* state;
        void operator()(LIBSSH2_SFTP_HANDLE* handle) const noexcept {
            if (libssh2_sftp_close_handle(handle) != 0) state->link.close();
        }
    };
    auto guard_handle(LIBSSH2_SFTP_HANDLE* handle) -> std::unique_ptr<LIBSSH2_SFTP_HANDLE, HandleDeleter> {
        return {handle, HandleDeleter{state_.get()}};
    }
    static auto info(const LIBSSH2_SFTP_ATTRIBUTES& a) -> FileInfo {
        return {a.filesize, a.flags, a.permissions, a.uid, a.gid, a.mtime};
    }
    std::shared_ptr<detail::State> state_;
    LIBSSH2_SFTP* sftp_{};
#endif
};

class AgentClient {
public:
    [[nodiscard]] auto available() const noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        const auto* path = std::getenv("SSH_AUTH_SOCK");
        struct ::stat status{};
        return path && ::stat(path, &status) == 0 && S_ISSOCK(status.st_mode);
#else
        return false;
#endif
    }
};

class Session {
public:
    explicit Session(net::Link link = {}) : link_(std::move(link)) {}
    Session(const Session&) = delete;
    auto operator=(const Session&) -> Session& = delete;
    Session(Session&&) noexcept = default;
    auto operator=(Session&&) noexcept -> Session& = default;

    /// Perform SSH negotiation only. No user authentication is possible until
    /// verify() has matched a caller-approved pin or known_hosts entry.
    [[nodiscard]] auto handshake(const net::Addr& address, std::chrono::milliseconds timeout = std::chrono::seconds(10))
        -> bool {
#ifdef TTYPACK_WITH_SSH
        if (state_ || link_.fd() < 0 || link_.pending_bytes() || address.host.empty() || !detail::text_ok(address.host) ||
            address.port == 0 || !detail::init()) return false;
        auto state = std::make_shared<detail::State>();
        state->link = std::move(link_);
        state->session = libssh2_session_init();
        if (!state->session) return false;
        libssh2_session_set_blocking(state->session, 1);
        libssh2_session_set_timeout(state->session, static_cast<long>(std::clamp<long long>(timeout.count(), 1, LONG_MAX)));
        if (!detail::modern_methods(state->session) ||
            libssh2_session_handshake(state->session, state->link.fd()) != 0) return false;
        state->host = address.host; state->port = address.port;
        state_ = std::move(state);
        return true;
#else
        (void)address; (void)timeout; return false;
#endif
    }
    [[nodiscard]] auto host_key_sha256() const -> std::string {
#ifdef TTYPACK_WITH_SSH
        if (state_ && state_->alive()) return detail::fingerprint(state_->session);
#endif
        return {};
    }
    [[nodiscard]] auto verify(const KnownHosts& known) -> bool {
#ifdef TTYPACK_WITH_SSH
        if (!state_ || !state_->alive()) return false;
        if (state_->verified) return true;
        const auto fingerprint = host_key_sha256();
        if (fingerprint.empty()) return false;
        for (const auto& entry : known.pins_) if (entry.host == state_->host && entry.port == state_->port) {
            state_->verified = entry.hash == fingerprint;
            return state_->verified;
        }
        if (known.file_.empty() || !detail::text_ok(known.file_)) return false;
        auto* list = libssh2_knownhost_init(state_->session);
        if (!list) return false;
        const std::unique_ptr<LIBSSH2_KNOWNHOSTS, decltype(&libssh2_knownhost_free)> guard(list, libssh2_knownhost_free);
        // libssh2 handles plain and hashed hosts. Do not silently ignore
        // OpenSSH revocation or CA markers, whose semantics are not implemented here.
        std::ifstream input(known.file_, std::ios::binary);
        if (!input) return false;
        std::string contents;
        char block[4096];
        while (input.read(block, sizeof(block)) || input.gcount()) {
            if (static_cast<std::size_t>(input.gcount()) > 4 * 1024 * 1024 - contents.size()) return false;
            contents.append(block, static_cast<std::size_t>(input.gcount()));
        }
        if (input.bad() || !net::detail::no_nul(contents)) return false;
        std::string_view lines(contents);
        while (!lines.empty()) {
            const auto end = lines.find('\n');
            const auto line = lines.substr(0, end);
            const auto start = line.find_first_not_of(" \t\r");
            if (start != std::string_view::npos && line[start] != '#') {
                if (line[start] == '@' || line.size() > 65536) return false;
                const auto record = std::string(line) + "\n";
                if (libssh2_knownhost_readline(list, record.c_str(), record.size(), LIBSSH2_KNOWNHOST_FILE_OPENSSH) < 0)
                    return false;
            }
            if (end == std::string_view::npos) break;
            lines.remove_prefix(end + 1);
        }
        std::size_t length{};
        int type{};
        const auto* key = libssh2_session_hostkey(state_->session, &length, &type);
        if (!key || !length) return false;
        int mask{};
        switch (type) {
        case LIBSSH2_HOSTKEY_TYPE_RSA: mask = LIBSSH2_KNOWNHOST_KEY_SSHRSA; break;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: mask = LIBSSH2_KNOWNHOST_KEY_ECDSA_256; break;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: mask = LIBSSH2_KNOWNHOST_KEY_ECDSA_384; break;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: mask = LIBSSH2_KNOWNHOST_KEY_ECDSA_521; break;
        case LIBSSH2_HOSTKEY_TYPE_ED25519: mask = LIBSSH2_KNOWNHOST_KEY_ED25519; break;
        default: return false;
        }
        state_->verified = libssh2_knownhost_checkp(list, state_->host.c_str(), state_->port, key, length,
            LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | mask, nullptr) == LIBSSH2_KNOWNHOST_CHECK_MATCH;
        return state_->verified;
#else
        (void)known; return false;
#endif
    }
    [[nodiscard]] static auto connect(const net::Addr& address, const KnownHosts& known) -> std::optional<Session> {
        if (!available) return std::nullopt;
        auto link = net::Link::connect(address);
        if (!link) return std::nullopt;
        Session session(std::move(*link));
        if (!session.handshake(address) || !session.verify(known)) return std::nullopt;
        return session;
    }
    [[nodiscard]] auto auth(const Auth& auth) noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        if (!state_ || !state_->alive() || !state_->verified || auth.user.empty() || !detail::text_ok(auth.user)) return false;
        if (state_->authenticated()) return false;
        auto* session = state_->session;
        int result = -1;
        switch (auth.method) {
        case Auth::Method::Password:
            if (detail::text_ok(auth.password))
                result = libssh2_userauth_password_ex(session, auth.user.c_str(), static_cast<unsigned>(auth.user.size()),
                    auth.password.c_str(), static_cast<unsigned>(auth.password.size()), nullptr);
            break;
        case Auth::Method::KeyFile:
            if (!auth.private_key.empty() && detail::text_ok(auth.private_key) && detail::text_ok(auth.public_key) &&
                detail::text_ok(auth.passphrase))
                result = libssh2_userauth_publickey_fromfile_ex(session, auth.user.c_str(),
                    static_cast<unsigned>(auth.user.size()), auth.public_key.empty() ? nullptr : auth.public_key.c_str(),
                    auth.private_key.c_str(), auth.passphrase.c_str());
            break;
        case Auth::Method::Agent: {
            auto* agent = libssh2_agent_init(session);
            if (!agent) break;
            if (libssh2_agent_connect(agent) == 0 && libssh2_agent_list_identities(agent) == 0) {
                struct libssh2_agent_publickey *previous = nullptr, *identity = nullptr;
                while (libssh2_agent_get_identity(agent, &identity, previous) == 0) {
                    result = libssh2_agent_userauth(agent, auth.user.c_str(), identity);
                    if (result == 0) break;
                    previous = identity;
                }
            }
            (void)libssh2_agent_disconnect(agent);
            libssh2_agent_free(agent);
            break;
        }
        case Auth::Method::KeyboardInteractive:
            if (auth.prompt) {
                detail::Interactive context{&auth.prompt};
                auto** abstract = libssh2_session_abstract(session);
                auto* old = std::exchange(*abstract, &context);
                result = libssh2_userauth_keyboard_interactive_ex(session, auth.user.c_str(),
                    static_cast<unsigned>(auth.user.size()), detail::answer);
                *abstract = old;
                if (context.failed) { state_->link.close(); return false; }
            }
            break;
        }
        return result == 0 && authenticated();
#else
        (void)auth; return false;
#endif
    }
    [[nodiscard]] auto authenticated() const noexcept -> bool {
#ifdef TTYPACK_WITH_SSH
        return state_ && state_->authenticated();
#else
        return false;
#endif
    }
    [[nodiscard]] auto open_channel() -> Channel {
#ifdef TTYPACK_WITH_SSH
        if (authenticated()) return Channel(state_, libssh2_channel_open_session(state_->session));
#endif
        return Channel{};
    }
    [[nodiscard]] auto open_pty(const PtyOptions& options = {}) -> Channel {
        auto channel = open_channel();
        if (!channel.request_pty(options) || !channel.shell()) return Channel{};
        return channel;
    }
    [[nodiscard]] auto forward(const net::Addr& target) -> Channel {
#ifdef TTYPACK_WITH_SSH
        if (authenticated() && !target.host.empty() && target.port && detail::text_ok(target.host))
            return Channel(state_, libssh2_channel_direct_tcpip(state_->session, target.host.c_str(), target.port));
#else
        (void)target;
#endif
        return Channel{};
    }
    [[nodiscard]] auto listen_forward(const net::Addr& bind = {"127.0.0.1", 0}, int queue = 16) -> ForwardListener {
#ifdef TTYPACK_WITH_SSH
        if (authenticated() && !bind.host.empty() && detail::text_ok(bind.host) && queue > 0 && queue <= 128) {
            int port{};
            auto* listener = libssh2_channel_forward_listen_ex(state_->session, bind.host.c_str(), bind.port, &port, queue);
            if (listener) return ForwardListener(state_, listener, port);
        }
#else
        (void)bind; (void)queue;
#endif
        return {};
    }
    [[nodiscard]] auto sftp() -> Sftp {
#ifdef TTYPACK_WITH_SSH
        if (authenticated()) return Sftp(state_, libssh2_sftp_init(state_->session));
#endif
        return Sftp{};
    }
    void close() noexcept {
        link_.close();
#ifdef TTYPACK_WITH_SSH
        if (state_) state_->link.close();
        state_.reset();
#endif
    }
private:
    net::Link link_;
#ifdef TTYPACK_WITH_SSH
    std::shared_ptr<detail::State> state_;
#endif
};

} // namespace ttyutils::ssh
