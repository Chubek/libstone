#pragma once
/// @file stdlib_package.hpp
/// @implstring Lua 5.4 `package` plus `require`, bounded and policy-checked.
/// The module search itself is implemented (`package.searchpath`), but the
/// *result* of a search is only executed through the optional per-state chunk
/// loader seam `__ccamr.host.load` (declared by the pure standard library as
/// `stdlib::detail::kHostLoad`). When that seam is absent `require` raises
/// `ErrorKind::unsupported` instead of returning source text masquerading as a
/// function. Native/C loading is refused even when `allow_native_modules` is
/// set: this header has no dynamic loader, and `package.loadlib` exists only to
/// deny explicitly (capability first, then the missing loader). `package.loaded` and
/// `package.preload` are per-state caches, not Lua tables, because this wave
/// cannot construct a table value here; `require` still consults both.
#include "diagnostic.hpp"
#include "host_policy.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "value.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib::package {

inline constexpr const char* kPathKey = "__ccamr.package.path";
inline constexpr const char* kCpathKey = "__ccamr.package.cpath";
inline constexpr const char* kConfigKey = "__ccamr.package.config";
inline constexpr const char* kSearchersKey = "__ccamr.package.searchers";
inline constexpr const char* kLoadedPrefix = "__ccamr.package.loaded.";
inline constexpr const char* kPreloadPrefix = "__ccamr.package.preload.";

namespace detail {

using ::ccamr::stdlib::detail::check_string;

inline const Value& arg(std::span<const Value> args, std::size_t i) noexcept {
    return i < args.size() ? args[i] : kNil;
}

inline std::string registry_string(const State& state, const char* key,
                                   std::string_view fallback = {}) {
    const Value* value = state.find_value(key);
    if (value == nullptr) return std::string(fallback);
    if (const auto* s = std::get_if<std::string>(&value->storage())) return *s;
    return std::string(fallback);
}

inline bool allowed_read(const State& state, std::string_view path) {
    return ::ccamr::stdlib::detail::under_any(host_policy_of(state).read_roots, path);
}

inline bool file_exists(const std::string& path, std::size_t& size) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const std::streamoff end = in.tellg();
    size = end < 0 ? 0 : static_cast<std::size_t>(end);
    return true;
}

inline std::string substitute(std::string_view name, std::string_view path,
                              std::string_view sep, std::string_view rep) {
    std::string converted(name);
    if (!sep.empty()) {
        std::size_t pos = 0;
        while ((pos = converted.find(sep, pos)) != std::string::npos) {
            converted.replace(pos, sep.size(), rep);
            pos += rep.size();
        }
    }
    std::string out(path);
    const std::size_t at = out.find('?');
    if (at != std::string::npos) out.replace(at, 1, converted);
    return out;
}

/// Candidate templates in path order. The policy filter runs *before* any
/// filesystem probe, so a denied directory is not even tested for existence.
inline std::vector<std::string> candidates(const State& state, std::string_view name,
                                           std::string_view path, std::string_view sep,
                                           std::string_view rep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t semi = path.find(';', start);
        const std::size_t stop = semi == std::string_view::npos ? path.size() : semi;
        const std::string_view pattern = path.substr(start, stop - start);
        if (!pattern.empty()) {
            std::string candidate = substitute(name, pattern, sep, rep);
            if (allowed_read(state, candidate)) out.push_back(std::move(candidate));
        }
        if (semi == std::string_view::npos) break;
        start = semi + 1;
    }
    return out;
}

inline void store_loaded(State& state, std::string_view name, Value value) {
    state.register_value(std::string(kLoadedPrefix) + std::string(name), std::move(value));
}

inline const Value* loaded(const State& state, std::string_view name) {
    return state.find_value(std::string(kLoadedPrefix) + std::string(name));
}

inline const Value* preload(const State& state, std::string_view name) {
    return state.find_value(std::string(kPreloadPrefix) + std::string(name));
}

}  // namespace detail

/// Public helper shared by `package.searchpath` and `require`. Returns the
/// found path in `found`; false leaves an explanatory message in `message`.
inline bool searchpath(const State& state, std::string_view name, std::string_view path,
                       std::string_view sep, std::string_view rep, std::string& found,
                       std::string& message) {
    const std::vector<std::string> tries = detail::candidates(state, name, path, sep, rep);
    if (tries.empty()) {
        message = "no candidate under a host-policy read root";
        return false;
    }
    for (const std::string& candidate : tries) {
        std::size_t size = 0;
        if (detail::file_exists(candidate, size)) {
            found = candidate;
            return true;
        }
    }
    message = "module '" + std::string(name) + "' not found";
    return false;
}

inline ResultList searchpath_fn(State& state, std::span<const Value> args, Span where) {
    require_modules(state, where, "package.searchpath");
    const std::string name = detail::check_string(args, 0, "searchpath", where);
    const std::string path =
        args.size() > 1 && !args[1].is_nil()
            ? detail::check_string(args, 1, "searchpath", where)
            : detail::registry_string(state, kPathKey, "./?.lua;./?/init.lua");
    const std::string sep = args.size() > 2 && !args[2].is_nil()
                                ? detail::check_string(args, 2, "searchpath", where)
                                : ".";
    const std::string rep = args.size() > 3 && !args[3].is_nil()
                                ? detail::check_string(args, 3, "searchpath", where)
                                : "/";
    if (path.size() > 65536 || name.size() > 1024)
        throw StateError(ErrorKind::limit, where, "package.searchpath: path or name too long");
    std::string found;
    std::string message;
    if (!searchpath(state, name, path, sep, rep, found, message))
        return {Value(), Value("package.searchpath: " + message)};
    return {Value(found)};
}

inline ResultList require(State& state, std::span<const Value> args, Span where) {
    require_modules(state, where, "require");
    const std::string name = detail::check_string(args, 0, "require", where);
    if (name.empty() || name.size() > 1024)
        throw Error(where, "require: invalid module name");
    if (const Value* cached = detail::loaded(state, name)) return {*cached};
    if (const Value* pre = detail::preload(state, name)) {
        (void)pre;
        throw StateError(ErrorKind::unsupported, where,
                         "require: preloaded module '" + name +
                             "' is not callable (no function values in this wave)");
    }
    std::string found;
    std::string message;
    const std::string path = detail::registry_string(state, kPathKey, "./?.lua;./?/init.lua");
    if (!searchpath(state, name, path, ".", "/", found, message)) {
        const HostPolicy policy = host_policy_of(state);
        if (policy.allow_native_modules) {
            const std::string cpath =
                detail::registry_string(state, kCpathKey, "./?.so");
            if (searchpath(state, name, cpath, ".", "/", found, message))
                throw StateError(ErrorKind::unsupported, where,
                                 "require: native C modules are not supported by this "
                                 "header-only runtime");
        }
        throw Error(where, "require: " + message);
    }
    std::size_t size = 0;
    if (!detail::file_exists(found, size))
        throw Error(where, "require: module '" + name + "' disappeared during load");
    require_bytes(state, where, "require", size);
    const std::size_t cap = host_max_bytes(state);
    std::string source;
    {
        std::ifstream in(found, std::ios::binary);
        if (!in) throw Error(where, "require: cannot open '" + found + "'");
        source.resize(size);
        in.read(&source[0], static_cast<std::streamsize>(size));
        source.resize(static_cast<std::size_t>(in.gcount()));
    }
    if (source.size() > cap)
        throw StateError(ErrorKind::limit, where, "require: module source exceeds max_bytes");
    const NativeFn* loader = state.find_function(::ccamr::stdlib::detail::kHostLoad);
    if (loader == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         "require: chunk loader seam '" +
                             std::string(::ccamr::stdlib::detail::kHostLoad) +
                             "' is not registered; cannot execute module '" + name + "'");
    const std::string chunkname = "@" + found;
    const Value load_args[] = {Value(std::move(source)), Value(chunkname), Value("t")};
    Value result = (*loader)(state, std::span<const Value>(load_args, 3), where);
    if (result.is_nil())
        throw Error(where, "require: loader returned no module value for '" + name + "'");
    detail::store_loaded(state, name, result);
    return {result};
}

/// `package.loadlib(libname, funcname)`. This runtime is header-only and has no
/// dynamic loader, so the function exists to fail *explicitly*: first the
/// native-module capability, then the missing loader. It never pretends to
/// return a function and never opens the file.
inline ResultList loadlib(State& state, std::span<const Value> args, Span where) {
    const std::string library = detail::check_string(args, 0, "package.loadlib", where);
    const std::string entry = detail::check_string(args, 1, "package.loadlib", where);
    (void)library;
    (void)entry;
    if (!state.capabilities().native_modules)
        throw StateError(ErrorKind::unsupported, where,
                         "package.loadlib: native module capability denied by host policy");
    throw StateError(ErrorKind::unsupported, where,
                     "package.loadlib: this header-only runtime has no dynamic loader "
                     "(native C modules are unsupported, including with the capability)");
}

inline constexpr std::string_view kNames[] = {
    "package.loadlib", "package.searchpath", "require",
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "package.loadlib") out = loadlib(state, args, where);
    else if (name == "package.searchpath") out = searchpath_fn(state, args, where);
    else if (name == "require") out = require(state, args, where);
    else return false;
    return true;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown package function");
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
        throw Error(where, "unknown package function");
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

/// Installs package defaults (path/cpath/config/searchers) and functions.
/// `package.loaded`/`preload` tables are absent; their per-state caches are
/// reached by `require` and documented in docs/capabilities.md.
inline std::size_t register_library(State& state) {
    state.register_value(kPathKey, Value("./?.lua;./?/init.lua"));
    state.register_value(kCpathKey, Value(""));
    state.register_value(kConfigKey, Value("/\n;\n?\n!\n-\n"));
    state.register_value(kSearchersKey, Value("preload\npath\ncpath\n"));
    state.register_value("package.path", Value("./?.lua;./?/init.lua"));
    state.register_value("package.cpath", Value(""));
    state.register_value("package.config", Value("/\n;\n?\n!\n-\n"));
    state.register_value("package.searchers", Value("preload\npath\ncpath\n"));
    std::size_t added = 0;
    for (std::size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
        if (state.register_function(kNames[i], detail::kAdapters[i])) ++added;
        state.register_multi_function(kNames[i], detail::kMultiAdapters[i]);
    }
    return added;
}

}  // namespace ccamr::stdlib::package
