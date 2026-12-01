#pragma once
/// @file stdlib_debug.hpp
/// @implstring Bounded subset of Lua 5.4 `debug`. `traceback` returns the
/// caller's message plus an optional frame listing from the VM seam
/// `__ccamr.debug.frames`; with no seam it says so explicitly instead of
/// pretending a stack exists. `getinfo` builds a table through the table seams
/// and reports the documented native-function subset; absent table seams are
/// an explicit unsupported error. `sethook`/`gethook` (and the debugger entry
/// point `debug.debug`) are always refused. Upvalue operations use the attached
/// VM seam; locals and the registry are not exposed by this library subset.
#include "diagnostic.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "value.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace ccamr::stdlib::debug {

inline constexpr const char* kFramesSeam = "__ccamr.debug.frames";
inline constexpr const char* kUpvaluesSeam = "__ccamr.debug.upvalues";

namespace detail {

using ::ccamr::stdlib::detail::check_string;

inline const Value& arg(std::span<const Value> args, std::size_t i) noexcept {
    return i < args.size() ? args[i] : kNil;
}

inline Value call_seam(State& state, const char* name, std::span<const Value> args, Span where,
                       std::string_view function) {
    const NativeFn* fn = state.find_function(name);
    if (fn == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         std::string(function) + ": seam '" + name + "' is not registered");
    return (*fn)(state, args, where);
}

inline void set_field(State& state, const Value& table, std::string_view key, Value value,
                      Span where) {
    const NativeFn* set = state.find_function(::ccamr::stdlib::detail::kTableSet);
    if (set == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: table write seam is not registered");
    const Value args[] = {table, Value(std::string(key)), std::move(value)};
    (void)(*set)(state, std::span<const Value>(args, 3), where);
}

inline std::string message_of(std::span<const Value> args, Span where) {
    if (args.empty() || args[0].is_nil()) return {};
    return check_string(args, 0, "traceback", where);
}

}  // namespace detail

inline ResultList traceback(State& state, std::span<const Value> args, Span where) {
    std::string message = detail::message_of(args, where);
    message += "\nstack traceback:";
    if (const NativeFn* frames = state.find_function(kFramesSeam)) {
        const Value block = (*frames)(state, std::span<const Value>(), where);
        if (const auto* text = std::get_if<std::string>(&block.storage())) {
            if (!text->empty()) message += "\n";
            message += *text;
            return {Value(std::move(message))};
        }
        throw StateError(ErrorKind::unsupported, where,
                         "debug.traceback: '" + std::string(kFramesSeam) +
                             "' must return a string of frames");
    }
    message += "\n\t(no frame seam is registered; this runtime does not retain a VM stack)";
    return {Value(std::move(message))};
}

inline ResultList getinfo(State& state, std::span<const Value> args, Span where) {
    const Value& subject = detail::arg(args, 0);
    std::string what = "nSluf";
    if (args.size() > 1 && !args[1].is_nil()) what = detail::check_string(args, 1, "getinfo", where);
    (void)what;  // full native description is returned regardless; documented subset
    if (subject.is_nil())
        throw Error(where, "debug.getinfo: function or level expected");
    if (std::string_view(subject.type()) == "number") {
        const auto* level = std::get_if<std::int64_t>(&subject.storage());
        if (level == nullptr || *level < 0 || *level > 1)
            throw StateError(ErrorKind::unsupported, where,
                             "debug.getinfo: only level 0/1 of the current native frame is "
                             "described by this subset");
    }
    const NativeFn* new_table = state.find_function(::ccamr::stdlib::detail::kTableNew);
    if (new_table == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: table construction seam is not registered; this wave "
                         "cannot build the info table");
    const Value table = (*new_table)(state, std::span<const Value>(), where);
    if (std::string_view(table.type()) != "table")
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: table seam did not return a table");
    detail::set_field(state, table, "source", Value("=[C]"), where);
    detail::set_field(state, table, "short_src", Value("[C]"), where);
    detail::set_field(state, table, "what", Value("C"), where);
    detail::set_field(state, table, "namewhat", Value(""), where);
    detail::set_field(state, table, "currentline", Value(std::int64_t{-1}), where);
    detail::set_field(state, table, "linedefined", Value(std::int64_t{-1}), where);
    detail::set_field(state, table, "lastlinedefined", Value(std::int64_t{-1}), where);
    detail::set_field(state, table, "nparams", Value(std::int64_t{0}), where);
    detail::set_field(state, table, "isvararg", Value(true), where);
    detail::set_field(state, table, "nups", Value(std::int64_t{0}), where);
    detail::set_field(state, table, "istailcall", Value(false), where);
    detail::set_field(state, table, "func", subject, where);
    return {table};
}

inline ResultList sethook(State&, std::span<const Value>, Span where) {
    throw StateError(ErrorKind::unsupported, where,
                     "debug.sethook: hooks are not implemented and would not be honoured by "
                     "the reference interpreter");
}

inline ResultList gethook(State&, std::span<const Value>, Span where) {
    throw StateError(ErrorKind::unsupported, where,
                     "debug.gethook: hooks are not implemented by this runtime");
}

inline constexpr std::string_view kNames[] = {
    "debug.gethook", "debug.getinfo", "debug.sethook", "debug.traceback",
    "debug.getupvalue", "debug.setupvalue", "debug.upvalueid", "debug.upvaluejoin",
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "debug.gethook") out = gethook(state, args, where);
    else if (name == "debug.getinfo") out = getinfo(state, args, where);
    else if (name == "debug.sethook") out = sethook(state, args, where);
    else if (name == "debug.traceback") out = traceback(state, args, where);
    else if (name == "debug.getupvalue" || name == "debug.setupvalue" ||
             name == "debug.upvalueid" || name == "debug.upvaluejoin") {
        const auto* seam = state.find_multi_function(kUpvaluesSeam);
        if (seam == nullptr)
            throw StateError(ErrorKind::unsupported, where, std::string(name) + ": no attached VM");
        std::array<Value, 5> input{Value(name.substr(6))};
        // All four functions ignore surplus arguments.
        const std::size_t count = std::min(args.size(), std::size_t{4});
        for (std::size_t i = 0; i < count; ++i) input[i + 1] = args[i];
        out = (*seam)(state, std::span<const Value>(input.data(), count + 1), where).to_vector();
    }
    else return false;
    return true;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown debug function");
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
        throw Error(where, "unknown debug function");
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

}  // namespace ccamr::stdlib::debug
