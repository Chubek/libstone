#pragma once
/// @file stdlib_coroutine.hpp
/// @implstring Lua 5.4 `coroutine` over registry seams registered by the VM
/// (`__ccamr.coroutine.*`). Argument validation for the functions that take a
/// thread follows Lua 5.4 (`bad argument #1 ... thread expected`), while an
/// absent seam raises `ErrorKind::unsupported`. `isyieldable` takes an optional
/// thread: no argument asks about the caller, but an explicit value -- `nil`
/// included -- must be a thread, exactly as Lua 5.4's `luaB_yieldable` maps only
/// "no value" onto the running thread. Its argument error is raised through
/// `stdlib::detail::type_error` so the VM can render Lua's call-site name and
/// location prefix. `resume` and `close` use
/// multi-result seams, so every yielded/returned value crosses the native ABI
/// and `coroutine.close` can return `false, error`; `running` returns
/// `thread, is_main`; `yield` throws `YieldSignal` and its resume values are
/// delivered by the VM into the suspended call's result sink. `wrap` asks the
/// VM for a callable wrapper (single-value seam) whose calls forward all
/// arguments/results and propagate the exact error value. Bare `State`s with
/// no VM keep reporting every coroutine operation as unsupported.
#include "diagnostic.hpp"
#include "object.hpp"
#include "state.hpp"
#include "stdlib.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace ccamr::stdlib::coroutine {

inline constexpr const char* kCreateSeam = "__ccamr.coroutine.create";
inline constexpr const char* kStatusSeam = "__ccamr.coroutine.status";
inline constexpr const char* kRunningSeam = "__ccamr.coroutine.running";
inline constexpr const char* kCloseSeam = "__ccamr.coroutine.close";
inline constexpr const char* kIsYieldableSeam = "__ccamr.coroutine.isyieldable";
inline constexpr const char* kWrapSeam = "__ccamr.coroutine.wrap";
/// Full-result-list seams (multi-result natives). The single-value seams above
/// remain for compatibility; these preserve every yielded/returned value.
inline constexpr const char* kResumeMultiSeam = "__ccamr.coroutine.resume";
inline constexpr const char* kRunningMultiSeam = "__ccamr.coroutine.running";
inline constexpr const char* kCloseMultiSeam = "__ccamr.coroutine.close";

namespace detail {

inline const Value& arg(std::span<const Value> args, std::size_t i) noexcept {
    return i < args.size() ? args[i] : kNil;
}

inline const NativeFn& seam_or_raise(const State& state, const char* name, Span where,
                                     std::string_view function) {
    const NativeFn* fn = state.find_function(name);
    if (fn == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         std::string(function) + ": coroutine seam '" + name +
                             "' is not registered by the VM");
    return *fn;
}

inline ResultList call_one(State& state, const NativeFn& fn, std::span<const Value> args,
                           Span where) {
    return {fn(state, args, where)};
}

inline const NativeMultiFn& multi_seam_or_raise(const State& state, const char* name, Span where,
                                                std::string_view function) {
    const NativeMultiFn* fn = state.find_multi_function(name);
    if (fn == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         std::string(function) + ": coroutine seam '" + name +
                             "' is not registered by the VM");
    return *fn;
}

inline ResultList call_multi(State& state, const NativeMultiFn& fn,
                             std::span<const Value> args, Span where) {
    return fn(state, args, where).to_vector();
}

inline std::string argument_type(std::span<const Value> args, std::size_t index) {
    return index < args.size() ? std::string(args[index].type()) : std::string("no value");
}

}  // namespace detail

inline ResultList create(State& state, std::span<const Value> args, Span where) {
    const NativeFn& fn = detail::seam_or_raise(state, kCreateSeam, where, "coroutine.create");
    if (!is_function(detail::arg(args, 0)))
        throw Error(where, "bad argument #1 to 'coroutine.create' (function expected, got " +
                               detail::argument_type(args, 0) + ")");
    return detail::call_one(state, fn, std::span<const Value>(args.data(), 1), where);
}

inline ResultList resume(State& state, std::span<const Value> args, Span where) {
    const NativeMultiFn& fn =
        detail::multi_seam_or_raise(state, kResumeMultiSeam, where, "coroutine.resume");
    if (!is_thread(detail::arg(args, 0)))
        throw Error(where, "bad argument #1 to 'coroutine.resume' (thread expected, got " +
                               detail::argument_type(args, 0) + ")");
    return detail::call_multi(state, fn, args, where);
}

inline ResultList yield(State& state, std::span<const Value> args, Span where) {
    (void)where;
    Value result = coroutine_yield(state, args.data(), args.size());
    return {result};
}

inline ResultList status(State& state, std::span<const Value> args, Span where) {
    const NativeFn& fn = detail::seam_or_raise(state, kStatusSeam, where, "coroutine.status");
    if (!is_thread(detail::arg(args, 0)))
        throw Error(where, "bad argument #1 to 'coroutine.status' (thread expected, got " +
                               detail::argument_type(args, 0) + ")");
    return detail::call_one(state, fn, std::span<const Value>(args.data(), 1), where);
}

inline ResultList running(State& state, std::span<const Value> args, Span where) {
    (void)args;
    const NativeMultiFn& fn =
        detail::multi_seam_or_raise(state, kRunningMultiSeam, where, "coroutine.running");
    return detail::call_multi(state, fn, std::span<const Value>(), where);
}

inline ResultList close(State& state, std::span<const Value> args, Span where) {
    const NativeMultiFn& fn =
        detail::multi_seam_or_raise(state, kCloseMultiSeam, where, "coroutine.close");
    if (!is_thread(detail::arg(args, 0)))
        throw Error(where, "bad argument #1 to 'coroutine.close' (thread expected, got " +
                               detail::argument_type(args, 0) + ")");
    return detail::call_multi(state, fn, args, where);
}

inline ResultList isyieldable(State& state, std::span<const Value> args, Span where) {
    const NativeFn& fn =
        detail::seam_or_raise(state, kIsYieldableSeam, where, "coroutine.isyieldable");
    // Only an absent argument means "the caller": Lua's `luaB_yieldable`
    // applies `getco` to every present value, and `getco` rejects nil.
    if (!args.empty() && !is_thread(args[0]))
        stdlib::detail::type_error(where, "coroutine.isyieldable", 1, "thread",
                                   detail::argument_type(args, 0));
    return detail::call_one(state, fn, args, where);
}

inline ResultList wrap(State& state, std::span<const Value> args, Span where) {
    const NativeFn& fn = detail::seam_or_raise(state, kWrapSeam, where, "coroutine.wrap");
    if (!is_function(detail::arg(args, 0)))
        throw Error(where, "bad argument #1 to 'coroutine.wrap' (function expected, got " +
                               detail::argument_type(args, 0) + ")");
    return detail::call_one(state, fn, std::span<const Value>(args.data(), 1), where);
}

inline constexpr std::string_view kNames[] = {
    "coroutine.close", "coroutine.create", "coroutine.isyieldable", "coroutine.resume",
    "coroutine.running", "coroutine.status", "coroutine.wrap", "coroutine.yield",
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "coroutine.close") out = close(state, args, where);
    else if (name == "coroutine.create") out = create(state, args, where);
    else if (name == "coroutine.isyieldable") out = isyieldable(state, args, where);
    else if (name == "coroutine.resume") out = resume(state, args, where);
    else if (name == "coroutine.running") out = running(state, args, where);
    else if (name == "coroutine.status") out = status(state, args, where);
    else if (name == "coroutine.wrap") out = wrap(state, args, where);
    else if (name == "coroutine.yield") out = yield(state, args, where);
    else return false;
    return true;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown coroutine function");
    return out.empty() ? Value() : out[0];
}

/// Full-result-list entry: `coroutine.resume` must deliver `true` plus every
/// value the coroutine yielded/returned (Lua adjusts the list at the call).
template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown coroutine function");
    return ValueList(std::move(out));
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_adapters(std::index_sequence<Index...>) {
    return {{&adapter<Index>...}};
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi_adapters(
    std::index_sequence<Index...>) {
    return {{&multi_adapter<Index>...}};
}

inline constexpr auto kAdapters =
    make_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});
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

}  // namespace ccamr::stdlib::coroutine
