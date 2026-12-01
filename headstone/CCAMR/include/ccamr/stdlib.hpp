#pragma once
/// @implstring The pure half of the Lua 5.4 standard library: `base`, `math`,
/// `string`, `utf8` and `table`. Every function is implemented once as a
/// `MultiFn` (result list, so captures/gmatch/gsub/unpack/modf are exact),
/// dispatched by its Lua name, and exposed to `State`'s `LibraryRegistry`
/// through `NativeFn` adapters that return the first result. Multi-result
/// callers use `call`; the legacy `invoke` shim keeps the scaffold's
/// `invoke("type", args, where)` callable. Anything that needs a host (print
/// sink, dynamic `load`, table storage) is reached through a documented
/// per-state registry seam and raises an explicit `Error` when absent.
#include "diagnostic.hpp"
#include "number.hpp"
#include "state.hpp"
#include "value.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib {

/// One Lua call's full result list. Lua functions may return zero or more
/// values; `NativeFn` transports exactly one, so adapters keep the first.
using ResultList = std::vector<Value>;
/// Implementation signature of every standard-library function.
using MultiFn = ResultList (*)(State&, std::span<const Value>, Span);

/// Empty argument placeholder; never mutated.
inline const Value kNil{};

namespace detail {

class ArgumentError : public Error {
public:
    ArgumentError(Span where, std::string_view fname, std::size_t index, std::string why,
                  std::string_view expected_type = {})
        : Error(where, format(fname, index, why, false)), index_(index),
          why_(std::move(why)), expected_type_(expected_type) {}

    std::size_t index() const noexcept { return index_; }
    bool is_type_error() const noexcept { return !expected_type_.empty(); }
    std::string at_call(std::string_view name, bool method, std::string_view type_name) const {
        return format(name, index_, type_name.empty() ? why_ :
                      type_message(expected_type_, type_name), method);
    }

    static std::string type_message(std::string_view expected, std::string_view actual) {
        return std::string(expected) + " expected, got " + std::string(actual);
    }

private:
    static std::string format(std::string_view name, std::size_t index, std::string_view why,
                              bool method) {
        const auto detail = " (" + std::string(why) + ")";
        if (method && index == 1) return "calling '" + std::string(name) + "' on bad self" + detail;
        if (method && index != 0) --index;
        return "bad argument #" + std::to_string(index) + " to '" + std::string(name) + "'" + detail;
    }

    std::size_t index_;
    std::string why_;
    std::string expected_type_;
};

[[noreturn]] inline void arg_error(Span where, std::string_view fname, std::size_t index,
                                   std::string_view why) {
    throw ArgumentError(where, fname, index, std::string(why));
}

[[noreturn]] inline void type_error(Span where, std::string_view fname, std::size_t index,
                                    std::string_view expected, std::string_view actual) {
    throw ArgumentError(where, fname, index, ArgumentError::type_message(expected, actual), expected);
}
[[noreturn]] inline void unsupported(Span where, std::string_view what,
                                     std::string_view why) {
    throw StateError(ErrorKind::unsupported, where, std::string(what) + ": " + std::string(why));
}
[[noreturn]] inline void runtime_error(Span where, std::string what) {
    throw Error(where, std::move(what));
}

inline ResultList one(Value value) { return ResultList{std::move(value)}; }

inline const Value& arg(std::span<const Value> args, std::size_t index) noexcept {
    return index < args.size() ? args[index] : kNil;
}
/// `no value` for an absent argument, otherwise the Lua type name.
inline const char* arg_type(std::span<const Value> args, std::size_t index) noexcept {
    return index < args.size() ? args[index].type() : "no value";
}
inline std::string got(std::span<const Value> args, std::size_t index) {
    return std::string(" got ") + arg_type(args, index);
}

/// Lua's `luaL_checknumber`: numbers and numeric strings are accepted.
inline Number check_number(std::span<const Value> args, std::size_t index,
                           std::string_view fname, Span where) {
    const Value& v = arg(args, index);
    const Number n = value_tonumber(v);
    if (n.is_none())
        type_error(where, fname, index + 1, "number", arg_type(args, index));
    return n;
}
inline double check_float(std::span<const Value> args, std::size_t index,
                          std::string_view fname, Span where) {
    const Number n = check_number(args, index, fname, where);
    return n.is_integer() ? static_cast<double>(n.integer) : n.real;
}
inline std::int64_t check_integer(std::span<const Value> args, std::size_t index,
                                  std::string_view fname, Span where) {
    const Number n = check_number(args, index, fname, where);
    if (n.is_integer()) return n.integer;
    std::int64_t out = 0;
    if (!float_to_integer(n.real, out))
        arg_error(where, fname, index + 1, "number has no integer representation");
    return out;
}
inline std::int64_t opt_integer(std::span<const Value> args, std::size_t index,
                                std::string_view fname, std::int64_t fallback, Span where) {
    if (index >= args.size() || args[index].is_nil()) return fallback;
    return check_integer(args, index, fname, where);
}
/// `luaL_checklstring`: strings pass through, numbers are formatted (5.4).
inline std::string check_string(std::span<const Value> args, std::size_t index,
                                std::string_view fname, Span where) {
    const Value& v = arg(args, index);
    std::string out;
    if (value_tostring(v, out)) {
        if (v.is_nil() || v.is_boolean())
            type_error(where, fname, index + 1, "string", arg_type(args, index));
        return out;
    }
    type_error(where, fname, index + 1, "string", arg_type(args, index));
}
inline bool opt_boolean(std::span<const Value> args, std::size_t index, bool fallback) {
    if (index >= args.size() || args[index].is_nil()) return fallback;
    return args[index].truthy();
}
inline std::int64_t size_as_integer(std::size_t n) { return static_cast<std::int64_t>(n); }

/// Lua's `posrelat`: negative positions count from the end of a sequence.
inline std::int64_t posrelat(std::int64_t pos, std::size_t len) {
    if (pos >= 0) return pos;
    if (0u - static_cast<std::uint64_t>(pos) > len) return 0;
    return static_cast<std::int64_t>(len) + pos + 1;
}

// --- per-state seams -------------------------------------------------------
//
// `State` owns a `LibraryRegistry` of `NativeFn`s. Optional facilities are
// discovered there by these exact names; a missing entry is an explicit
// unsupported error, never a silent stub. Defined in stdlib_table.hpp.
inline constexpr const char* kTableNew = "__ccamr.table.new";
inline constexpr const char* kTableGet = "__ccamr.table.get";
inline constexpr const char* kTableSet = "__ccamr.table.set";
inline constexpr const char* kTableLen = "__ccamr.table.len";
inline constexpr const char* kTableNext = "__ccamr.table.next";
/// Print sink: `(string)`; used by `print`. Optional.
inline constexpr const char* kHostWrite = "__ccamr.host.write";
/// Chunk compiler seam: `(source, chunkname, mode)` -> function value. Optional.
inline constexpr const char* kHostLoad = "__ccamr.host.load";
/// Chunk file compiler seam: `(filename, mode)` -> function value. Optional.
inline constexpr const char* kHostLoadFile = "__ccamr.host.loadfile";

Value table_new(State&, Span);
Value table_get(State&, const Value& table, const Value& key, Span);
void table_set(State&, const Value& table, const Value& key, const Value& value, Span);
std::int64_t table_len(State&, const Value& table, Span);
/// Next key after `key` (nil starts iteration); nil means exhausted.
Value table_next(State&, const Value& table, const Value& key, Span);
bool table_seam_present(const State&);

/// Calls a seam found in the registry; `nullptr` when the seam is absent.
inline const NativeFn* seam(const State& state, const char* name) {
    return state.find_function(name);
}
/// Lua's display conversion (luaL_tolstring), including the VM's metatables.
inline Value display_string(State& state, const Value& value, std::string_view function,
                            Span where) {
    if (const NativeFn* convert = seam(state, native_seams::kMetaTostring)) {
        const Value converted = (*convert)(state, std::span<const Value>(&value, 1), where);
        if (converted.is_string()) return converted;
    }
    std::string text;
    if (value_tostring(value, text)) return Value(std::move(text));
    unsupported(where, function, "formatting a heap object needs the object model (metatables)");
}
inline Value call_seam(State& state, const NativeFn& fn, std::initializer_list<Value> args,
                       Span where) {
    const std::vector<Value> owned(args);
    return fn(state, std::span<const Value>(owned.data(), owned.size()), where);
}
inline void check_table_arg(State& state, const Value& table, std::size_t index,
                            std::string_view fname, Span where) {
    if (std::string_view(table.type()) != "table")
        type_error(where, fname, index + 1, "table", table.type());
    if (!table_seam_present(state))
        unsupported(where, fname,
                    "table storage is not attached to this State (register the "
                    "__ccamr.table.* seam)");
}

}  // namespace detail

// Dispatch entry points; each namespace defines exactly one.
namespace base {
bool dispatch(std::string_view name, State&, std::span<const Value>, Span, ResultList&);
}
namespace math {
bool dispatch(std::string_view name, State&, std::span<const Value>, Span, ResultList&);
}
namespace string {
bool dispatch(std::string_view name, State&, std::span<const Value>, Span, ResultList&);
}
namespace utf8 {
bool dispatch(std::string_view name, State&, std::span<const Value>, Span, ResultList&);
}
namespace table {
bool dispatch(std::string_view name, State&, std::span<const Value>, Span, ResultList&);
}

}  // namespace ccamr::stdlib

// Each library header includes this header for the helpers above and defines
// its own functions, so any subset order is safe.
#include "stdlib_base.hpp"
#include "stdlib_math.hpp"
#include "stdlib_string.hpp"
#include "stdlib_table.hpp"
#include "stdlib_utf8.hpp"

namespace ccamr::stdlib {

namespace detail {

/// Deferred so template instantiation sees every library definition.
template <class = void>
ResultList dispatch_call(State& state, std::string_view name, std::span<const Value> args,
                         Span where) {
    ResultList out;
    if (base::dispatch(name, state, args, where, out)) return out;
    if (math::dispatch(name, state, args, where, out)) return out;
    if (string::dispatch(name, state, args, where, out)) return out;
    if (utf8::dispatch(name, state, args, where, out)) return out;
    if (table::dispatch(name, state, args, where, out)) return out;
    throw Error(where, "unknown standard-library function: " + std::string(name));
}

}  // namespace detail

/// Every implemented function name, in Lua's own naming (`math.abs`, ...).
inline constexpr std::string_view kNames[] = {
    "assert", "collectgarbage", "dofile", "error", "ipairs", "load", "loadfile",
    "next", "pairs", "print", "rawget", "rawlen", "rawset", "rawequal", "select",
    "tonumber", "tostring", "type",
    "math.abs", "math.acos", "math.asin", "math.atan", "math.ceil", "math.cos",
    "math.deg", "math.rad",
    "math.exp", "math.floor", "math.fmod", "math.log", "math.max", "math.min",
    "math.modf", "math.random", "math.randomseed", "math.sin", "math.sqrt",
    "math.tan", "math.tointeger", "math.type", "math.ult",
    "string.byte", "string.char", "string.dump", "string.find", "string.format", "string.gmatch",
    "string.gsub", "string.len", "string.lower", "string.match", "string.pack",
    "string.packsize", "string.rep", "string.reverse", "string.sub", "string.unpack",
    "string.upper",
    "utf8.char", "utf8.codes", "utf8.codepoint", "utf8.len", "utf8.offset",
    "table.concat", "table.insert", "table.move", "table.pack", "table.remove",
    "table.sort", "table.unpack",
};

/// Full result list for one Lua standard-library call.
inline ResultList call(State& state, std::string_view name, std::span<const Value> args,
                       Span where = {}) {
    return detail::dispatch_call<>(state, name, args, where);
}

/// Compatibility shim over dispatch: first result, or nil for zero results.
inline Value invoke(const std::string& name, const std::vector<Value>& args, Span where = {}) {
    State state;
    ResultList results = call(state, name, std::span<const Value>(args.data(), args.size()), where);
    return results.empty() ? Value() : results[0];
}

namespace detail {

template <std::size_t Index>
Value native_adapter(State& state, std::span<const Value> args, Span where) {
    ResultList results = call(state, kNames[Index], args, where);
    return results.empty() ? Value() : results[0];
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_adapters(std::index_sequence<Index...>) {
    return {{&native_adapter<Index>...}};
}

inline constexpr auto kAdapters =
    make_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});

inline constexpr std::size_t name_count = sizeof(kNames) / sizeof(kNames[0]);

}  // namespace detail

/// Registers every function of this library in `state`'s registry, plus the
/// `math` and `_VERSION` values. Returns the number of names registered.
inline std::size_t register_library(State& state) {
    std::size_t added = 0;
    for (std::size_t i = 0; i < detail::name_count; ++i) {
        if (state.register_function(kNames[i], detail::kAdapters[i])) ++added;
    }
    state.register_value("_VERSION", Value("Lua 5.4"));
    state.register_value("math.huge", Value(std::numeric_limits<double>::infinity()));
    state.register_value("math.pi", Value(3.141592653589793238462643383279502884));
    state.register_value("math.maxinteger", Value(std::numeric_limits<std::int64_t>::max()));
    state.register_value("math.mininteger", Value(std::numeric_limits<std::int64_t>::min()));
    // "[\0-\x7F\xC2-\xFD][\x80-\xBF]*" exactly, including its leading NUL.
    static constexpr char kCharPattern[] = "[\0-\x7F\xC2-\xFD][\x80-\xBF]*";
    state.register_value("utf8.charpattern",
                         Value(std::string_view(kCharPattern, sizeof(kCharPattern) - 1)));
    return added;
}

}  // namespace ccamr::stdlib
