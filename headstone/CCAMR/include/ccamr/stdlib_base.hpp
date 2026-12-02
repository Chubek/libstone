#pragma once
/// @implstring Lua 5.4's `base` library, pure half. Value conversion, argument
/// checking, `raw*`, `select` and `tonumber(s, base)` are complete; `next`
/// returns key+value through the result-list API; `print` writes through a
/// per-state host sink. `tostring` and `print` honour `__tostring` with an
/// attached VM, which also supplies verified text chunk loading and execution.
/// `error`/`assert` raise a `LuaError` carrying any Lua value; the VM's
/// protected-call seam (`pcall`/`xpcall`) converts it back to that value and
/// applies `error`'s position level. Such a value survives only to a VM
/// boundary: a plain `State` reports its textual rendering.
/// `pairs` and `ipairs` return a real iterator function value plus its state
/// (and `pairs` honours `__pairs`) by resolving callables through the
/// `__ccamr.native.value` seam; without an attached VM they raise
/// `ErrorKind::unsupported` rather than pretend. `collectgarbage` is routed to
/// the executing collector through the `__ccamr.gc.control` seam;
/// a state without a VM reports its own accounting for "count" and refuses the
/// rest explicitly.
#include "stdlib.hpp"
#include "stdlib_table.hpp"

namespace ccamr::stdlib::base {

using detail::one;

/// Internal full-result dofile entry, separate from the public adapter.
inline constexpr const char* kDofile = "__ccamr.host.dofile";

inline ResultList type_fn(State&, std::span<const Value> args, Span where) {
    if (args.empty()) detail::arg_error(where, "type", 1, "value expected");
    return one(Value(std::string(args[0].type())));
}

inline ResultList tostring_fn(State& state, std::span<const Value> args, Span where) {
    if (args.empty()) detail::arg_error(where, "tostring", 1, "value expected");
    return one(detail::display_string(state, args[0], "tostring", where));
}

inline ResultList tonumber_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "tonumber";
    if (args.empty()) detail::arg_error(where, f, 1, "value expected");
    const Value& v = detail::arg(args, 0);
    if (args.size() <= 1 || args[1].is_nil()) {
        const Number n = value_tonumber(v);
        if (n.is_none()) return one(Value());
        return one(n.is_integer() ? Value(n.integer) : Value(n.real));
    }
    const std::int64_t base = detail::check_integer(args, 1, f, where);
    const std::string* s = v.as_string();
    if (s == nullptr)
        detail::arg_error(where, f, 1,
                          "string expected, got " + std::string(detail::arg_type(args, 0)));
    if (base < 2 || base > 36) detail::arg_error(where, f, 2, "base out of range");
    std::int64_t out = 0;
    if (!str2int_base(*s, static_cast<int>(base), out)) return one(Value());
    return one(Value(out));
}

/// `assert(v, message, ...)`: returns every argument on success; on failure
/// raises the message value itself (Lua's `assert` forwards to `error` with
/// level 1, so a string gets a `source:line: ` prefix at the VM boundary).
inline ResultList assert_fn(State&, std::span<const Value> args, Span where) {
    if (args.empty()) detail::arg_error(where, "assert", 1, "value expected");
    if (!args[0].truthy()) {
        if (args.size() > 1) throw LuaError(where, args[1], 1);
        throw LuaError(where, Value(std::string("assertion failed!")), 1);
    }
    return ResultList(args.begin(), args.end());
}

/// `error(value, level)`: raises `value` untouched. `level <= 0` means no
/// position; positive levels are resolved against the VM frame chain when a
/// protected call converts the error. Only string values receive the
/// `source:line: ` prefix; every other value passes through unchanged.
inline ResultList error_fn(State&, std::span<const Value> args, Span where) {
    const Value value = detail::arg(args, 0);
    std::int64_t level = detail::opt_integer(args, 1, "error", 1, where);
    if (level < 0) level = 0;
    throw LuaError(where, value, level);
}

inline ResultList select_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "select";
    const Value& first = detail::arg(args, 0);
    if (args.empty()) detail::arg_error(where, f, 1, "number expected, got no value");
    if (const std::string* s = first.as_string(); s != nullptr && *s == "#")
        return one(Value(detail::size_as_integer(args.size() - 1)));
    const std::int64_t n = detail::check_integer(args, 0, f, where);
    const std::int64_t count = detail::size_as_integer(args.size() - 1);
    std::int64_t index = n;
    if (index < 0) index = count + index + 1;
    else if (index == 0) detail::arg_error(where, f, 1, "index out of range");
    if (index < 1) detail::arg_error(where, f, 1, "index out of range");
    if (index > count) return ResultList{};
    return ResultList(args.begin() + index, args.end());
}

inline ResultList rawget_fn(State& state, std::span<const Value> args, Span where) {
    const Value& t = detail::arg(args, 0);
    detail::check_table_arg(state, t, 0, "rawget", where);
    if (args.size() < 2) detail::arg_error(where, "rawget", 2, "value expected");
    const Value key = args[1];
    if (key.is_nil()) detail::runtime_error(where, "table index is nil");
    return one(detail::table_get(state, t, key, where));
}

inline ResultList rawset_fn(State& state, std::span<const Value> args, Span where) {
    const Value& t = detail::arg(args, 0);
    detail::check_table_arg(state, t, 0, "rawset", where);
    if (args.size() < 3) detail::arg_error(where, "rawset", 3, "value expected");
    const Value key = args[1];
    if (key.is_nil()) detail::runtime_error(where, "table index is nil");
    detail::table_set(state, t, key, args[2], where);
    return one(t);
}

inline ResultList rawequal_fn(State&, std::span<const Value> args, Span where) {
    if (args.size() < 2) detail::arg_error(where, "rawequal", 2, "value expected");
    return one(Value(raw_equal(args[0], args[1])));
}

inline ResultList rawlen_fn(State& state, std::span<const Value> args, Span where) {
    const Value& v = detail::arg(args, 0);
    if (const std::string* s = v.as_string()) return one(Value(detail::size_as_integer(s->size())));
    if (std::string_view(v.type()) == "table")
        return one(Value(detail::table_len(state, v, where)));
    detail::arg_error(where, "rawlen", 1,
                      "table or string expected, got " + std::string(detail::arg_type(args, 0)));
}

inline ResultList next_fn(State& state, std::span<const Value> args, Span where) {
    const Value& t = detail::arg(args, 0);
    detail::check_table_arg(state, t, 0, "next", where);
    const Value key = detail::arg(args, 1);
    const Value next = detail::table_next(state, t, key, where);
    if (next.is_nil()) return one(Value());
    return ResultList{next, detail::table_get(state, t, next, where)};
}

inline ResultList unsupported_iterator(State&, std::span<const Value>, Span where, const char* name) {
    detail::unsupported(where, name,
                        "an iterator needs a function value and this State has no VM attached");
    return ResultList{};
}

/// `pairs(t)`: honours `__pairs`; otherwise returns `next, t, nil`.
inline ResultList pairs_fn(State& state, std::span<const Value> args, Span where) {
    if (args.empty()) detail::arg_error(where, "pairs", 1, "value expected");
    if (!native_seams::has_callable(state)) native_seams::unsupported(where, "pairs",
                                                                     native_seams::no_vm_iterator);
    const Value object = args[0];
    ValueList meta;
    if (native_seams::metamethod_pairs(state, object, meta, where)) {
        auto values = meta.to_vector();
        values.resize(3);
        return values;
    }
    return ResultList{native_seams::callable(state, native_seams::kIterNext, where), object,
                      Value()};
}

/// `getmetatable(v)`: the raw metatable unless `__metatable` protects it.
inline ResultList getmetatable_fn(State& state, std::span<const Value> args, Span where) {
    if (args.empty()) detail::arg_error(where, "getmetatable", 1, "value expected");
    Value metatable;
    if (!native_seams::get_metatable(state, args[0], metatable, where))
        native_seams::unsupported(
            where, "getmetatable",
            "metatables need an attached VM (__ccamr.metamethod.metatable)");
    return one(std::move(metatable));
}

/// `setmetatable(t, mt)`: tables only, and refused when `__metatable` is set.
inline ResultList setmetatable_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "setmetatable";
    if (args.empty()) detail::arg_error(where, f, 1, "table expected, got no value");
    const Value& table = detail::arg(args, 0);
    detail::check_table_arg(state, table, 0, f, where);
    if (args.size() < 2) detail::arg_error(where, f, 2, "nil or table expected, got no value");
    const Value& metatable = args[1];
    if (!metatable.is_nil() && std::string_view(metatable.type()) != "table")
        detail::arg_error(where, f, 2,
                          "nil or table expected, got " + std::string(detail::arg_type(args, 1)));
    if (!native_seams::metamethod_field(state, table, "__metatable", where).is_nil())
        detail::runtime_error(where, "cannot change a protected metatable");
    if (!native_seams::set_metatable(state, table, metatable, where))
        native_seams::unsupported(where, f,
                                  "metatables need an attached VM (__ccamr.metamethod.set)");
    return one(table);
}

/// Iterator half of `ipairs`: `(t, i) -> i+1, t[i+1]`; no results at the first
/// nil, which is what ends the generic `for`. The read honours `__index`.
inline ResultList ipairs_iter_fn(State& state, std::span<const Value> args, Span where) {
    const Value& object = detail::arg(args, 0);
    const std::int64_t index = wrap_add(detail::check_integer(args, 1, "ipairs", where), 1);
    Value value;
    if (!native_seams::index_read(state, object, Value(index), value, where))
        value = detail::table_get(state, object, Value(index), where);
    if (value.is_nil()) return ResultList{};
    return ResultList{Value(index), value};
}

/// `ipairs(t)`: returns the iterator, the table and the initial index 0.
inline ResultList ipairs_fn(State& state, std::span<const Value> args, Span where) {
    if (args.empty()) detail::arg_error(where, "ipairs", 1, "value expected");
    if (!native_seams::has_callable(state))
        native_seams::unsupported(where, "ipairs", native_seams::no_vm_iterator);
    // `luaL_checkany`: any value is accepted here; a non-table without __index
    // raises "attempt to index" when the iterator actually reads it, as Lua 5.4
    // does.
    return ResultList{native_seams::callable(state, native_seams::kIterIpairs, where), args[0],
                      Value(std::int64_t(0))};
}

inline ResultList print_fn(State& state, std::span<const Value> args, Span where) {
    const NativeFn* sink = detail::seam(state, detail::kHostWrite);
    if (sink == nullptr)
        detail::unsupported(where, "print",
                            "no host write sink is registered (__ccamr.host.write)");
    std::string line;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Value piece = detail::display_string(state, args[i], "print", where);
        if (i != 0) line.push_back('\t');
        line += *piece.as_string();
    }
    line.push_back('\n');
    detail::call_seam(state, *sink, {Value(std::move(line))}, where);
    return ResultList{};
}

inline ResultList collectgarbage_fn(State& state, std::span<const Value> args, Span where) {
    // Lua: no argument (or nil) means `collect`.
    const std::string opt = (args.empty() || args[0].is_nil())
                                ? std::string("collect")
                                : detail::check_string(args, 0, "collectgarbage", where);
    // The VM publishes the collector through the `__ccamr.gc.control` seam.
    // Without a VM there is no collector: report the
    // state's own accounting for "count" and refuse everything else.
    const NativeFn* control = detail::seam(state, native_seams::kGcControl);
    if (control == nullptr) {
        if (opt == "count")
            return one(Value(static_cast<double>(state.account().stats().bytes_in_use) / 1024.0));
        detail::unsupported(where, "collectgarbage",
                            "this State has no attached collector (no running VM); option '" +
                                opt + "' needs one");
    }
    // The normalised option goes first; any extra argument (a `step` hint)
    // follows it, exactly as `gc_control` expects.
    std::vector<Value> forwarded;
    forwarded.reserve(args.size() + 1);
    forwarded.push_back(Value(opt));
    for (std::size_t i = 1; i < args.size(); ++i) forwarded.push_back(args[i]);
    return one((*control)(state, std::span<const Value>(forwarded.data(), forwarded.size()),
                          where));
}

inline ResultList load_fn(State& state, std::span<const Value> args, Span where) {
    const NativeFn* loader = detail::seam(state, detail::kHostLoad);
    if (loader == nullptr) {
        if (const NativeMultiFn* multi = state.find_multi_function(detail::kHostLoad))
            return (*multi)(state, args, where).to_vector();
        detail::unsupported(where, "load",
                            "no chunk compiler is registered (__ccamr.host.load)");
    }
    if (std::string_view(detail::arg(args, 0).type()) != "string")
        detail::unsupported(where, "load",
                            "reader functions need the VM call seam; only string chunks work here");
    std::string name = detail::arg(args, 1).is_nil()
                           ? std::string("=(load)")
                           : detail::check_string(args, 1, "load", where);
    std::string mode = detail::arg(args, 2).is_nil()
                           ? std::string("bt")
                           : detail::check_string(args, 2, "load", where);
    return one(detail::call_seam(state, *loader,
                                 {Value(args[0]), Value(std::move(name)), Value(std::move(mode))},
                                 where));
}

inline ResultList loadfile_fn(State& state, std::span<const Value> args, Span where) {
    const NativeFn* loader = detail::seam(state, detail::kHostLoadFile);
    if (loader == nullptr) {
        if (const NativeMultiFn* multi = state.find_multi_function(detail::kHostLoadFile))
            return (*multi)(state, args, where).to_vector();
        detail::unsupported(where, "loadfile",
                            "no chunk file loader is registered (__ccamr.host.loadfile)");
    }
    std::string mode = detail::arg(args, 1).is_nil()
                           ? std::string("bt")
                           : detail::check_string(args, 1, "loadfile", where);
    return one(detail::call_seam(state, *loader, {detail::arg(args, 0), Value(std::move(mode))},
                                 where));
}

inline ResultList dofile_fn(State& state, std::span<const Value> args, Span where) {
    if (const NativeMultiFn* execute = state.find_multi_function(kDofile))
        return (*execute)(state, args, where).to_vector();
    detail::unsupported(where, "dofile",
                        "loading and calling a chunk needs the VM call seam");
}

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args, Span where,
                     ResultList& out) {
    if (name == "type") { out = type_fn(state, args, where); return true; }
    if (name == "tostring") { out = tostring_fn(state, args, where); return true; }
    if (name == "tonumber") { out = tonumber_fn(state, args, where); return true; }
    if (name == "assert") { out = assert_fn(state, args, where); return true; }
    if (name == "error") { out = error_fn(state, args, where); return true; }
    if (name == "select") { out = select_fn(state, args, where); return true; }
    if (name == "rawget") { out = rawget_fn(state, args, where); return true; }
    if (name == "rawset") { out = rawset_fn(state, args, where); return true; }
    if (name == "rawequal") { out = rawequal_fn(state, args, where); return true; }
    if (name == "rawlen") { out = rawlen_fn(state, args, where); return true; }
    if (name == "next") { out = next_fn(state, args, where); return true; }
    if (name == "pairs") { out = pairs_fn(state, args, where); return true; }
    if (name == "ipairs") { out = ipairs_fn(state, args, where); return true; }
    if (name == "getmetatable") { out = getmetatable_fn(state, args, where); return true; }
    if (name == "setmetatable") { out = setmetatable_fn(state, args, where); return true; }
    if (name == "print") { out = print_fn(state, args, where); return true; }
    if (name == "collectgarbage") { out = collectgarbage_fn(state, args, where); return true; }
    if (name == "load") { out = load_fn(state, args, where); return true; }
    if (name == "loadfile") { out = loadfile_fn(state, args, where); return true; }
    if (name == "dofile") { out = dofile_fn(state, args, where); return true; }
    return false;
}

}  // namespace ccamr::stdlib::base
