#pragma once

#include <TTyTk/TTyTk-IPCTools.hpp>
#include <TTyUtils/TTyUtils-EventLoop.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <sys/stat.h>

namespace xtlsh {

namespace loop = ttyutils::loop;
namespace ipc = ttytk::ipc;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

constexpr std::size_t max_script = 256 * 1024;
constexpr std::size_t max_output = 128 * 1024;

inline std::string length_bytes(std::size_t length) {
    std::string header(4, '\0');
    for (auto& byte : header) {
        byte = static_cast<char>((length >> 24) & 0xff);
        length <<= 8;
    }
    return header;
}

inline std::size_t read_length(std::string_view header) {
    std::size_t length = 0;
    for (const unsigned char byte : header.substr(0, 4)) length = (length << 8) | byte;
    return length;
}

inline bool same_user(int fd) {
#ifdef __linux__
    struct ucred credentials {};
    socklen_t size = sizeof(credentials);
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &size) == 0 &&
           size == sizeof(credentials) && credentials.uid == geteuid();
#else
    uid_t uid;
    gid_t gid;
    return getpeereid(fd, &uid, &gid) == 0 && uid == geteuid();
#endif
}

inline fs::path socket_path(const char* name) {
    if (!name || !*name) throw std::runtime_error("missing IPC socket path");
    const auto path = fs::absolute(name);
    struct stat identity {};
    if (stat(path.parent_path().c_str(), &identity) < 0 ||
        !S_ISDIR(identity.st_mode) || identity.st_uid != geteuid() || (identity.st_mode & 0077))
        throw std::runtime_error("IPC socket needs a private directory owned by the current user");
    return path;
}

class IpcServer {
public:
    using Handler = std::function<std::string(std::string_view)>;

    IpcServer(loop::Loop& loop, const char* path, Handler handler)
        : loop_(loop), path_(socket_path(path)), handler_(std::move(handler)) {
        auto listener = ipc::listen(path_.string());
        if (!listener) throw std::runtime_error("listen " + path_.string() + ": " + listener.error().message);
        listener_ = std::move(listener.value());
        if (lstat(path_.c_str(), &identity_) < 0 || !S_ISSOCK(identity_.st_mode))
            throw std::runtime_error("cannot identify the bound IPC socket");
        try {
            if (chmod(path_.c_str(), S_IRUSR | S_IWUSR) < 0)
                throw std::runtime_error("cannot set private IPC socket permissions");
            listen_watch_ = loop.watch(listener_.native_fd(), loop::Readable,
                                       [this](const loop::Event&) { accept(); });
            timer_ = loop.every(1s, [this] { expire(); });
        } catch (...) {
            listen_watch_.cancel();
            cleanup();
            throw;
        }
    }

    IpcServer(const IpcServer&) = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    ~IpcServer() {
        timer_.cancel();
        listen_watch_.cancel();
        for (auto& [fd, peer] : peers_) peer.watch.cancel();
        cleanup();
    }

    [[nodiscard]] bool writing() const {
        return std::any_of(peers_.begin(), peers_.end(), [](const auto& peer) {
            return !peer.second.response.empty();
        });
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Peer {
        ipc::Channel channel;
        loop::FdWatch watch;
        Clock::time_point deadline{Clock::now() + 5s};
        std::string request;
        std::string response;
        std::size_t sent{};
    };

    void cleanup() const {
        struct stat current {};
        if (lstat(path_.c_str(), &current) == 0 && S_ISSOCK(current.st_mode) &&
            current.st_dev == identity_.st_dev && current.st_ino == identity_.st_ino)
            (void)unlink(path_.c_str());
    }

    void accept() {
        for (unsigned i = 0; i < 8; ++i) {
            auto channel = listener_.accept();
            if (!channel) return;
            const int fd = channel.value().native_fd();
            if (peers_.size() >= 16 || !same_user(fd)) continue;
            const auto flags = fcntl(fd, F_GETFL);
            if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) continue;
            auto& peer = peers_.try_emplace(fd).first->second;
            peer.channel = std::move(channel.value());
            peer.watch = loop_.watch(fd, loop::Readable, [this, fd](const loop::Event& event) {
                if (!progress(fd, event)) close_peer(fd);
            });
        }
    }

    bool progress(int fd, const loop::Event& event) {
        auto& peer = peers_.at(fd);
        if (event.ready & (POLLERR | POLLNVAL)) return false;
        if (peer.response.empty()) {
            std::array<char, 8192> bytes;
            // Read only the header until the advertised size is validated.
            const auto target = peer.request.size() < 4 ? 4 : 4 + read_length(peer.request);
            const auto received = recv(fd, bytes.data(), std::min(bytes.size(), target - peer.request.size()), 0);
            if (received <= 0) return received < 0 && (errno == EAGAIN || errno == EINTR);
            peer.request.append(bytes.data(), static_cast<std::size_t>(received));
            if (peer.request.size() < 4) return true;
            const auto length = read_length(peer.request);
            if (length > max_script) return false;
            if (peer.request.size() != length + 4) return true;
            auto response = handler_(std::string_view(peer.request).substr(4));
            peer.response = length_bytes(response.size()) + response;
            peer.watch.set_events(loop::Writable);
        }
        // Try immediately after evaluation so a command requesting quit can
        // still return its small reply before the loop shuts down.
#ifdef MSG_NOSIGNAL
        constexpr int send_flags = MSG_NOSIGNAL;
#else
        constexpr int send_flags = 0; // Channel configured SO_NOSIGPIPE on macOS.
#endif
        const auto written = send(fd, peer.response.data() + peer.sent, peer.response.size() - peer.sent, send_flags);
        if (written <= 0) return written < 0 && (errno == EAGAIN || errno == EINTR) && !(event.ready & POLLHUP);
        peer.sent += static_cast<std::size_t>(written);
        return peer.sent < peer.response.size();
    }

    void close_peer(int fd) {
        const auto found = peers_.find(fd);
        found->second.watch.cancel();
        peers_.erase(found);
    }

    void expire() {
        const auto now = Clock::now();
        for (auto it = peers_.begin(); it != peers_.end();) {
            const auto& [fd, peer] = *it++;
            if (peer.deadline <= now) close_peer(fd);
        }
    }

    loop::Loop& loop_;
    fs::path path_;
    Handler handler_;
    ipc::Channel listener_;
    struct stat identity_ {};
    loop::FdWatch listen_watch_;
    loop::Timer timer_;
    std::map<int, Peer> peers_;
};

} // namespace xtlsh
