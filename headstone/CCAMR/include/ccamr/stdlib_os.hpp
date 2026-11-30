#pragma once
/// @file stdlib_os.hpp
/// @implstring Lua 5.4 `os` library, one policy check per facility. `clock`,
/// `date`, `time` and `difftime` need the clock capability; `getenv` needs
/// environment access; `remove`/`rename`/`tmpname` go through the write roots;
/// `execute` needs the process capability but is then still refused because
/// the hermetic consumer contract forbids subprocesses; `exit` is refused for
/// the same reason and never terminates the host. `setlocale` reports the
/// portable "C" locale and refuses changes. Every refusal is an explicit
/// `StateError` with a stable message; nothing falls back silently.
#include "diagnostic.hpp"
#include "host_policy.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "value.hpp"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <string_view>
#include <utility>

namespace ccamr::stdlib::os {

namespace detail {

using ::ccamr::stdlib::detail::check_integer;
using ::ccamr::stdlib::detail::check_string;
using ::ccamr::stdlib::detail::opt_integer;

inline const Value& arg(std::span<const Value> args, std::size_t i) noexcept {
    return i < args.size() ? args[i] : kNil;
}

inline std::string os_message(const char* path, const char* action) {
    return std::string("cannot ") + action + " '" + path + "'";
}

inline std::string tmp_candidate(const State& state, int attempt) {
    const HostPolicy policy = host_policy_of(state);
    if (policy.write_roots.empty()) return {};
    return policy.write_roots[0] + "/.ccamr-tmpname-" + std::to_string(attempt) + ".tmp";
}

}  // namespace detail

inline ResultList clock(State& state, std::span<const Value>, Span where) {
    require_clock(state, where, "os.clock");
    const double seconds = double(std::clock()) / double(CLOCKS_PER_SEC);
    return {Value(seconds)};
}

inline ResultList date(State& state, std::span<const Value> args, Span where) {
    require_clock(state, where, "os.date");
    std::string format = "%c";
    if (args.size() > 0 && !args[0].is_nil()) format = detail::check_string(args, 0, "date", where);
    if (format.size() > 1024)
        throw StateError(ErrorKind::limit, where, "os.date: format is too long");
    bool utc = false;
    if (!format.empty() && format[0] == '!') {
        utc = true;
        format.erase(0, 1);
    }
    if (format == "*t" || (format.size() >= 2 && format[1] == 't' && format[0] == '*'))
        throw StateError(ErrorKind::unsupported, where,
                         "os.date: '*t' returns a table, which requires the table seam; use "
                         "a strftime format string instead");
    const std::int64_t now = args.size() > 1
                                 ? detail::check_integer(args, 1, "date", where)
                                 : static_cast<std::int64_t>(std::time(nullptr));
    const std::time_t when = static_cast<std::time_t>(now);
    std::tm tm_value{};
    if (utc) {
        const std::tm* converted = std::gmtime(&when);
        if (converted == nullptr) return {Value(), Value("os.date: time out of range")};
        tm_value = *converted;
    } else {
        const std::tm* converted = std::localtime(&when);
        if (converted == nullptr) return {Value(), Value("os.date: time out of range")};
        tm_value = *converted;
    }
    std::array<char, 512> buffer{};
    const std::size_t written = std::strftime(buffer.data(), buffer.size(), format.c_str(), &tm_value);
    if (written == 0 && !format.empty())
        throw StateError(ErrorKind::limit, where,
                         "os.date: formatted result exceeds the 512-byte host buffer");
    return {Value(std::string(buffer.data(), written))};
}

inline ResultList time(State& state, std::span<const Value> args, Span where) {
    require_clock(state, where, "os.time");
    if (!args.empty() && !args[0].is_nil() && std::string_view(args[0].type()) == "table")
        throw StateError(ErrorKind::unsupported, where,
                         "os.time(table): table field access requires the table seam");
    return {Value(static_cast<std::int64_t>(std::time(nullptr)))};
}

inline ResultList difftime(State& state, std::span<const Value> args, Span where) {
    require_clock(state, where, "os.difftime");
    const std::int64_t t2 = detail::check_integer(args, 0, "difftime", where);
    const std::int64_t t1 = detail::check_integer(args, 1, "difftime", where);
    return {Value(double(t2) - double(t1))};
}

inline ResultList getenv(State& state, std::span<const Value> args, Span where) {
    require_env(state, where, "os.getenv");
    const std::string name = detail::check_string(args, 0, "getenv", where);
    if (name.empty() || name.find('=') != std::string::npos)
        throw Error(where, "os.getenv: invalid variable name");
    const char* value = std::getenv(name.c_str());
    if (value == nullptr) return {Value()};
    return {Value(std::string(value))};
}

inline ResultList remove(State& state, std::span<const Value> args, Span where) {
    const std::string path = detail::check_string(args, 0, "remove", where);
    require_write(state, where, "os.remove", path);
    if (std::remove(path.c_str()) != 0)
        return {Value(), Value(detail::os_message(path.c_str(), "remove"))};
    return {Value(true)};
}

inline ResultList rename(State& state, std::span<const Value> args, Span where) {
    const std::string from = detail::check_string(args, 0, "rename", where);
    const std::string to = detail::check_string(args, 1, "rename", where);
    require_write(state, where, "os.rename", from);
    require_write(state, where, "os.rename", to);
    if (std::rename(from.c_str(), to.c_str()) != 0)
        return {Value(), Value(detail::os_message(from.c_str(), "rename"))};
    return {Value(true)};
}

inline ResultList setlocale(State& state, std::span<const Value> args, Span where) {
    require_host_policy(state, where, "os.setlocale");
    if (args.empty() || args[0].is_nil()) return {Value("C")};
    const std::string locale = detail::check_string(args, 0, "setlocale", where);
    if (locale == "C" || locale == "POSIX" || locale.empty()) return {Value("C")};
    throw StateError(ErrorKind::unsupported, where,
                     "os.setlocale: changing the process locale is not supported (only the "
                     "portable 'C' locale is reported)");
}

inline ResultList tmpname(State& state, std::span<const Value>, Span where) {
    require_io(state, where, "os.tmpname");
    const HostPolicy policy = host_policy_of(state);
    if (policy.write_roots.empty())
        throw StateError(ErrorKind::unsupported, where,
                         "os.tmpname: no write root is configured by host policy");
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const std::string candidate = detail::tmp_candidate(state, attempt);
        if (candidate.empty()) break;
        require_write(state, where, "os.tmpname", candidate);
        std::FILE* probe = std::fopen(candidate.c_str(), "rb");
        if (probe == nullptr) return {Value(candidate)};
        std::fclose(probe);
    }
    throw StateError(ErrorKind::limit, where, "os.tmpname: no free temporary name");
}

inline ResultList execute(State& state, std::span<const Value> args, Span where) {
    require_process(state, where, "os.execute");
    (void)detail::check_string(args, 0, "execute", where);
    throw StateError(ErrorKind::unsupported, where,
                     "os.execute: spawning processes is forbidden by the hermetic consumer "
                     "contract; the process capability only governs the policy check");
}

inline ResultList exit(State& state, std::span<const Value> args, Span where) {
    require_process(state, where, "os.exit");
    (void)detail::opt_integer(args, 0, "exit", 0, where);
    throw StateError(ErrorKind::unsupported, where,
                     "os.exit: terminating the host process is not supported; return from "
                     "the entry point instead");
}

inline constexpr std::string_view kNames[] = {
    "os.clock", "os.date", "os.difftime", "os.execute", "os.exit", "os.getenv",
    "os.remove", "os.rename", "os.setlocale", "os.time", "os.tmpname",
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "os.clock") out = clock(state, args, where);
    else if (name == "os.date") out = date(state, args, where);
    else if (name == "os.difftime") out = difftime(state, args, where);
    else if (name == "os.execute") out = execute(state, args, where);
    else if (name == "os.exit") out = exit(state, args, where);
    else if (name == "os.getenv") out = getenv(state, args, where);
    else if (name == "os.remove") out = remove(state, args, where);
    else if (name == "os.rename") out = rename(state, args, where);
    else if (name == "os.setlocale") out = setlocale(state, args, where);
    else if (name == "os.time") out = time(state, args, where);
    else if (name == "os.tmpname") out = tmpname(state, args, where);
    else return false;
    return true;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown os function");
    return out.empty() ? Value() : out[0];
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_adapters(std::index_sequence<Index...>) {
    return {{&adapter<Index>...}};
}

inline constexpr auto kAdapters =
    make_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});

/// Full-result-list entry: Lua sees `io.open`'s nil+message, `os.date`'s
/// table form, `debug.getinfo` tables and so on, not just the first value.
template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown os function");
    return ValueList(std::move(out));
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi_adapters(
    std::index_sequence<Index...>) {
    return {{&multi_adapter<Index>...}};
}

inline constexpr auto kMultiAdapters =
    make_multi_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});

}  // namespace detail

inline std::size_t register_library(State& state) {
    std::size_t added = 0;
    for (std::size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
        if (state.register_function(kNames[i], detail::kAdapters[i])) ++added;
        state.register_multi_function(kNames[i], detail::kMultiAdapters[i]);
    }
    return added;
}

}  // namespace ccamr::stdlib::os
