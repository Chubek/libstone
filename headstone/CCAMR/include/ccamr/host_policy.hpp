#pragma once
/// @file host_policy.hpp
/// @implstring Explicit, per-state capability policy for the host-facing
/// standard libraries (`io`, `os`, `package`, `debug`). The **single
/// authority** is `State::capabilities()` (the frozen `HostCapabilities`
/// record, extended additively with `env`, `clock`, `modules`, path roots and
/// size ceilings); `HostPolicy` is a builder/projection onto it and
/// `install_host_policy` is one assignment. A policy answers four independent
/// questions: may this state use the io library at all, which path prefixes
/// may it read/write, which host facilities (process spawn, environment,
/// clock/date, Lua module search) are allowed, and what are the size/handle
/// ceilings. Every host operation calls one of the `require_*` helpers below;
/// a denial raises `StateError` with `ErrorKind::unsupported` and a stable,
/// documented message. Nothing is silently downgraded. Capabilities default
/// to deny-all, so a default `State` (and `ccamr::run`) is sandboxed without
/// any registration step.
///
/// IMPORTANT: "no IO is available" is **not** a security sandbox. The default
/// policy and `sandboxed()` deny every host facility, but a C++ program that
/// instantiates `State` still has whatever access the operating system gives
/// the process: other headers, native memory, files opened by the caller and
/// the C++ runtime itself are outside this model. Path checks here are
/// *lexical*: `..` is removed and components are compared, but symbolic links
/// are not resolved and the filesystem can change between the check and the
/// operation (TOCTOU). Treat `HostPolicy` as an accident-prevention and
/// auditability mechanism; isolate untrusted code with OS-level confinement.
#include "diagnostic.hpp"
#include "state.hpp"
#include "value.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib {

/// Registry names kept for source compatibility with wave-1 callers. The
/// authority is now `State::capabilities()`; these records are **not** read by
/// any check any more. `kPolicyOpenCount` is the one exception: it is runtime
/// accounting (how many handles this state opened), not policy. Do not use
/// these names for Lua globals; they are reserved to this header.
inline constexpr const char* kPolicyFlags = "__ccamr.host.policy.flags";
inline constexpr const char* kPolicyMaxOpen = "__ccamr.host.policy.max_open_files";
inline constexpr const char* kPolicyMaxBytes = "__ccamr.host.policy.max_bytes";
inline constexpr const char* kPolicyReadRoots = "__ccamr.host.policy.read_roots";
inline constexpr const char* kPolicyWriteRoots = "__ccamr.host.policy.write_roots";
inline constexpr const char* kPolicyOpenCount = "__ccamr.host.io.open_files";

/// Bit assignments for the retired `kPolicyFlags` record. Kept so wave-1
/// source still compiles; no capability check reads them.
inline constexpr std::int64_t policy_bit_io = std::int64_t{1} << 0;
inline constexpr std::int64_t policy_bit_process = std::int64_t{1} << 1;
inline constexpr std::int64_t policy_bit_env = std::int64_t{1} << 2;
inline constexpr std::int64_t policy_bit_clock = std::int64_t{1} << 3;
inline constexpr std::int64_t policy_bit_modules = std::int64_t{1} << 4;
inline constexpr std::int64_t policy_bit_native_modules = std::int64_t{1} << 5;

/// Caller-owned capability policy. Empty roots deny all file access even when
/// `allow_io` is true (io then covers only explicitly supplied handles).
struct HostPolicy {
    bool allow_io = false;
    std::vector<std::string> read_roots{};
    std::vector<std::string> write_roots{};
    bool allow_process = false;
    bool allow_env = false;
    bool allow_clock = false;
    bool allow_modules = false;
    /// Native (C) module loading. Even when true, this wave has no dynamic
    /// loader: `package.cpath` search raises an explicit unsupported error.
    bool allow_native_modules = false;
    std::size_t max_open_files = 8;
    /// Per single read/write/module-source operation. Also caps `io.read("*a")`.
    std::size_t max_bytes = 1024 * 1024;

    /// Optional borrowed stream for io.stdin and filename-less loadfile/dofile.
    std::FILE* chunk_stdin = nullptr;

    /// Nothing: no io, roots, process, environment, clock or module search.
    /// This is the conservative default for embedding.
    static HostPolicy sandboxed() { return HostPolicy{}; }

    /// Convenience profile for local development and tests: read/write below
    /// the current directory, environment and clock on, process and native
    /// modules still off. It is explicitly *not* a sandbox.
    static HostPolicy development() {
        HostPolicy p;
        p.allow_io = true;
        p.read_roots = {"."};
        p.write_roots = {"."};
        p.allow_env = true;
        p.allow_clock = true;
        p.allow_modules = true;
        p.allow_native_modules = false;
        p.max_open_files = 16;
        p.max_bytes = 4 * 1024 * 1024;
        return p;
    }

    /// `development()` with both root lists pointed at `root` instead of the
    /// process working directory. Still not a sandbox.
    static HostPolicy development(std::string root) {
        HostPolicy p = development();
        p.read_roots = {std::move(root)};
        p.write_roots = p.read_roots;
        return p;
    }

    /// Projection onto the frozen `HostCapabilities` record owned by
    /// `State`. This is the *only* place a policy is copied into a state, so
    /// the record and this builder cannot diverge. `filesystem` is true only
    /// when a root is configured; `native_modules` is never set by a Lua-source
    /// policy.
    HostCapabilities to_capabilities() const {
        HostCapabilities caps;
        caps.chunk_stdin = chunk_stdin;
        caps.io = allow_io;
        caps.filesystem = allow_io && (!read_roots.empty() || !write_roots.empty());
        caps.process = allow_process;
        caps.native_modules = allow_native_modules;
        caps.network = false;
        caps.env = allow_env;
        caps.clock = allow_clock;
        caps.modules = allow_modules;
        caps.max_open_files = max_open_files;
        caps.max_bytes = max_bytes;
        caps.read_roots = read_roots;
        caps.write_roots = write_roots;
        return caps;
    }

    /// Inverse projection, so an embedder that only sets `HostCapabilities`
    /// can inspect the equivalent policy (and diagnostics stay consistent).
    static HostPolicy from_capabilities(const HostCapabilities& caps) {
        HostPolicy p;
        p.chunk_stdin = caps.chunk_stdin;
        p.allow_io = caps.io;
        p.read_roots = caps.read_roots;
        p.write_roots = caps.write_roots;
        p.allow_process = caps.process;
        p.allow_env = caps.env;
        p.allow_clock = caps.clock;
        p.allow_modules = caps.modules;
        p.allow_native_modules = caps.native_modules;
        p.max_open_files = caps.max_open_files == 0 ? 1 : caps.max_open_files;
        p.max_bytes = caps.max_bytes == 0 ? 1 : caps.max_bytes;
        return p;
    }
};

namespace detail {

inline std::int64_t policy_int(const State& state, const char* name,
                               std::int64_t fallback) {
    const Value* value = state.find_value(name);
    if (value == nullptr) return fallback;
    if (const auto* i = std::get_if<std::int64_t>(&value->storage())) return *i;
    if (const auto* d = std::get_if<double>(&value->storage()))
        return static_cast<std::int64_t>(*d);
    return fallback;
}




/// Lexically absolute normal form. Relative paths are resolved against the
/// process working directory; failures are reported as an unavailable root.
inline bool normal_path(std::string_view text, std::filesystem::path& out) {
    if (text.empty() || text.find('\0') != std::string_view::npos) return false;
    std::error_code ec;
    std::filesystem::path p = std::filesystem::path(std::string(text)).lexically_normal();
    if (p.is_relative()) {
        const std::filesystem::path cwd = std::filesystem::current_path(ec);
        if (ec) return false;
        p = (cwd / p).lexically_normal();
    }
    out = std::move(p);
    return !out.empty();
}

/// True when `candidate` equals `root` or lies below it, comparing path
/// components (so `/tmp/a` is not inside `/tmp/ab`).
inline bool path_within(const std::filesystem::path& candidate,
                        const std::filesystem::path& root) {
    auto root_it = root.begin();
    auto cand_it = candidate.begin();
    for (; root_it != root.end(); ++root_it, ++cand_it) {
        if (root_it->empty()) continue;  // trailing separators
        if (cand_it == candidate.end() || *cand_it != *root_it) return false;
    }
    return true;
}

inline bool under_any(const std::vector<std::string>& roots, std::string_view path) {
    std::filesystem::path candidate;
    if (!normal_path(path, candidate)) return false;
    for (const std::string& root : roots) {
        std::filesystem::path normalized_root;
        if (!normal_path(root, normalized_root)) continue;
        if (path_within(candidate, normalized_root)) return true;
    }
    return false;
}

[[noreturn]] inline void deny(Span where, std::string message) {
    throw StateError(ErrorKind::unsupported, where, std::move(message));
}


}  // namespace detail

/// Installs `policy` as this state's host authority by copying it into the
/// frozen `HostCapabilities` record (the single authority every check reads).
/// Returns false only if the record could not be assigned (it always can in
/// this implementation, so the return value is kept for source compatibility).
inline bool install_host_policy(State& state, const HostPolicy& policy) {
    state.set_capabilities(policy.to_capabilities());
    return true;
}

/// Every state has a host policy: its `HostCapabilities` record. Capabilities
/// are deny-by-default, so there is no "no policy installed" mode any more.
/// Kept for source compatibility with wave-1 callers.
inline bool host_policy_installed(const State&) { return true; }

/// Reconstructs the effective policy from the state's capability record. All
/// checks in this header read the record directly, so this view can never
/// disagree with enforcement.
inline HostPolicy host_policy_of(const State& state) {
    return HostPolicy::from_capabilities(state.capabilities());
}

/// Reads the byte ceiling (never zero) of the installed policy.
inline std::size_t host_max_bytes(const State& state) {
    return host_policy_of(state).max_bytes;
}

/// No-op retained for source compatibility: capabilities are always in effect
/// and default to deny-all, so a missing policy cannot be observed.
inline void require_host_policy(const State&, Span, std::string_view) {}

inline void require_io(const State& state, Span where, std::string_view operation) {
    if (!state.capabilities().io)
        detail::deny(where, std::string(operation) + ": io capability denied by host policy");
}

inline void require_read(const State& state, Span where, std::string_view operation,
                         std::string_view path) {
    require_io(state, where, operation);
    if (!detail::under_any(state.capabilities().read_roots, path))
        detail::deny(where, std::string(operation) + ": read denied by host policy: '" +
                                std::string(path) + "'");
}

inline void require_write(const State& state, Span where, std::string_view operation,
                          std::string_view path) {
    require_io(state, where, operation);
    if (!detail::under_any(state.capabilities().write_roots, path))
        detail::deny(where, std::string(operation) + ": write denied by host policy: '" +
                                std::string(path) + "'");
}

/// Caps one host transfer. A value above the policy ceiling raises `limit`
/// (not `unsupported`): the capability exists, the request is too large.
inline void require_bytes(const State& state, Span where, std::string_view operation,
                          std::size_t bytes) {
    const std::size_t cap = state.capabilities().max_bytes == 0
                                ? std::size_t{1}
                                : state.capabilities().max_bytes;
    if (bytes > cap)
        throw StateError(ErrorKind::limit, where,
                         std::string(operation) + ": " + std::to_string(bytes) +
                             " bytes exceeds host policy max_bytes " + std::to_string(cap));
}

inline void require_process(const State& state, Span where, std::string_view operation) {
    if (!state.capabilities().process)
        detail::deny(where, std::string(operation) + ": process capability denied by host policy");
}

inline void require_env(const State& state, Span where, std::string_view operation) {
    if (!state.capabilities().env)
        detail::deny(where, std::string(operation) + ": environment capability denied by host policy");
}

inline void require_clock(const State& state, Span where, std::string_view operation) {
    if (!state.capabilities().clock)
        detail::deny(where, std::string(operation) + ": clock capability denied by host policy");
}

inline void require_modules(const State& state, Span where, std::string_view operation) {
    if (!state.capabilities().modules)
        detail::deny(where, std::string(operation) + ": module capability denied by host policy");
}

/// Increments the open-handle counter after checking `max_open_files`.
inline void account_open_file(State& state, Span where, std::string_view operation) {
    require_io(state, where, operation);
    const HostPolicy policy = host_policy_of(state);
    const std::int64_t open = detail::policy_int(state, kPolicyOpenCount, 0);
    if (open < 0 || static_cast<std::size_t>(open) >= policy.max_open_files)
        throw StateError(ErrorKind::limit, where,
                         std::string(operation) + ": max_open_files " +
                             std::to_string(policy.max_open_files) + " reached");
    state.register_value(kPolicyOpenCount, Value(open + 1));
}

inline void account_close_file(State& state) {
    const std::int64_t open = detail::policy_int(state, kPolicyOpenCount, 0);
    if (open > 0) state.register_value(kPolicyOpenCount, Value(open - 1));
}

inline std::size_t open_file_count(const State& state) {
    const std::int64_t open = detail::policy_int(state, kPolicyOpenCount, 0);
    return open < 0 ? 0 : static_cast<std::size_t>(open);
}

}  // namespace ccamr::stdlib
