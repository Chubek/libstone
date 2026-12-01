#pragma once
/// @file stdlib_package.hpp
/// @implstring Lua 5.4 `package` plus `require`, bounded and policy-checked.
/// A running VM supplies Lua-source and preload loaders plus GC-rooted
/// `package.loaded` and `package.preload` tables. Standalone State users can
/// still register the original single-result `__ccamr.host.load` adapter.
/// Native/C loading is refused even when `allow_native_modules` is set.
#include "diagnostic.hpp"
#include "host_policy.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "value.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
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
inline constexpr const char* kRequire = "__ccamr.package.require";
inline constexpr std::string_view kDefaultPath = "./?.lua;./?/init.lua";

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
    const auto& roots = state.capabilities().read_roots;
    return !roots.empty() && ::ccamr::stdlib::detail::under_any(roots, path);
}

inline bool regular_file(const std::string& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(std::filesystem::path(path), error);
}

struct SourceFile {
    std::string source;
    std::string error;
    bool too_large = false;
};

/// Caller checks the appropriate capability and read roots before calling.
/// Stream at most cap bytes plus a one-byte probe for files that grow or
/// whose length is not known in advance.
inline SourceFile read_source_file(const std::string& path, std::size_t cap) {
    if (!regular_file(path)) return {{}, "cannot open " + path};
    std::ifstream in(path, std::ios::binary);
    if (!in) return {{}, "cannot open " + path};
    std::string source;
    std::array<char, 4096> buffer{};
    while (source.size() < cap) {
        const auto count = static_cast<std::streamsize>(
            std::min(buffer.size(), cap - source.size()));
        in.read(buffer.data(), count);
        source.append(buffer.data(), static_cast<std::size_t>(in.gcount()));
        if (in.bad()) return {{}, "cannot read " + path};
        if (in.eof()) return {std::move(source), {}};
        if (!in) return {{}, "cannot read " + path};
    }
    if (in.peek() != std::char_traits<char>::eof())
        return {{}, "source exceeds byte limit: " + path, true};
    if (in.bad()) return {{}, "cannot read " + path};
    return {std::move(source), {}};
}

inline bool substitute(std::string_view text, std::string_view marker, std::string_view rep,
                       std::size_t cap, std::string& out) {
    while (!marker.empty()) {
        const auto pos = text.find(marker);
        if (pos == std::string_view::npos) break;
        if (pos > cap - out.size() || rep.size() > cap - out.size() - pos) return false;
        out.append(text.substr(0, pos));
        out.append(rep);
        text.remove_prefix(pos + marker.size());
    }
    if (text.size() > cap - out.size()) return false;
    out.append(text);
    return true;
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
    constexpr std::size_t max_path = 65536;
    std::string converted;
    if (path.size() > max_path || !detail::substitute(name, sep, rep, max_path, converted)) {
        message = "expanded search path exceeds byte limit";
        return false;
    }
    bool within_roots = false;
    std::size_t remaining = max_path;
    // Split the templates before substitution: a ';' in a module name is
    // part of a candidate filename, not a way to introduce another template.
    while (!path.empty()) {
        const auto semi = path.find(';');
        const auto pattern = path.substr(0, semi);
        std::string candidate;
        if (!detail::substitute(pattern, "?", converted, remaining, candidate)) {
            message = "expanded search path exceeds byte limit";
            return false;
        }
        remaining -= candidate.size();
        if (detail::allowed_read(state, candidate)) {
            within_roots = true;
            if (detail::regular_file(candidate) && std::ifstream(candidate, std::ios::binary)) {
                found = std::move(candidate);
                return true;
            }
        }
        if (semi == std::string_view::npos) break;
        path.remove_prefix(semi + 1);
    }
    message = within_roots ? "module '" + std::string(name) + "' not found"
                           : "no candidate under a host-policy read root";
    return false;
}

inline ResultList searchpath_fn(State& state, std::span<const Value> args, Span where) {
    require_modules(state, where, "package.searchpath");
    const std::string name = detail::check_string(args, 0, "searchpath", where);
    const std::string path =
        args.size() > 1 && !args[1].is_nil()
            ? detail::check_string(args, 1, "searchpath", where)
            : detail::registry_string(state, kPathKey, kDefaultPath);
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
    if (const NativeMultiFn* require_chunk = state.find_multi_function(kRequire))
        return (*require_chunk)(state, args, where).to_vector();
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
    const std::string path = detail::registry_string(state, kPathKey, kDefaultPath);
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
    auto file = detail::read_source_file(found, host_max_bytes(state));
    if (file.too_large)
        throw StateError(ErrorKind::limit, where, "require: module source exceeds max_bytes");
    if (!file.error.empty())
        throw Error(where, "require: " + file.error);
    const NativeFn* loader = state.find_function(::ccamr::stdlib::detail::kHostLoad);
    if (loader == nullptr)
        throw StateError(ErrorKind::unsupported, where,
                         "require: chunk loader seam '" +
                             std::string(::ccamr::stdlib::detail::kHostLoad) +
                             "' is not registered; cannot execute module '" + name + "'");
    const std::string chunkname = "@" + found;
    const Value load_args[] = {Value(std::move(file.source)), Value(chunkname), Value("t")};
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

/// Installs package defaults and functions. The VM creates the Lua tables.
inline std::size_t register_library(State& state) {
    if (!state.find_value(kPathKey)) state.register_value(kPathKey, Value(kDefaultPath));
    if (!state.find_value(kCpathKey)) state.register_value(kCpathKey, Value(""));
    state.register_value(kConfigKey, Value("/\n;\n?\n!\n-\n"));
    state.register_value(kSearchersKey, Value("preload\npath\ncpath\n"));
    if (!state.find_value("package.path"))
        state.register_value("package.path", Value(kDefaultPath));
    if (!state.find_value("package.cpath")) state.register_value("package.cpath", Value(""));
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
