#pragma once
#include <archlld/archlld.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace archlld::ipc {
using Bytes = std::vector<std::uint8_t>;
inline constexpr unsigned protocol_version = 1;

struct Limits {
    std::size_t max_frame = 16u << 20; // request and reply payload bytes
    std::size_t max_inputs = 256;
    std::size_t max_requests = 1024;
    std::chrono::milliseconds timeout{30000}; // one complete I/O exchange
    bool allow_link = true;
};
enum class Operation : std::uint32_t { ping = 0, inspect = 1, link = 2, virtual_load = 3, verify = 4, session_link = 5, session_history = 6, session_compare = 7, session_fork = 8, session_restore = 9 };
enum class Status : std::uint32_t { ok = 0, failed = 1, malformed = 2, denied = 3, limit = 4 };
struct Object {
    std::string name;
    Bytes bytes;
};
struct Request {
    Operation operation = Operation::ping;
    std::vector<Object> inputs;
    std::string format;
    std::uint64_t base = 0x400000;
    std::string entry = "_start";
    bool collect = false, relocatable = false, proof_required = true;
    std::string proof;
    std::string session_name;
    std::uint64_t revision=0,other_revision=0,expected_revision=0;
};
struct Response {
    std::uint64_t id = 0;
    Status status = Status::failed;
    std::string error;
    Bytes image;
    std::string report, proofs, dot;
    Bytes gbin;
};

class Channel;
struct Pair;
Pair make_pair(Limits limits={});
bool available() noexcept;

// Private, directional inherited pipe descriptors are an explicit capability.
// The endpoint is single-thread-affine. No named listener/network is opened.
class Channel {
public:
    Channel() noexcept;
    ~Channel();
    Channel(Channel&&) noexcept;
    Channel& operator=(Channel&&) noexcept;
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    // When available, takes ownership of distinct nonnegative descriptors even on error.
    // Requires an exclusively owned O_RDONLY pipe and O_WRONLY pipe.
    static Channel adopt(int read_fd,int write_fd,Limits limits={});
    bool is_open() const noexcept;
    int read_fd() const noexcept;   // borrowed; -1 if closed
    int write_fd() const noexcept;  // borrowed; -1 if closed
    void close() noexcept;
    const Limits& limits() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit Channel(std::unique_ptr<Impl>) noexcept;
    friend Pair make_pair(Limits);
    friend class Client;
    friend class Service;
};
struct Pair {Channel client,server;};

// Ordered request IDs generated per connected peer. A transport/framing
// failure closes the endpoint; an application error is a recoverable reply.
class Client {
public:
    explicit Client(Channel& channel):channel_(channel){}
    Response call(const Request&,std::stop_token stop={});
private:
    Channel& channel_;
    std::uint64_t next_=1;
};

// No filesystem paths, scripts, native load, or host execution from clients.
// The embedding owner chooses the local context/catalogue and policy limits.
// Dispatch is synchronous and never concurrently reenters the context.
class Service {
public:
    Service(Channel& channel,archlld_context* context,archlld_session* session=nullptr):channel_(channel),context_(context),session_(session){}
    bool serve_one(std::stop_token stop={}); // false means clean EOF/stopped/budget
    void run(std::stop_token stop={});
private:
    Channel& channel_;
    archlld_context* context_;
    archlld_session* session_; // caller-owned, preopened by service owner
    std::uint64_t last_=0;
    std::size_t served_=0;
};
}
