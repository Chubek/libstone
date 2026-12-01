#pragma once
/// @file stdlib_functools.hpp
/// @implstring Opt-in functional operations on raw Lua lists. A list has
/// integer keys 1..n; a non-negative integer field `n` overrides raw length,
/// as in `table.pack`. `map`/`filter`/`zip`/`pmap` return packed lists,
/// `apply`/`call`/`identity` forward every result, and the folds take the first
/// result of each step. Every callback runs through the VM call seam
/// (`__ccamr.native.call`); without a VM the call raises an explicit
/// `unsupported` instead of silently returning nothing. `compose`, `partial`,
/// `curry` and `const` cannot fabricate a Lua closure from a pure library, so
/// they return a **callable table**: a table whose `__call` is the registered
/// `functools.call` trampoline, with the recipe in fields. `type()` therefore
/// reports `table`, not `function` -- a documented deviation. `pmap` and
/// `pmap_unordered` use the optional `__ccamr.csp.parallel_map` multi seam
/// (owned by the `csp` library) with the frozen contract
/// `(fn, list, workers, ordered) -> packed list`; when that seam is absent they
/// run the same mapping sequentially and the result is exactly `map`'s. Real
/// concurrency is therefore the `csp` library's decision -- this header never
/// touches one `State` from two threads. In particular, mapping a Lua `fn` is
/// **concurrent, not truly parallel**: one shared state/GC cannot be entered
/// from two OS threads, so `csp` runs isolated-state workers or cooperative
/// fibers, and even `pmap_unordered` cannot promise completion order under that
/// model. Both variants are order-preserving on the sequential fallback path.
/// Work is bounded by `Limits::instructions` (one tick per element) and by
/// `Limits::stack` for forwarded argument lists.
#include "gc.hpp"
#include "object.hpp"
#include "state.hpp"
#include "stdlib_table.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib::functools {

/// One Lua call's full result list.
using ResultList = std::vector<Value>;

namespace detail {

namespace lua = ccamr::stdlib::detail;

/// The single-value/multi-result trampoline installed as `functools.call` and
/// used as `__call` by every callable table this library returns.
inline constexpr const char* kCallName = "functools.call";
/// Recipe fields of a callable table. They are plain string keys so a Lua
/// program can inspect (and deliberately forge) a callable; `functools.call`
/// validates the recipe before using it.
inline constexpr const char* kKindField = "__ccamr_functools_kind";
inline constexpr const char* kFnField = "fn";
inline constexpr const char* kArgsField = "args";
inline constexpr const char* kFnsField = "fns";
inline constexpr const char* kArityField = "arity";
inline constexpr const char* kValueField = "value";

/// Contract with the `csp` library: a multi-result seam
/// `(fn, list, workers, ordered) -> exactly one packed list` that applies `fn`
/// to each element of `list` in isolated states/fibers and collects the first
/// result. `ordered` selects input order versus completion order. The seam must
/// bound each worker by its own instruction/stack limits and propagate the first
/// error. It is optional: without it `pmap` is sequential. Because a shared
/// `State`/GC cannot be entered by two OS threads, an implementation that calls
/// a Lua `fn` runs cooperatively (concurrent, not truly parallel); that is
/// acceptable and invisible to this caller.
inline constexpr const char* kParallelMapSeam = "__ccamr.csp.parallel_map";

inline GcHeap& require_heap(State& state, std::string_view name, Span where) {
    if (GcHeap* heap = state.gc_heap()) return *heap;
    lua::unsupported(where, name, "this State has no attached VM heap");
}

/// One instruction of budget per visited element, when the VM offers the tick
/// seam (it does not exist in a bare `State`).
inline void tick(State& state, Span where) {
    if (const NativeFn* charge = state.find_function("__ccamr.native.tick"))
        (void)(*charge)(state, std::span<const Value>(), where);
}

inline Value first(ValueList results) {
    if (results.empty()) return {};
    return results.front();
}

/// Lua argument #index+1 must be a list table.
inline const Value& check_list_arg(std::span<const Value> args, std::size_t index,
                                   std::string_view name, Span where) {
    const Value& list = lua::arg(args, index);
    if (std::string_view(list.type()) != "table")
        lua::type_error(where, name, index + 1, "table", lua::arg_type(args, index));
    return list;
}

/// Lua argument #index+1 must be a function value.
inline const Value& check_function_arg(std::span<const Value> args, std::size_t index,
                                       std::string_view name, Span where) {
    const Value& fn = lua::arg(args, index);
    if (!is_function(fn))
        lua::type_error(where, name, index + 1, "function", lua::arg_type(args, index));
    return fn;
}

/// Length of a list table: field `n` when it is a non-negative integer,
/// otherwise the raw length. Bounded by the state's instruction budget and by
/// the multi-result cap so no helper can walk an unbounded table.
inline std::int64_t list_length(State& state, const Value& list, std::string_view name,
                                Span where) {
    const Value explicit_length = lua::table_get(state, list, Value("n"), where);
    std::int64_t length;
    if (explicit_length.is_nil()) {
        length = lua::table_len(state, list, where);
    } else {
        const auto* count = explicit_length.as_integer();
        if (count == nullptr || *count < 0)
            lua::runtime_error(where, std::string(name) +
                                          ": list field 'n' must be a non-negative integer");
        length = *count;
    }
    if (static_cast<std::uint64_t>(length) > state.limits().instructions ||
        static_cast<std::uint64_t>(length) > ValueList::max_results)
        raise(ErrorKind::limit, where, std::string(name) + ": list length exceeds limit");
    return length;
}

/// Build a packed `{n = size, ...}` list. The input values are rooted for the
/// duration of the allocation.
inline Value pack_list(State& state, std::span<const Value> values, std::string_view name,
                       Span where) {
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope roots(heap, values.data(), values.size());
    GcRoot out(heap, lua::table_new(state, where));
    for (std::size_t i = 0; i < values.size(); ++i)
        lua::table_set_int(state, out.value(), static_cast<std::int64_t>(i + 1), values[i],
                           where);
    lua::table_set(state, out.value(), Value("n"),
                   Value(static_cast<std::int64_t>(values.size())), where);
    return out.value();
}

/// Call a Lua function through the VM seam with the argument buffer rooted.
inline ValueList call_with_roots(State& state, GcHeap& heap, const Value& fn,
                                 std::span<const Value> args, Span where) {
    GcRoot fn_root(heap, fn);
    GcRootScope roots(heap, args.data(), args.size());
    return native_seams::call_value(state, fn_root.value(), args, where);
}

/// Account for the temporary argument/item buffer as well as the heap tables.
/// Strings are self-owning Values, so storing one in this buffer copies bytes.
class ListBuffer {
public:
    ListBuffer(State& state, std::int64_t count, Span where) : account_(state.account()) {
        charge(static_cast<std::size_t>(count) * sizeof(Value), where);
        try {
            values_.reserve(static_cast<std::size_t>(count));
        } catch (...) {
            account_.release(bytes_);
            throw;
        }
    }

    ListBuffer(const ListBuffer&) = delete;
    ListBuffer& operator=(const ListBuffer&) = delete;
    ~ListBuffer() { account_.release(bytes_); }

    void read(State& state, const Value& table, std::int64_t count, Span where) {
        for (std::int64_t index = 1; index <= count; ++index) {
            tick(state, where);
            Value item = lua::table_get_int(state, table, index, where);
            if (const auto* string = item.as_string()) charge(string->size(), where);
            values_.push_back(std::move(item));
        }
    }

    std::span<const Value> values() const { return {values_.data(), values_.size()}; }

private:
    void charge(std::size_t bytes, Span where) {
        if (bytes == 0) return;
        account_.charge(bytes, where);
        bytes_ += bytes;
    }

    AllocationAccount& account_;
    std::size_t bytes_ = 0;
    std::vector<Value> values_;
};

// --- sequential mapping ----------------------------------------------------

/// `map`/`filter`/`pmap` fallback share this loop. `filtering` keeps the input
/// element when the predicate result is truthy.
inline Value map_like(State& state, std::string_view name, const Value& fn, const Value& list,
                      std::int64_t count, bool filtering, Span where) {
    GcHeap& heap = require_heap(state, name, where);
    GcRoot fn_root(heap, fn);
    GcRoot list_root(heap, list);
    GcRoot output(heap, lua::table_new(state, where));
    std::int64_t output_count = 0;
    for (std::int64_t index = 1; index <= count; ++index) {
        tick(state, where);
        // Read each element when visited: a callback may mutate the input table
        // and run GC before returning.
        GcRoot item(heap, lua::table_get_int(state, list_root.value(), index, where));
        const std::span<const Value> one(&item.value(), 1);
        GcRoot result(heap, first(call_with_roots(state, heap, fn_root.value(), one, where)));
        if (!filtering || result.value().truthy())
            lua::table_set_int(state, output.value(), ++output_count,
                               filtering ? item.value() : result.value(), where);
    }
    lua::table_set(state, output.value(), Value("n"), Value(output_count), where);
    return output.value();
}

// --- Lua entry points ------------------------------------------------------

inline ResultList map_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.map";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    return {map_like(state, name, fn, list, count, false, where)};
}

inline ResultList filter_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.filter";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    return {map_like(state, name, fn, list, count, true, where)};
}

inline ResultList apply_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.apply";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    if (static_cast<std::uint64_t>(count) > state.limits().stack)
        raise(ErrorKind::limit, where,
              "functools.apply: argument count exceeds the stack limit");
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope arg_roots(heap, args.data(), args.size());
    ListBuffer buffer(state, count, where);
    buffer.read(state, list, count, where);
    const std::span<const Value> values = buffer.values();
    GcRootScope roots(heap, values.data(), values.size());
    return native_seams::call_value(state, fn, values, where).to_vector();
}

/// Shared fold: `unseeded` starts from element 1 and visits the rest.
inline ResultList fold(State& state, std::string_view name, const Value& fn, const Value& list,
                       std::int64_t count, bool right, bool unseeded, const Value& initial,
                       Span where) {
    GcHeap& heap = require_heap(state, name, where);
    GcRoot fn_root(heap, fn);
    GcRoot list_root(heap, list);
    GcRoot accumulator(heap, unseeded ? lua::table_get_int(state, list_root.value(), 1, where)
                                      : initial);
    std::array<Value, 2> step{};
    GcRootScope step_roots(heap, step.data(), step.size());
    for (std::int64_t offset = unseeded ? 1 : 0; offset < count; ++offset) {
        tick(state, where);
        const std::int64_t index = right ? count - offset : offset + 1;
        step[right ? 0 : 1] = lua::table_get_int(state, list_root.value(), index, where);
        step[right ? 1 : 0] = accumulator.value();
        GcRoot result(heap, first(call_with_roots(
                                    state, heap, fn_root.value(),
                                    std::span<const Value>(step.data(), step.size()), where)));
        accumulator.set(result.value());
    }
    return {accumulator.value()};
}

inline ResultList lfold_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.lfold";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    if (args.size() < 3) lua::arg_error(where, name, 3, "initial value required");
    return fold(state, name, fn, list, count, false, false, args[2], where);
}

inline ResultList rfold_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.rfold";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    if (args.size() < 3) lua::arg_error(where, name, 3, "initial value required");
    return fold(state, name, fn, list, count, true, false, args[2], where);
}

inline ResultList reduce_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.reduce";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    const bool unseeded = args.size() < 3;
    if (unseeded && count == 0)
        lua::arg_error(where, name, 2, "empty list requires an initial value");
    return fold(state, name, fn, list, count, false, unseeded, lua::arg(args, 2), where);
}

inline ResultList zip_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.zip";
    if (args.empty()) lua::arg_error(where, name, 1, "at least one list is required");
    std::int64_t shortest = -1;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Value& list = check_list_arg(args, i, name, where);
        const std::int64_t length = list_length(state, list, name, where);
        if (shortest < 0 || length < shortest) shortest = length;
    }
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope arg_roots(heap, args.data(), args.size());
    GcRoot outer(heap, lua::table_new(state, where));
    for (std::int64_t row = 1; row <= shortest; ++row) {
        tick(state, where);
        GcRoot inner(heap, lua::table_new(state, where));
        for (std::size_t column = 0; column < args.size(); ++column) {
            GcRoot item(heap, lua::table_get_int(state, args[column], row, where));
            lua::table_set_int(state, inner.value(), static_cast<std::int64_t>(column + 1),
                               item.value(), where);
        }
        lua::table_set(state, inner.value(), Value("n"),
                       Value(static_cast<std::int64_t>(args.size())), where);
        lua::table_set_int(state, outer.value(), row, inner.value(), where);
    }
    lua::table_set(state, outer.value(), Value("n"), Value(shortest), where);
    return {outer.value()};
}

/// Call `fn(element, index)` for every element and discard the results.
inline ResultList each_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.each";
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    GcHeap& heap = require_heap(state, name, where);
    GcRoot fn_root(heap, fn);
    GcRoot list_root(heap, list);
    std::array<Value, 2> step{};
    GcRootScope step_roots(heap, step.data(), step.size());
    for (std::int64_t index = 1; index <= count; ++index) {
        tick(state, where);
        step[0] = lua::table_get_int(state, list_root.value(), index, where);
        step[1] = Value(index);
        (void)call_with_roots(state, heap, fn_root.value(),
                              std::span<const Value>(step.data(), step.size()), where);
    }
    return {};
}

/// `identity(...)` returns its arguments unchanged (all of them).
inline ResultList identity_fn(State& state, std::span<const Value> args, Span where) {
    (void)state;
    (void)where;
    return ResultList(args.begin(), args.end());
}

// --- callable tables -------------------------------------------------------

/// The `functools.call` function value, resolved through the attached globals
/// table. A pure library cannot fabricate a function value, so the trampoline
/// must already be installed by `register_library`.
inline Value trampoline(State& state, Span where) {
    if (!lua::table_seam_present(state))
        lua::unsupported(where, "functools",
                         "callable values need table storage (register the __ccamr.table.* seam)");
    const Value globals = state.globals();
    if (std::string_view(globals.type()) != "table")
        lua::unsupported(where, "functools",
                         "callable values need the attached globals table (run inside a VM)");
    const Value ns = lua::table_get(state, globals, Value("functools"), where);
    if (std::string_view(ns.type()) != "table")
        lua::unsupported(where, "functools",
                         "the functools namespace is not installed in this State");
    const Value fn = lua::table_get(state, ns, Value("call"), where);
    if (!is_function(fn))
        lua::unsupported(where, "functools",
                         "functools.call is not a function in this State");
    return fn;
}

/// Create an empty callable table of `kind`, with `__call = functools.call`.
inline Value make_callable(State& state, std::string_view kind, Span where) {
    GcHeap& heap = require_heap(state, "functools", where);
    if (lua::seam(state, native_seams::kMetaSet) == nullptr)
        lua::unsupported(where, "functools",
                         "callable values need the metatable seam (__ccamr.metamethod.set)");
    GcRoot fn(heap, trampoline(state, where));
    GcRoot object(heap, lua::table_new(state, where));
    lua::table_set(state, object.value(), Value(kKindField), Value(kind), where);
    GcRoot metatable(heap, lua::table_new(state, where));
    lua::table_set(state, metatable.value(), Value("__call"), fn.value(), where);
    if (!native_seams::set_metatable(state, object.value(), metatable.value(), where))
        lua::unsupported(where, "functools",
                         "callable values need the metatable seam (__ccamr.metamethod.set)");
    return object.value();
}

/// `functools.call(callable, ...)`: the trampoline behind `__call`.
inline ResultList call_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.call";
    const Value& self = lua::arg(args, 0);
    if (std::string_view(self.type()) != "table")
        lua::type_error(where, name, 1, "table", lua::arg_type(args, 0));
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope self_roots(heap, args.data(), args.size());
    const Value kind_value = lua::table_get(state, self, Value(kKindField), where);
    const std::string* kind = kind_value.as_string();
    if (kind == nullptr) lua::arg_error(where, name, 1, "not a functools callable");
    const std::span<const Value> extra =
        args.size() > 1 ? std::span<const Value>(args.data() + 1, args.size() - 1)
                        : std::span<const Value>();

    if (*kind == "partial") {
        GcRoot fn(heap, lua::table_get(state, self, Value(kFnField), where));
        if (!is_function(fn.value()))
            lua::arg_error(where, name, 1, "callable has no function");
        GcRoot captured(heap, lua::table_get(state, self, Value(kArgsField), where));
        const std::int64_t count = list_length(state, captured.value(), name, where);
        if (static_cast<std::uint64_t>(count) + extra.size() > state.limits().stack)
            raise(ErrorKind::limit, where,
                  "functools.call: argument count exceeds the stack limit");
        std::vector<Value> combined;
        combined.reserve(static_cast<std::size_t>(count) + extra.size());
        for (std::int64_t index = 1; index <= count; ++index)
            combined.push_back(lua::table_get_int(state, captured.value(), index, where));
        for (const Value& value : extra) combined.push_back(value);
        return call_with_roots(state, heap, fn.value(), combined, where).to_vector();
    }

    if (*kind == "compose") {
        GcRoot fns(heap, lua::table_get(state, self, Value(kFnsField), where));
        const std::int64_t count = list_length(state, fns.value(), name, where);
        if (count == 0) lua::arg_error(where, name, 1, "compose callable has no functions");
        std::vector<Value> current(extra.begin(), extra.end());
        for (std::int64_t index = count; index >= 1; --index) {
            GcRoot fn(heap, lua::table_get_int(state, fns.value(), index, where));
            if (!is_function(fn.value()))
                lua::arg_error(where, name, 1, "compose callable has a non-function");
            ValueList produced;
            {
                GcRootScope roots(heap, current);
                produced = native_seams::call_value(
                    state, fn.value(),
                    std::span<const Value>(current.data(), current.size()), where);
            }
            current.assign(produced.begin(), produced.end());
        }
        return current;
    }

    if (*kind == "curry") {
        GcRoot fn(heap, lua::table_get(state, self, Value(kFnField), where));
        if (!is_function(fn.value()))
            lua::arg_error(where, name, 1, "curry callable has no function");
        const Value arity_value = lua::table_get(state, self, Value(kArityField), where);
        const std::int64_t* arity = arity_value.as_integer();
        if (arity == nullptr || *arity < 1)
            lua::arg_error(where, name, 1, "curry callable has no arity");
        GcRoot captured(heap, lua::table_get(state, self, Value(kArgsField), where));
        const std::int64_t count = list_length(state, captured.value(), name, where);
        if (static_cast<std::uint64_t>(count) + extra.size() > state.limits().stack)
            raise(ErrorKind::limit, where,
                  "functools.call: argument count exceeds the stack limit");
        std::vector<Value> combined;
        combined.reserve(static_cast<std::size_t>(count) + extra.size());
        for (std::int64_t index = 1; index <= count; ++index)
            combined.push_back(lua::table_get_int(state, captured.value(), index, where));
        for (const Value& value : extra) combined.push_back(value);
        if (static_cast<std::int64_t>(combined.size()) >= *arity)
            return call_with_roots(state, heap, fn.value(), combined, where).to_vector();
        GcRoot next(heap, make_callable(state, "curry", where));
        lua::table_set(state, next.value(), Value(kFnField), fn.value(), where);
        lua::table_set(state, next.value(), Value(kArityField), Value(*arity), where);
        GcRoot packed(heap, pack_list(state, combined, name, where));
        lua::table_set(state, next.value(), Value(kArgsField), packed.value(), where);
        return {next.value()};
    }

    if (*kind == "const") {
        return {lua::table_get(state, self, Value(kValueField), where)};
    }

    lua::arg_error(where, name, 1, "unknown functools callable kind");
}

inline ResultList partial_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.partial";
    const Value& fn = check_function_arg(args, 0, name, where);
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope arg_roots(heap, args.data(), args.size());
    GcRoot callable(heap, make_callable(state, "partial", where));
    lua::table_set(state, callable.value(), Value(kFnField), fn, where);
    const std::span<const Value> captured =
        args.size() > 1 ? std::span<const Value>(args.data() + 1, args.size() - 1)
                        : std::span<const Value>();
    GcRoot packed(heap, pack_list(state, captured, name, where));
    lua::table_set(state, callable.value(), Value(kArgsField), packed.value(), where);
    return {callable.value()};
}

inline ResultList compose_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.compose";
    if (args.empty()) lua::arg_error(where, name, 1, "at least one function is required");
    for (std::size_t i = 0; i < args.size(); ++i) check_function_arg(args, i, name, where);
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope arg_roots(heap, args.data(), args.size());
    GcRoot callable(heap, make_callable(state, "compose", where));
    GcRoot packed(heap, pack_list(state, args, name, where));
    lua::table_set(state, callable.value(), Value(kFnsField), packed.value(), where);
    return {callable.value()};
}

inline ResultList curry_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.curry";
    const Value& fn = check_function_arg(args, 0, name, where);
    const std::int64_t arity = lua::opt_integer(args, 1, name, 0, where);
    if (args.size() < 2 || arity < 1)
        lua::arg_error(where, name, 2, "arity must be a positive integer");
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope arg_roots(heap, args.data(), args.size());
    GcRoot callable(heap, make_callable(state, "curry", where));
    lua::table_set(state, callable.value(), Value(kFnField), fn, where);
    lua::table_set(state, callable.value(), Value(kArityField), Value(arity), where);
    GcRoot packed(heap, pack_list(state, std::span<const Value>(), name, where));
    lua::table_set(state, callable.value(), Value(kArgsField), packed.value(), where);
    return {callable.value()};
}

inline ResultList const_fn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "functools.const";
    GcHeap& heap = require_heap(state, name, where);
    GcRootScope arg_roots(heap, args.data(), args.size());
    GcRoot callable(heap, make_callable(state, "const", where));
    lua::table_set(state, callable.value(), Value(kValueField), lua::arg(args, 0), where);
    return {callable.value()};
}

// --- parallel variants -----------------------------------------------------

/// `pmap`/`pmap_unordered`: forwards `(fn, list, workers, ordered)` to the csp
/// seam verbatim (arity frozen) and returns the single packed list it produced.
/// Without the seam the mapping is sequential, exactly `map`, and `ordered`
/// cannot be observed.
inline ResultList parallel_map(State& state, std::span<const Value> args, std::string_view name,
                               bool ordered, Span where) {
    const Value& fn = check_function_arg(args, 0, name, where);
    const Value& list = check_list_arg(args, 1, name, where);
    const std::int64_t count = list_length(state, list, name, where);
    const std::int64_t workers = lua::opt_integer(args, 2, name, 0, where);
    if (workers < 0) lua::arg_error(where, name, 3, "worker count must be non-negative");
    if (const NativeMultiFn* seam = state.find_multi_function(kParallelMapSeam)) {
        GcHeap& heap = require_heap(state, name, where);
        GcRootScope arg_roots(heap, args.data(), args.size());
        const std::array<Value, 4> forwarded{{fn, list, Value(workers), Value(ordered)}};
        GcRootScope forwarded_roots(heap, forwarded.data(), forwarded.size());
        const ValueList produced =
            (*seam)(state, std::span<const Value>(forwarded.data(), forwarded.size()), where);
        if (produced.size() != 1 || std::string_view(produced[0].type()) != "table")
            lua::runtime_error(where, std::string(name) +
                                          ": the parallel seam must return one packed list");
        return {produced[0]};
    }
    return {map_like(state, name, fn, list, count, false, where)};
}

inline ResultList pmap_fn(State& state, std::span<const Value> args, Span where) {
    return parallel_map(state, args, "functools.pmap", true, where);
}

inline ResultList pmap_unordered_fn(State& state, std::span<const Value> args, Span where) {
    return parallel_map(state, args, "functools.pmap_unordered", false, where);
}

struct Entry {
    std::string_view name;
    ResultList (*fn)(State&, std::span<const Value>, Span);
};

inline constexpr Entry kEntries[] = {
    {"functools.map", &map_fn},
    {"functools.apply", &apply_fn},
    {"functools.lfold", &lfold_fn},
    {"functools.rfold", &rfold_fn},
    {"functools.filter", &filter_fn},
    {"functools.reduce", &reduce_fn},
    {"functools.zip", &zip_fn},
    {"functools.compose", &compose_fn},
    {"functools.partial", &partial_fn},
    {"functools.identity", &identity_fn},
    {"functools.const", &const_fn},
    {"functools.curry", &curry_fn},
    {"functools.each", &each_fn},
    {"functools.foreach", &each_fn},
    {kCallName, &call_fn},
    {"functools.pmap", &pmap_fn},
    {"functools.pmap_unordered", &pmap_unordered_fn},
};

}  // namespace detail

/// Full result list for one `functools.*` call. Returns false when `name` is
/// not a `functools` function.
inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    for (const auto& entry : detail::kEntries) {
        if (name == entry.name) {
            out = entry.fn(state, args, where);
            return true;
        }
    }
    return false;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kEntries[Index].name, state, args, where, out))
        throw Error(where, "unknown functools function");
    return out.empty() ? Value() : out[0];
}

/// Full-result-list entry: `apply`, `call` and `identity` must deliver every
/// result (Lua adjusts the list at the call site).
template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kEntries[Index].name, state, args, where, out))
        throw Error(where, "unknown functools function");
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

inline constexpr std::size_t kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);
inline constexpr auto kAdapters = make_adapters(std::make_index_sequence<kEntryCount>{});
inline constexpr auto kMultiAdapters =
    make_multi_adapters(std::make_index_sequence<kEntryCount>{});

}  // namespace detail

/// Registers the library in this state; returns the number of new names.
inline std::size_t register_library(State& state) {
    std::size_t added = 0;
    for (std::size_t i = 0; i < detail::kEntryCount; ++i) {
        if (state.register_function(detail::kEntries[i].name, detail::kAdapters[i])) ++added;
        state.register_multi_function(detail::kEntries[i].name, detail::kMultiAdapters[i]);
    }
    return added;
}

}  // namespace ccamr::stdlib::functools
