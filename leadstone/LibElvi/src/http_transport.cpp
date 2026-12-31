#include "http_transport.h"

#include <httplib.h>
#include <libevt/evt.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>

#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace domhttp::detail {
namespace {

constexpr size_t max_connections = 256;
constexpr size_t max_header_size = 32 * 1024;
constexpr size_t max_body_buffer = 64 * 1024 * 1024;
constexpr size_t max_response_size = 64 * 1024 * 1024;
constexpr size_t io_budget = 64 * 1024;
constexpr uint64_t maintenance_ms = 50;
constexpr uint64_t drain_ms = 5000;

#ifdef MSG_NOSIGNAL
constexpr int send_flags = MSG_NOSIGNAL;
#else
constexpr int send_flags = 0;
#endif

class Socket {
public:
    explicit Socket(int fd = -1) noexcept : fd_(fd) {}
    Socket(Socket&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Socket& operator=(Socket&& other) noexcept {
        reset();
        fd_ = std::exchange(other.fd_, -1);
        return *this;
    }
    ~Socket() { reset(); }
    int get() const noexcept { return fd_; }
    explicit operator bool() const noexcept { return fd_ >= 0; }
    void reset() noexcept {
        if (fd_ >= 0) ::close(std::exchange(fd_, -1));
    }

private:
    int fd_;
};

bool configure(Socket& socket) {
    const int fd = socket.get();
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) < 0) return false;
#endif
    return ::fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
           ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
}

Socket bind_listener(const ServerConfig& config) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICSERV;
    addrinfo* addresses = nullptr;
    const auto port = std::to_string(config.port);
    const char* host = config.address.empty() ? nullptr : config.address.c_str();
    const int result = ::getaddrinfo(host, port.c_str(), &hints, &addresses);
    if (result != 0) {
        spdlog::error("DomHTTP could not resolve listen address: {}", ::gai_strerror(result));
        return Socket{};
    }
    const std::unique_ptr<addrinfo, decltype(&::freeaddrinfo)> candidates(addresses, ::freeaddrinfo);
    for (auto* address = addresses; address; address = address->ai_next) {
        int type = address->ai_socktype;
#if defined(__linux__)
        type |= SOCK_NONBLOCK | SOCK_CLOEXEC;
#endif
        Socket socket(::socket(address->ai_family, type, address->ai_protocol));
        if (!socket || !configure(socket)) continue;
        const int enabled = 1;
        if (::setsockopt(socket.get(), SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) < 0) {
            continue;
        }
        if (::bind(socket.get(), address->ai_addr, address->ai_addrlen) == 0 &&
            ::listen(socket.get(), SOMAXCONN) == 0) {
            return socket;
        }
    }
    return Socket{};
}

std::string_view trim_ows(std::string_view text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

int parse_head(std::string_view head, httplib::Request& request, size_t& body_size,
               size_t max_request_size) {
    const auto line_end = head.find("\r\n");
    const auto line = head.substr(0, line_end);
    const auto method_end = line.find(' ');
    if (method_end == std::string_view::npos) return 400;
    const auto target_end = line.find(' ', method_end + 1);
    if (target_end == std::string_view::npos) return 400;
    request.method = line.substr(0, method_end);
    request.target = line.substr(method_end + 1, target_end - method_end - 1);
    request.version = line.substr(target_end + 1);
    if (!httplib::detail::fields::is_field_name(request.method) || request.target.empty()) return 400;
    if (request.version != "HTTP/1.1" && request.version != "HTTP/1.0") return 505;
    if (request.method == "CONNECT") return 501;
    if (request.target.front() != '/' && !(request.method == "OPTIONS" && request.target == "*")) {
        return 400;
    }
    if (std::any_of(request.target.begin(), request.target.end(), [](unsigned char ch) {
            return ch <= 0x20 || ch >= 0x7f || ch == '#';
        })) return 400;

    const auto query_start = request.target.find('?');
    request.path = httplib::decode_path_component(request.target.substr(0, query_start));
    if (std::any_of(request.path.begin(), request.path.end(), [](unsigned char ch) {
            return ch < 0x20 || ch == 0x7f;
        })) return 400;
    if (query_start != std::string::npos) {
        httplib::detail::parse_query_text(request.target.substr(query_start + 1), request.params);
    }

    // Validate with cpp-httplib's field grammar, keeping framing values in
    // their original wire form instead of URL-decoding the header contents.
    bool has_length = false;
    size_t host_count = 0;
    size_t header_count = 0;
    for (size_t start = line_end == std::string_view::npos ? head.size() : line_end + 2;
         start < head.size();) {
        const auto end = head.find("\r\n", start);
        const auto header = head.substr(start, end - start);
        if (++header_count > 100) return 431;
        const auto colon = header.find(':');
        if (colon == std::string_view::npos) return 400;
        const std::string key(header.substr(0, colon));
        const std::string value(trim_ows(header.substr(colon + 1)));
        if (!httplib::detail::fields::is_field_name(key) ||
            !httplib::detail::fields::is_field_value(value)) return 400;
        if (httplib::detail::case_ignore::equal(key, "Content-Length")) {
            if (has_length || value.empty()) return 400;
            const char* last = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), last, body_size);
            if (parsed.ec == std::errc::result_out_of_range) return 413;
            if (parsed.ec != std::errc{} || parsed.ptr != last) return 400;
            has_length = true;
        } else if (httplib::detail::case_ignore::equal(key, "Host")) {
            if (++host_count != 1 || value.empty() || value.find_first_of(" \t,") != std::string::npos) {
                return 400;
            }
        }
        request.headers.emplace(key, value);
        if (end == std::string_view::npos) break;
        start = end + 2;
    }
    if (request.version == "HTTP/1.1" && host_count != 1) return 400;
    if (request.has_header("Transfer-Encoding")) return has_length ? 400 : 501;
    if (request.has_header("Upgrade")) return 501;
    if (request.has_header("Expect")) return 417;
    if (body_size > max_request_size) return 413;
    return 0;
}

struct Output {
    std::string head;
    std::string body;
};

Output make_error(int status, bool head_only = false) {
    std::string body = httplib::status_message(status);
    body += '\n';
    std::string head = "HTTP/1.1 " + std::to_string(status) + " " +
                       httplib::status_message(status) +
                       "\r\nConnection: close\r\nContent-Type: text/plain; charset=utf-8\r\n"
                       "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    if (head_only) body.clear();
    return {std::move(head), std::move(body)};
}

Output make_output(const httplib::Request& request, httplib::Response response) {
    const bool head_only = request.method == "HEAD";
    const int status = response.status;
    if (status < 200 || status > 599 || response.body.size() > max_response_size) {
        return make_error(500, head_only);
    }
    std::string head = request.version + " " + std::to_string(status) + " " +
                       httplib::status_message(status) + "\r\nConnection: close\r\n";
    if (status != 204 && status != 304) {
        const auto length = head_only && status != 205
            ? response.get_header_value("Content-Length")
            : std::to_string(status == 205 ? 0 : response.body.size());
        head += "Content-Length: " + (length.empty() ? "0" : length) + "\r\n";
    }
    for (const auto& [key, value] : response.headers) {
        if (httplib::detail::case_ignore::equal(key, "Content-Length")) continue;
        const auto room = max_header_size - head.size();
        if (room < 6 || key.size() + value.size() > room - 6) {
            return make_error(500, head_only);
        }
        head += key + ": " + value + "\r\n";
    }
    head += "\r\n";
    if (head_only || status == 204 || status == 205 || status == 304) response.body.clear();
    return {std::move(head), std::move(response.body)};
}

class Transport {
    enum class Phase { reading, handling, writing };

    struct Connection {
        Transport& transport;
        Socket socket;
        uint64_t deadline;
        httplib::Request request;
        std::string head;
        Output output;
        evt_id watch = 0;
        evt_id job = 0;
        size_t body_size = 0;
        size_t body_reserved = 0;
        size_t sent = 0;
        bool parsed = false;
        Phase phase = Phase::reading;
    };

    struct Job {
        Transport& transport;
        int fd;
        size_t request_bytes;
        httplib::Request request;
        Output output;
    };

public:
    Transport(const ServerConfig& config, std::atomic<ServerState>& state,
              std::atomic<uint16_t>& port, const HttpHandler& handler)
        : config_(config), state_(state), port_(port), handler_(handler),
          timeout_ms_(1000ULL * std::max(1, config.connection_timeout)),
          body_budget_(std::max(max_body_buffer, config.max_request_size)),
          worker_count_(std::clamp<size_t>(config.threads, 1, 64)),
          loop_(options(worker_count_)) {}

    bool run() {
        listener_ = bind_listener(config_);
        if (!listener_) return false;
        sockaddr_storage local{};
        socklen_t local_size = sizeof(local);
        if (::getsockname(listener_.get(), reinterpret_cast<sockaddr*>(&local), &local_size) < 0) {
            return false;
        }
        port_.store(local.ss_family == AF_INET6
            ? ntohs(reinterpret_cast<const sockaddr_in6*>(&local)->sin6_port)
            : ntohs(reinterpret_cast<const sockaddr_in*>(&local)->sin_port));

        watch_listener();
        timer_ = loop_.every(maintenance_ms, [this](evt_loop*, evt_id) { maintain(); });
        auto expected = ServerState::starting;
        state_.compare_exchange_strong(expected, ServerState::ready);

        int result = EVT_OK;
        while (timer_ && result == EVT_OK) result = evt_run(loop_.get(), EVT_RUN_ONCE);
        cleanup();
        if (result != EVT_OK) {
            spdlog::error("DomHTTP LibEvt loop: {}", evt_strerror(result));
        }
        return result == EVT_OK && !listener_failed_;
    }

    ~Transport() { cleanup(); }

private:
    static evt_options options(size_t workers) {
        auto options = evt_default_options(EVT_NATIVE);
        options.worker_count = static_cast<unsigned>(workers);
        options.max_pending = max_connections + 2 * workers + 8;
        return options;
    }

    void watch_listener() {
        libevt::check(evt_poll_start(loop_.get(), listener_.get(), EVT_READABLE,
            [](evt_loop*, evt_id, int status, unsigned events, void* data) {
                auto& transport = *static_cast<Transport*>(data);
                if (status != EVT_OK || !(events & EVT_READABLE)) {
                    transport.listener_failed_ = true;
                    transport.begin_drain(evt_now(transport.loop_.get()));
                } else {
                    transport.accept_ready();
                }
            }, this, &listener_watch_));
    }

    void cancel(evt_id& id) noexcept {
        if (id) (void)evt_cancel(loop_.get(), std::exchange(id, 0));
    }

    void watch(Connection& connection, unsigned interest) {
        cancel(connection.watch);
        const auto result = evt_poll_start(loop_.get(), connection.socket.get(), interest,
            [](evt_loop*, evt_id, int status, unsigned events, void* data) {
                auto& connection = *static_cast<Connection*>(data);
                auto& transport = connection.transport;
                if (status != EVT_OK) {
                    transport.close(transport.connections_.find(connection.socket.get()));
                } else if (connection.phase == Phase::reading) {
                    transport.read_ready(connection);
                } else if (events & EVT_WRITABLE) {
                    transport.write_ready(connection);
                } else {
                    transport.close(transport.connections_.find(connection.socket.get()));
                }
            }, &connection, &connection.watch);
        libevt::check(result);
    }

    void accept_ready() {
        // Leave excess connections in the kernel backlog; the maintenance
        // timer also retries after descriptor exhaustion without a busy loop.
        for (size_t accepted = 0; accepted < 32; ++accepted) {
            if (state_.load() == ServerState::stopping || connections_.size() == max_connections) {
                cancel(listener_watch_);
                return;
            }
            sockaddr_storage peer{};
            socklen_t length = sizeof(peer);
            auto* address = reinterpret_cast<sockaddr*>(&peer);
#if defined(__linux__)
            Socket socket(::accept4(listener_.get(), address, &length, SOCK_NONBLOCK | SOCK_CLOEXEC));
#else
            Socket socket(::accept(listener_.get(), address, &length));
#endif
            if (!socket) {
                const int error = errno;
                if (error == EINTR || error == ECONNABORTED) continue;
                if (error != EAGAIN && error != EWOULDBLOCK) cancel(listener_watch_);
                return;
            }
            if (!configure(socket)) continue;
            std::array<char, NI_MAXHOST> host{};
            std::array<char, NI_MAXSERV> port{};
            httplib::Request request;
            if (::getnameinfo(address, length, host.data(), host.size(), port.data(),
                              port.size(), NI_NUMERICHOST | NI_NUMERICSERV) == 0) {
                request.remote_addr = host.data();
                request.remote_port = std::atoi(port.data());
            }
            const int fd = socket.get();
            const auto now = evt_now(loop_.get());
            auto connection = std::make_unique<Connection>(
                Connection{*this, std::move(socket), now + timeout_ms_, std::move(request), {}, {}});
            auto inserted = connections_.emplace(fd, std::move(connection));
            watch(*inserted.first->second, EVT_READABLE);
        }
    }

    void read_ready(Connection& connection) {
        std::array<char, 8192> buffer;
        for (size_t total = 0; total < io_budget;) {
            const auto remaining = connection.parsed
                ? connection.body_size - connection.request.body.size() : buffer.size();
            const auto count = ::recv(connection.socket.get(), buffer.data(),
                                      std::min(buffer.size(), remaining), 0);
            if (count < 0 && errno == EINTR) return;
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
            if (count <= 0) {
                close(connections_.find(connection.socket.get()));
                return;
            }
            total += static_cast<size_t>(count);
            if (connection.parsed) {
                connection.request.body.append(buffer.data(), static_cast<size_t>(count));
            } else {
                connection.head.append(buffer.data(), static_cast<size_t>(count));
                const auto end = connection.head.find("\r\n\r\n");
                if (end == std::string::npos && connection.head.size() <= max_header_size) continue;
                if (end == std::string::npos || end + 4 > max_header_size) {
                    fail(connection, 431);
                    return;
                }
                const auto head = std::string_view(connection.head).substr(0, end);
                const int error = parse_head(head, connection.request, connection.body_size,
                                             config_.max_request_size);
                if (error != 0) {
                    fail(connection, error);
                    return;
                }
                if (connection.body_size > body_budget_ - request_bytes_) {
                    fail(connection, 503);
                    return;
                }
                request_bytes_ += connection.body_size;
                connection.body_reserved = connection.body_size;
                connection.parsed = true;
                const auto copied = std::min(connection.body_size, connection.head.size() - end - 4);
                connection.request.body.assign(connection.head.data() + end + 4, copied);
                std::string{}.swap(connection.head);
            }
            if (connection.request.body.size() == connection.body_size) {
                submit(connection);
                return;
            }
        }
    }

    void submit(Connection& connection) {
        if (jobs_ == 2 * worker_count_ || state_.load() == ServerState::stopping) {
            fail(connection, 503);
            return;
        }
        auto job = std::make_unique<Job>(Job{*this, connection.socket.get(), connection.body_reserved,
                                             std::move(connection.request), {}});
        const int result = evt_work_submit(loop_.get(),
            [](void* data) {
                auto& job = *static_cast<Job*>(data);
                httplib::Response response;
                job.transport.handler_(job.request, response);
                job.output = make_output(job.request, std::move(response));
            },
            [](evt_loop*, evt_id id, int status, void* data) {
                auto& job = *static_cast<Job*>(data);
                auto& transport = job.transport;
                --transport.jobs_;
                transport.request_bytes_ -= job.request_bytes;
                const auto it = transport.connections_.find(job.fd);
                if (it == transport.connections_.end() || it->second->job != id) return;
                auto& connection = *it->second;
                connection.job = 0;
                if (status != EVT_OK) {
                    transport.respond(connection, make_error(500, job.request.method == "HEAD"));
                } else {
                    transport.respond(connection, std::move(job.output));
                }
            }, job.get(), [](void* data) { delete static_cast<Job*>(data); }, &connection.job);
        if (result != EVT_OK) {
            respond(connection, make_error(503, job->request.method == "HEAD"));
            return;
        }
        job.release();
        ++jobs_;
        connection.body_reserved = 0; // the worker record now owns the reservation
        connection.deadline = evt_now(loop_.get()) + timeout_ms_;
        connection.phase = Phase::handling;
        cancel(connection.watch);
    }

    void fail(Connection& connection, int status) {
        const bool head_only = connection.request.method == "HEAD";
        connection.request = {};
        std::string{}.swap(connection.head);
        respond(connection, make_error(status, head_only));
    }

    void respond(Connection& connection, Output output) {
        request_bytes_ -= std::exchange(connection.body_reserved, 0);
        if (output.body.size() > max_response_size - response_bytes_) {
            output = {"HTTP/1.1 503 Service Unavailable\r\n"
                      "Connection: close\r\nContent-Length: 0\r\n\r\n", {}};
        }
        response_bytes_ += output.body.size();
        connection.output = std::move(output);
        connection.phase = Phase::writing;
        connection.deadline = evt_now(loop_.get()) + timeout_ms_;
        watch(connection, EVT_WRITABLE);
    }

    void write_ready(Connection& connection) {
        const auto& output = connection.output;
        const auto total_size = output.head.size() + output.body.size();
        for (size_t remaining = io_budget; remaining && connection.sent < total_size;) {
            auto data = connection.sent < output.head.size()
                ? std::string_view(output.head).substr(connection.sent)
                : std::string_view(output.body).substr(connection.sent - output.head.size());
            const auto count = ::send(connection.socket.get(), data.data(),
                                      std::min(data.size(), remaining), send_flags);
            if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return;
            if (count <= 0) {
                close(connections_.find(connection.socket.get()));
                return;
            }
            connection.sent += static_cast<size_t>(count);
            remaining -= static_cast<size_t>(count);
        }
        if (connection.sent == total_size) close(connections_.find(connection.socket.get()));
    }

    using Connections = std::unordered_map<int, std::unique_ptr<Connection>>;
    Connections::iterator close(Connections::iterator it) noexcept {
        cancel(it->second->watch);
        cancel(it->second->job);
        request_bytes_ -= it->second->body_reserved;
        response_bytes_ -= it->second->output.body.size();
        return connections_.erase(it);
    }

    void begin_drain(uint64_t now) {
        if (drain_deadline_) return;
        state_.store(ServerState::stopping);
        cancel(listener_watch_);
        listener_.reset();
        drain_deadline_ = now + std::min(timeout_ms_, drain_ms);
    }

    void maintain() {
        const auto now = evt_now(loop_.get());
        if (state_.load() == ServerState::stopping) begin_drain(now);
        for (auto it = connections_.begin(); it != connections_.end();) {
            const auto& connection = *it->second;
            if (connection.deadline <= now ||
                (drain_deadline_ && (connection.phase == Phase::reading || drain_deadline_ <= now))) {
                it = close(it);
            } else {
                ++it;
            }
        }
        if (!listener_watch_ && listener_ && connections_.size() < max_connections) watch_listener();
        if (!listener_ && connections_.empty() && jobs_ == 0) cancel(timer_);
    }

    void cleanup() noexcept {
        cancel(timer_);
        cancel(listener_watch_);
        listener_.reset();
        while (!connections_.empty()) close(connections_.begin());
        // LibEvt cannot interrupt an executing handler. Consume its completion
        // before releasing the loop or the handler's owning DomHTTP instance.
        while (jobs_) {
            if (evt_run(loop_.get(), EVT_RUN_ONCE) != EVT_OK) {
                std::this_thread::sleep_for(std::chrono::milliseconds(maintenance_ms));
            }
        }
    }

    const ServerConfig& config_;
    std::atomic<ServerState>& state_;
    std::atomic<uint16_t>& port_;
    const HttpHandler& handler_;
    const uint64_t timeout_ms_;
    const size_t body_budget_;
    const size_t worker_count_;
    libevt::Loop loop_;
    Socket listener_;
    Connections connections_;
    evt_id listener_watch_ = 0;
    evt_id timer_ = 0;
    uint64_t drain_deadline_ = 0;
    size_t request_bytes_ = 0;
    size_t response_bytes_ = 0;
    size_t jobs_ = 0;
    bool listener_failed_ = false;
};

} // namespace

bool run_http(const ServerConfig& config, std::atomic<ServerState>& state,
              std::atomic<uint16_t>& port, const HttpHandler& handler) {
    try {
        return Transport(config, state, port, handler).run();
    } catch (const std::exception& error) {
        spdlog::error("DomHTTP HTTP transport: {}", error.what());
        return false;
    }
}

} // namespace domhttp::detail
