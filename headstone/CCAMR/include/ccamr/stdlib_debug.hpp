#pragma once
/// @file stdlib_debug.hpp
/// @implstring Bounded subset of Lua 5.4 `debug`. `traceback` returns the
/// caller's message plus an optional frame listing from the VM seam
/// `__ccamr.debug.frames`; with no seam it says so explicitly instead of
/// pretending it can list frames. `getinfo` keeps Lua 5.4's argument protocol --
/// `debug.getinfo([thread,] f [, what])` with the default option string
/// `"flnStur"` (5.4.9 includes the transfer counters), the thread form accepted
/// for a function subject on any thread and for a level only on the running
/// thread, and the reference argument errors ("number
/// expected, got ...", "number has no integer representation", "string
/// expected, got ...", "invalid option" at the shifted index) -- and takes every
/// field from the VM seam `__ccamr.debug.getinfo`, which returns field/value
/// pairs. Field availability is the reference set: an unknown name has no `name`
/// member and `activelines` exists only for Lua closures. Native call boundaries
/// retain the caller's function when known. `activelines` uses per-instruction source
/// spans, so a multi-line construct is attributed to one line, plus the
/// function's closing `end` line, where the reference's always-emitted final
/// `RETURN` sits. `ftransfer`/`ntransfer` describe values during call and
/// return hooks. Stack levels count the
/// running C function, then the retained Lua frames innermost first, with one
/// level for each real C function call and none for a metamethod the interpreter
/// invokes on the caller's behalf (Lua runs that in the caller's frame), and
/// nothing below the active coroutine's base frame -- the numbering `error`'s
/// level argument uses. Without the seam, `getinfo` is an explicit unsupported
/// error. Hooks, locals and upvalues are served by the attached VM.
#include "diagnostic.hpp"
#include "object.hpp"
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
inline constexpr const char* kGetInfoSeam = "__ccamr.debug.getinfo";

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
    if (!args.empty() && !args[0].is_nil()) message += "\n";
    message += "stack traceback:";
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
    message += "\n\t(no frame seam is registered; this library cannot list frames without one)";
    return {Value(std::move(message))};
}

inline ResultList getinfo(State& state, std::span<const Value> args, Span where) {
    using namespace stdlib::detail;
    // `getthread`: only argument #1 can select a thread, and a thread shifts
    // every other argument one position to the right.
    const std::size_t base = (!args.empty() && is_thread(args[0])) ? 1 : 0;
    // The option string's type is checked first (Lua's `luaL_optstring` accepts
    // numbers by coercion); an invalid letter is only reported once the subject
    // resolved to a real function or frame.
    std::string what = "flnStur";
    if (base + 1 < args.size() && !args[base + 1].is_nil())
        what = check_string(args, base + 1, "getinfo", where);
    // The subject is a function or a stack level; `check_integer` reproduces
    // `luaL_checkinteger`, numeric strings and "number has no integer
    // representation" included.
    Value subject;
    if (is_function(arg(args, base)))
        subject = args[base];
    else
        subject = Value(check_integer(args, base, "getinfo", where));
    const NativeMultiFn* seam = state.find_multi_function(kGetInfoSeam);
    if (seam == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: seam '" + std::string(kGetInfoSeam) +
                             "' is not registered; this runtime retains no function or frame "
                             "metadata without a VM");
    const Value seam_args[] = {base == 1 ? args[0] : Value(), std::move(subject), Value(what)};
    const ValueList pairs =
        (*seam)(state, std::span<const Value>(seam_args, 3), where);
    // A single nil means the level has no frame, which Lua reports as nil. An
    // empty list is a real table with no fields, as for `debug.getinfo(1, "")`.
    if (pairs.size() == 1 && pairs[0].is_nil()) return {Value()};
    if (pairs.size() % 2 != 0)
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: seam '" + std::string(kGetInfoSeam) +
                             "' must return field/value pairs");
    const NativeFn* new_table = state.find_function(::ccamr::stdlib::detail::kTableNew);
    if (new_table == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: table construction seam is not registered; this wave "
                         "cannot build the info table");
    const Value table = (*new_table)(state, std::span<const Value>(), where);
    if (std::string_view(table.type()) != "table")
        throw StateError(ErrorKind::unsupported, where,
                         "debug.getinfo: table seam did not return a table");
    for (std::size_t i = 0; i < pairs.size(); i += 2) {
        const std::string* key = pairs[i].as_string();
        if (key == nullptr)
            throw StateError(ErrorKind::unsupported, where,
                             "debug.getinfo: seam '" + std::string(kGetInfoSeam) +
                                 "' returned a non-string field name");
        detail::set_field(state, table, *key, pairs[i + 1], where);
    }
    return {table};
}

inline ResultList sethook(State& state, std::span<const Value> args, Span where) {
    if (const auto* seam = state.find_multi_function("__ccamr.debug.sethook"))
        return (*seam)(state, args, where).to_vector();
    throw StateError(ErrorKind::unsupported, where,
                     "debug.sethook: hooks require an attached VM");
}

inline ResultList gethook(State& state, std::span<const Value> args, Span where) {
    if (const auto* seam = state.find_multi_function("__ccamr.debug.gethook"))
        return (*seam)(state, args, where).to_vector();
    return {Value()};
}

inline constexpr std::string_view kNames[] = {
    "debug.gethook", "debug.getinfo", "debug.sethook", "debug.traceback",
    "debug.getupvalue", "debug.setupvalue", "debug.upvalueid", "debug.upvaluejoin",
    "debug.getlocal", "debug.setlocal",
    "debug.getuservalue", "debug.setuservalue",
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "debug.gethook") out = gethook(state, args, where);
    else if (name == "debug.getinfo") out = getinfo(state, args, where);
    else if (name == "debug.sethook") out = sethook(state, args, where);
    else if (name == "debug.traceback") out = traceback(state, args, where);
    else if (name == "debug.getuservalue" || name == "debug.setuservalue") {
        using namespace stdlib::detail;
        const bool set = name == "debug.setuservalue";
        const auto fn = name.substr(6);
        (void)opt_integer(args, set ? 2 : 1, fn, 1, where);
        if (set) {
            const auto* object = detail::arg(args, 0).as_object();
            if (!object || object->kind() != ObjectKind::userdata)
                type_error(where, fn, 1, "userdata", arg_type(args, 0));
            if (args.size() < 2) arg_error(where, fn, 2, "value expected");
        }
        // CCAMR's userdata constructor allocates no user-value slots.
        out = {Value()};
    }
    else if (name == "debug.getlocal" || name == "debug.setlocal") {
        const auto* seam = state.find_multi_function("__ccamr." + std::string(name));
        if (!seam) throw StateError(ErrorKind::unsupported, where, std::string(name) + ": no attached VM");
        out = (*seam)(state, args, where).to_vector();
    }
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
