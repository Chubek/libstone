#pragma once
/// @file stdlib_os.hpp
/// @implstring Lua 5.4 `os` library, one policy check per facility. `clock`,
/// `date`, `time` and `difftime` need the clock capability; `getenv` needs
/// environment access; `remove`/`rename`/`tmpname` go through the write roots.
/// `execute` needs the process capability but is then still refused because
/// the hermetic consumer contract forbids subprocesses; `exit` is refused for
/// the same reason and never terminates the host. `setlocale` reports the
/// portable "C" locale and returns nil for unavailable locales.
/// `date("*t")` and `time(table)` use the host calendar and runtime table
/// storage, with `time(table)` writing back normalized fields.
#include "diagnostic.hpp"
#include "gc.hpp"
#include "host_policy.hpp"
#include "metamethod.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "stdlib_table.hpp"
#include "value.hpp"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace ccamr::stdlib::os {

namespace detail {

using stdlib::detail::arg;
using stdlib::detail::arg_error;
using stdlib::detail::check_integer;
using stdlib::detail::check_string;
using stdlib::detail::opt_integer;
using stdlib::detail::table_get;
using stdlib::detail::table_new;
using stdlib::detail::table_set;

inline std::string os_message(const char* path, const char* action) {
    return std::string("cannot ") + action + " '" + path + "'";
}

inline std::string tmp_candidate(const State& state, int attempt) {
    const HostPolicy policy = host_policy_of(state);
    if (policy.write_roots.empty()) return {};
    return policy.write_roots[0] + "/.ccamr-tmpname-" + std::to_string(attempt) + ".tmp";
}

inline void write_date_fields(State& state, const Value& table, const std::tm& date, Span where,
                              MetamethodHost* host = nullptr) {
    const auto set = [&](const char* name, Value value) {
        const Value key(name);
        if (host != nullptr) {
            metamethod_set(*host, table, key, std::move(value), where);
        } else {
            table_set(state, table, key, value, where);
        }
    };
    set("year", Value(std::int64_t(date.tm_year) + 1900));
    set("month", Value(std::int64_t(date.tm_mon) + 1));
    set("day", Value(std::int64_t(date.tm_mday)));
    set("hour", Value(std::int64_t(date.tm_hour)));
    set("min", Value(std::int64_t(date.tm_min)));
    set("sec", Value(std::int64_t(date.tm_sec)));
    set("yday", Value(std::int64_t(date.tm_yday) + 1));
    set("wday", Value(std::int64_t(date.tm_wday) + 1));
    if (date.tm_isdst >= 0) set("isdst", Value(date.tm_isdst != 0));
}

inline Value read_date_field(State& state, const Value& table, const char* name, Span where) {
    const Value key(name);
    Value field;
    if (native_seams::index_read(state, table, key, field, where)) return field;
    return table_get(state, table, key, where);
}

inline int read_date_integer(State& state, const Value& table, const char* name, Span where,
                            int fallback = -1, int offset = 0) {
    const Value field = read_date_field(state, table, name, where);
    const std::string label = std::string("field '") + name + "'";
    if (field.is_nil()) {
        if (fallback >= 0) return fallback;
        throw Error(where, label + " missing in date table");
    }

    std::int64_t value = 0;
    if (!tointeger(field, value))
        throw Error(where, label + " is not an integer");
    if (value < std::int64_t(std::numeric_limits<int>::min()) + offset ||
        value - offset > std::numeric_limits<int>::max())
        throw Error(where, label + " is out-of-bound");
    return static_cast<int>(value - offset);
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
    std::time_t when;
    if (detail::arg(args, 1).is_nil()) {
        when = std::time(nullptr);
    } else {
        const std::int64_t stamp = detail::check_integer(args, 1, "date", where);
        using TimeLimits = std::numeric_limits<std::time_t>;
        if constexpr (!TimeLimits::is_signed) {
            if (stamp < 0) detail::arg_error(where, "date", 2, "time out-of-bounds");
        }
        if constexpr (TimeLimits::digits < std::numeric_limits<std::int64_t>::digits) {
            if (stamp < static_cast<std::int64_t>(TimeLimits::lowest()) ||
                stamp > static_cast<std::int64_t>(TimeLimits::max()))
                detail::arg_error(where, "date", 2, "time out-of-bounds");
        }
        when = static_cast<std::time_t>(stamp);
    }
    const std::tm* converted = utc ? std::gmtime(&when) : std::localtime(&when);
    if (converted == nullptr)
        throw Error(where, "date result cannot be represented in this installation");
    const std::tm tm_value = *converted;
    if (std::string_view(format.c_str()) == "*t") {
        const Value table = detail::table_new(state, where);
        detail::write_date_fields(state, table, tm_value, where);
        return {table};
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
    const Value& table = detail::arg(args, 0);
    std::time_t when;
    if (table.is_nil()) {
        when = std::time(nullptr);
    } else {
        if (std::string_view(table.type()) != "table")
            detail::arg_error(where, "time", 1, "table expected, got " + std::string(table.type()));

        std::tm fields{};
        fields.tm_year = detail::read_date_integer(state, table, "year", where, -1, 1900);
        fields.tm_mon = detail::read_date_integer(state, table, "month", where, -1, 1);
        fields.tm_mday = detail::read_date_integer(state, table, "day", where);
        fields.tm_hour = detail::read_date_integer(state, table, "hour", where, 12);
        fields.tm_min = detail::read_date_integer(state, table, "min", where, 0);
        fields.tm_sec = detail::read_date_integer(state, table, "sec", where, 0);
        const Value isdst = detail::read_date_field(state, table, "isdst", where);
        fields.tm_isdst = isdst.is_nil() ? -1 : int(isdst.truthy());
        when = std::mktime(&fields);
        // Unlike a new os.date table, normalization honors __newindex.
        GcHeap* heap = state.gc_heap();
        detail::write_date_fields(state, table, fields, where,
                                  heap == nullptr ? nullptr : heap->metamethod_host());
    }
    if constexpr (std::numeric_limits<std::time_t>::digits >
                  std::numeric_limits<std::int64_t>::digits) {
        if (when > static_cast<std::time_t>(std::numeric_limits<std::int64_t>::max()))
            throw Error(where, "time result cannot be represented in this installation");
        if constexpr (std::numeric_limits<std::time_t>::is_signed) {
            if (when < static_cast<std::time_t>(std::numeric_limits<std::int64_t>::min()))
                throw Error(where, "time result cannot be represented in this installation");
        }
    }
    if (when == static_cast<std::time_t>(-1))
        throw Error(where, "time result cannot be represented in this installation");
    return {Value(static_cast<std::int64_t>(when))};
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
    const auto category = detail::arg(args, 1).is_nil()
        ? std::string("all") : detail::check_string(args, 1, "setlocale", where);
    if (category != "all" && category != "collate" && category != "ctype" &&
        category != "monetary" && category != "numeric" && category != "time")
        detail::arg_error(where, "setlocale", 2, "invalid option '" + category + "'");
    if (args.empty() || args[0].is_nil()) return {Value("C")};
    const std::string locale = detail::check_string(args, 0, "setlocale", where);
    if (locale == "C" || locale == "POSIX" || locale.empty()) return {Value("C")};
    return {Value()};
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
