#include "catalogue.hpp"
#include <nng/nng.h>
#include <nng/protocol/reqrep0/rep.h>
#include <chrono>
#include <deque>
#include <map>
#include <string>
#include <iostream>
#include <csignal>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
static volatile sig_atomic_t stopped;
static void stop(int) { stopped = 1; }
/* NNG's ipc transport unlinks a stale socket path before binding, so a second
 * server silently splits clients instead of failing. An advisory lock on a
 * separate file makes single-writer ownership explicit. */
struct EndpointLock {
    int fd;
    explicit EndpointLock(const std::string &url) : fd(::open(tb::endpoint_lock().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600)) {
        struct stat owned{};
        if (fd < 0 || fstat(fd, &owned) || !S_ISREG(owned.st_mode) || owned.st_uid != getuid() || (owned.st_mode & 077))
            throw std::runtime_error("endpoint lock is not a private regular file: " + url);
        if (flock(fd, LOCK_EX | LOCK_NB)) {
            int error = errno;
            ::close(fd); fd = -1;
            throw std::runtime_error(error == EWOULDBLOCK
                ? "another termbox-server already owns " + url
                : std::string("cannot lock endpoint: ") + strerror(error));
        }
    }
    EndpointLock(const EndpointLock &) = delete;
    ~EndpointLock() { if (fd >= 0) ::close(fd); }
};
struct Instance {
    std::chrono::steady_clock::time_point seen;
    std::deque<std::string> messages;
};
int main() {
    nng_socket socket;
    try {
        std::string url = tb::endpoint();
        EndpointLock lock(url);
        umask(0077);
        int rc = nng_rep0_open(&socket);
        if (rc) throw std::runtime_error(nng_strerror(rc));
        nng_socket_set_ms(socket, NNG_OPT_RECVTIMEO, 500);
        nng_socket_set_ms(socket, NNG_OPT_SENDTIMEO, 1000);
        nng_socket_set_size(socket, NNG_OPT_RECVMAXSZ, 16384);
        if ((rc = nng_listen(socket, url.c_str(), nullptr, 0))) {
            nng_close(socket); throw std::runtime_error(nng_strerror(rc));
        }
        signal(SIGINT, stop); signal(SIGTERM, stop);
        std::cout << "termbox-server: listening on " << url << '\n';
        std::map<std::string, Instance> instances;
        while (!stopped) {
            char *data = nullptr; size_t size = 0;
            rc = nng_recv(socket, &data, &size, NNG_FLAG_ALLOC);
            if (rc == NNG_ETIMEDOUT || rc == NNG_EINTR) continue;
            if (rc) break;
            std::string request(data, size); nng_free(data, size);
            auto now = std::chrono::steady_clock::now();
            for (auto it = instances.begin(); it != instances.end();)
                if (now - it->second.seen > std::chrono::seconds(15)) it = instances.erase(it); else ++it;
            std::string reply = "ERR invalid request";
            size_t space = request.find(' '), newline = request.find('\n');
            std::string op = request.substr(0, space);
            std::string id = space == std::string::npos ? "" : request.substr(space + 1, newline == std::string::npos ? newline : newline - space - 1);
            auto it = instances.find(id);
            if (request == "LIST") {
                reply = "OK";
                for (const auto &entry : instances) reply += "\n" + entry.first;
            } else if (tb::valid_name(id) && request.find('\0') == std::string::npos) {
                if (op == "HELLO" && newline == std::string::npos) {
                    if (it != instances.end()) reply = "ERR instance already registered";
                    else if (instances.size() >= 64) reply = "ERR instance limit";
                    else { instances.emplace(id, Instance{now, {}}); reply = "OK"; }
                } else if (it == instances.end()) reply = "ERR unknown instance";
                else if (op == "PING" && newline == std::string::npos) { it->second.seen = now; reply = "OK"; }
                else if (op == "BYE" && newline == std::string::npos) { instances.erase(it); reply = "OK"; }
                else if (op == "SEND" && newline != std::string::npos) {
                    if (request.size() - newline > 8193 || it->second.messages.size() >= 64) reply = "ERR mailbox full or message too large";
                    else { it->second.messages.push_back(request.substr(newline + 1)); reply = "OK"; }
                } else if (op == "RECV" && newline == std::string::npos) {
                    reply = "OK";
                    if (!it->second.messages.empty()) { reply += "\n" + it->second.messages.front(); it->second.messages.pop_front(); }
                }
            }
            nng_send(socket, reply.data(), reply.size(), 0);
        }
        nng_close(socket); return 0;
    } catch (const std::exception &e) { std::cerr << "termbox-server: " << e.what() << '\n'; return 1; }
}
