#pragma once
/// @implstring Lua 5.4's `table` library on top of the object model's raw
/// primitives. Sequence length (`concat`/`insert`/`remove`/`unpack`/`sort`)
/// honours `__len` with Lua's `object length is not an integer` error, falling
/// back to `__ccamr.table.len`. The primitives are discovered per state in the
/// `LibraryRegistry` (`__ccamr.table.new/get/set/len/next`); until an object
/// model registers them every table function raises `ErrorKind::unsupported`
/// instead of pretending. No table layout, hash or GC policy lives here.
#include "stdlib.hpp"
#include "metamethod.hpp"
#include "gc.hpp"

#include <optional>

namespace ccamr::stdlib {
namespace detail {

inline bool table_seam_present(const State& state) {
    return seam(state, kTableNew) != nullptr && seam(state, kTableGet) != nullptr &&
           seam(state, kTableSet) != nullptr && seam(state, kTableLen) != nullptr &&
           seam(state, kTableNext) != nullptr;
}

inline const NativeFn& require_seam(const State& state, const char* name, std::string_view what,
                                    Span where) {
    const NativeFn* fn = seam(state, name);
    if (fn == nullptr)
        unsupported(where, what,
                    "table storage is not attached to this State (register the "
                    "__ccamr.table.* seam)");
    return *fn;
}

inline Value table_new(State& state, Span where) {
    return call_seam(state, require_seam(state, kTableNew, "table.new", where), {}, where);
}

inline Value table_get(State& state, const Value& table, const Value& key, Span where) {
    return call_seam(state, require_seam(state, kTableGet, "table.get", where), {table, key},
                     where);
}

inline void table_set(State& state, const Value& table, const Value& key, const Value& value,
                      Span where) {
    call_seam(state, require_seam(state, kTableSet, "table.set", where), {table, key, value},
              where);
}

inline std::int64_t table_len(State& state, const Value& table, Span where) {
    const Value length = call_seam(state, require_seam(state, kTableLen, "table.len", where),
                                   {table}, where);
    if (const std::int64_t* i = length.as_integer()) return *i;
    std::int64_t out = 0;
    if (tointeger(length, out)) return out;
    runtime_error(where, "table length primitive did not return an integer");
}

inline Value table_next(State& state, const Value& table, const Value& key, Span where) {
    return call_seam(state, require_seam(state, kTableNext, "table.next", where), {table, key},
                     where);
}

inline Value table_get_int(State& state, const Value& table, std::int64_t index, Span where) {
    if (auto* heap = state.gc_heap(); heap && heap->metamethod_host())
        return metamethod_get(*heap->metamethod_host(), table, Value(index), where);
    return table_get(state, table, Value(index), where);
}

inline void table_set_int(State& state, const Value& table, std::int64_t index,
                          const Value& value, Span where) {
    if (auto* heap = state.gc_heap(); heap && heap->metamethod_host()) {
        GcRoot root(*heap, value);
        metamethod_set(*heap->metamethod_host(), table, Value(index), value, where);
        return;
    }
    table_set(state, table, Value(index), value, where);
}

/// Sequence operations other than unpack require a table or all the
/// corresponding metafields before reading the length.
inline void check_sequence(State& state, const Value& table, std::string_view fname,
                           Span where, bool write = false) {
    auto* heap = state.gc_heap();
    auto* host = heap ? heap->metamethod_host() : nullptr;
    if (!host || metamethod_raw(*host, table, MetaEvent::index).is_nil() ||
        metamethod_raw(*host, table, MetaEvent::len).is_nil() ||
        (write && metamethod_raw(*host, table, MetaEvent::newindex).is_nil()))
        check_table_arg(state, table, 0, fname, where);
}

/// `luaL_len`: integer length, honouring `__len`, raising on a non-integer result.
inline std::int64_t table_sequence_length(State& state, const Value& table, Span where) {
    std::int64_t out = 0;
    if (auto* heap = state.gc_heap(); heap && heap->metamethod_host()) {
        if (tointeger(metamethod_len(*heap->metamethod_host(), table, where), out)) return out;
        runtime_error(where, "object length is not an integer");
    }
    const Value mm = native_seams::metamethod_field(state, table, "__len", where);
    if (!mm.is_nil()) {
        const std::array<Value, 2> self{{table, table}};
        const ValueList produced = native_seams::call_value(
            state, mm, std::span<const Value>(self.data(), self.size()), where);
        const Value length = produced.empty() ? Value() : produced[0];
        if (const std::int64_t* i = length.as_integer()) return *i;
        if (tointeger(length, out)) return out;
        runtime_error(where, "object length is not an integer");
    }
    return table_len(state, table, where);
}

}  // namespace detail

namespace table {

using detail::one;

inline ResultList concat_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "table.concat";
    const Value& t = detail::arg(args, 0);
    detail::check_sequence(state, t, f, where);
    const auto length = detail::table_sequence_length(state, t, where);
    const std::string sep = detail::arg(args, 1).is_nil()
                                ? std::string()
                                : detail::check_string(args, 1, f, where);
    const std::int64_t i = detail::opt_integer(args, 2, f, 1, where);
    const std::int64_t j = detail::opt_integer(args, 3, f, length, where);
    std::string out;
    for (std::int64_t k = i; k <= j;) {
        const Value v = detail::table_get_int(state, t, k, where);
        std::string piece;
        if (!(v.is_number() || v.is_string()) || !value_tostring(v, piece)) {
            detail::runtime_error(where, "invalid value (" + std::string(v.type()) +
                                             ") at index " + std::to_string(k) +
                                             " in table for 'concat'");
        }
        if (k > i) out += sep;
        out += piece;
        if (k == j) break;
        ++k;
    }
    return one(Value(std::move(out)));
}

inline ResultList insert_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "insert";
    const Value& t = detail::arg(args, 0);
    detail::check_sequence(state, t, f, where, true);
    const auto end = wrap_add(detail::table_sequence_length(state, t, where), 1);
    std::int64_t pos = end;
    const Value* value = nullptr;
    if (args.size() == 2) {
        value = &args[1];
    } else if (args.size() == 3) {
        pos = detail::check_integer(args, 1, f, where);
        if (unsigned_bits(pos) - 1 >= unsigned_bits(end)) detail::arg_error(where, f, 2, "position out of bounds");
        value = &args[2];
    } else {
        detail::arg_error(where, f, 1, "wrong number of arguments to 'insert'");
    }
    for (std::int64_t k = end; k > pos; --k)
        detail::table_set_int(state, t, k, detail::table_get_int(state, t, k - 1, where), where);
    detail::table_set_int(state, t, pos, *value, where);
    return ResultList{};
}

inline ResultList remove_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "remove";
    const Value& t = detail::arg(args, 0);
    detail::check_sequence(state, t, f, where, true);
    const std::int64_t size = detail::table_sequence_length(state, t, where);
    const std::int64_t pos = detail::opt_integer(args, 1, f, size, where);
    if (pos != size && unsigned_bits(pos) - 1 > unsigned_bits(size))
        detail::arg_error(where, f, 2, "position out of bounds");
    Value removed = detail::table_get_int(state, t, pos, where);
    std::optional<GcRoot> root;
    if (auto* heap = state.gc_heap()) root.emplace(*heap, removed);
    for (std::int64_t k = pos; k < size; ++k)
        detail::table_set_int(state, t, k, detail::table_get_int(state, t, k + 1, where), where);
    detail::table_set_int(state, t, std::max(pos, size), Value(), where);
    return one(std::move(removed));
}

inline Value move_sequence(State& state, std::span<const Value> args, Span where,
                           MetamethodHost* host) {
    const std::string_view f = "move";
    const Value& a1 = detail::arg(args, 0);
    const std::int64_t from = detail::check_integer(args, 1, f, where);
    const std::int64_t to = detail::check_integer(args, 2, f, where);
    const std::int64_t target = detail::check_integer(args, 3, f, where);
    const std::size_t destination = detail::arg(args, 4).is_nil() ? 0 : 4;
    const Value& a2 = args[destination];
    auto check_access = [&](const Value& value, std::size_t arg, MetaEvent event) {
        if (host && !metamethod_raw(*host, value, event).is_nil()) return;
        detail::check_table_arg(state, value, arg, f, where);
    };
    check_access(a1, 0, MetaEvent::index);
    check_access(a2, destination, MetaEvent::newindex);
    if (to >= from) {  // non-empty range
        const std::uint64_t count = unsigned_bits(to) - unsigned_bits(from);
        constexpr auto max_integer = std::numeric_limits<std::int64_t>::max();
        if (count >= static_cast<std::uint64_t>(max_integer))
            detail::arg_error(where, f, 3, "too many elements to move");
        if (target > max_integer - static_cast<std::int64_t>(count))
            detail::arg_error(where, f, 4, "destination wrap around");
        const bool reverse = target > from && target <= to &&
            (host ? metamethod_equal(*host, a1, a2, where) : raw_equal(a1, a2));
        for (std::uint64_t step = 0; step <= count; ++step) {
            if (step >= state.limits().instructions)
                throw StateError(ErrorKind::limit, where, "table.move: element count exceeds Limits::instructions");
            const auto offset = static_cast<std::int64_t>(reverse ? count - step : step);
            if (host) {
                const Value item = metamethod_get(*host, a1, Value(from + offset), where);
                std::optional<GcRoot> root;
                if (auto* heap = state.gc_heap()) root.emplace(*heap, item);
                metamethod_set(*host, a2, Value(target + offset), item, where);
            } else {
                detail::table_set_int(state, a2, target + offset,
                                      detail::table_get_int(state, a1, from + offset, where), where);
            }
        }
    }
    return a2;
}

inline ResultList move_fn(State& state, std::span<const Value> args, Span where) {
    if (state.gc_heap())
        if (auto* move = state.find_function("__ccamr.table.move"))
            return one((*move)(state, args, where));
    return one(move_sequence(state, args, where, nullptr));
}

inline ResultList pack_fn(State& state, std::span<const Value> args, Span where) {
    const Value packed = detail::table_new(state, where);
    detail::table_set(state, packed, Value("n"), Value(detail::size_as_integer(args.size())), where);
    for (std::size_t i = 0; i < args.size(); ++i)
        detail::table_set_int(state, packed, static_cast<std::int64_t>(i + 1), args[i], where);
    return one(std::move(packed));
}

inline ResultList unpack_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "unpack";
    const Value& t = detail::arg(args, 0);
    const std::int64_t i = detail::opt_integer(args, 1, f, 1, where);
    const std::int64_t j = detail::arg(args, 2).is_nil()
        ? detail::table_sequence_length(state, t, where)
        : detail::check_integer(args, 2, f, where);
    if (i > j) return ResultList{};
    constexpr std::uint64_t max_results = 1000000;
    const std::uint64_t distance = unsigned_bits(j) - unsigned_bits(i);
    if (distance >= max_results)
        detail::runtime_error(where, "too many results to unpack");
    const std::int64_t count = static_cast<std::int64_t>(distance + 1);
    ResultList out(static_cast<std::size_t>(count));
    std::optional<GcRootScope> roots;
    if (auto* heap = state.gc_heap()) roots.emplace(*heap, out);
    for (std::int64_t offset = 0; offset < count; ++offset)
        out[offset] = detail::table_get_int(state, t, i + offset, where);
    return out;
}

/// Sorts the 1..n sequence with the shared stable merge sort.
/// A comparator is called through the VM call seam; its first result is
/// tested for truthiness, and its errors propagate unchanged.
template<class RootValues>
inline void sort_sequence(State& state, std::span<const Value> args, Span where,
                          MetamethodHost* host, RootValues root_values) {
    const std::string_view f = "table.sort";
    const Value& t = detail::arg(args, 0);
    detail::check_sequence(state, t, f, where, true);
    const std::int64_t n = detail::table_sequence_length(state, t, where);
    if (n <= 1) return;
    if (n >= std::numeric_limits<int>::max())
        detail::arg_error(where, f, 1, "array too big");
    if (static_cast<std::uint64_t>(n) > state.limits().instructions)
        throw StateError(ErrorKind::limit, where, "table.sort: element count exceeds Limits::instructions");
    const bool has_comparator = args.size() > 1 && !args[1].is_nil();
    Value comparator{};
    if (has_comparator) {
        comparator = args[1];
        if (std::string_view(comparator.type()) != "function")
            detail::arg_error(where, f, 2,
                              "function expected, got " + std::string(comparator.type()));
    }
    auto less = [&](const Value& a, const Value& b) -> bool {
        if (!has_comparator)
            return host ? metamethod_less(*host, a, b, where) : value_less(a, b, where);
        const std::array<Value, 2> call_args{{a, b}};
        const ValueList verdict = native_seams::call_value(
            state, comparator,
            std::span<const Value>(call_args.data(), call_args.size()), where);
        return !verdict.empty() && verdict[0].truthy();
    };
    // Callbacks can mutate the table and collect; keep the original elements
    // rooted while the merge buffer and the table change beneath them.
    std::vector<Value> original(static_cast<std::size_t>(n));
    [[maybe_unused]] auto roots = root_values(original);
    for (std::int64_t i = 1; i <= n; ++i)
        original[i - 1] = host ? metamethod_get(*host, t, Value(i), where)
                               : detail::table_get_int(state, t, i, where);
    auto sorted = original;
    table_detail::merge_sort_values(sorted, [](const Value& a, const Value& b, void* context) {
        return (*static_cast<decltype(less)*>(context))(a, b);
    }, &less);
    for (std::int64_t i = 1; i <= n; ++i) {
        if (host) metamethod_set(*host, t, Value(i), sorted[i - 1], where);
        else detail::table_set_int(state, t, i, sorted[i - 1], where);
    }
}

inline ResultList sort_fn(State& state, std::span<const Value> args, Span where) {
    const auto* sort = state.gc_heap() ? state.find_function("__ccamr.table.sort") : nullptr;
    if (sort) (*sort)(state, args, where);
    else sort_sequence(state, args, where, nullptr, [](const auto&) { return nullptr; });
    return {};
}

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args, Span where,
                     ResultList& out) {
    if (name == "table.concat") { out = concat_fn(state, args, where); return true; }
    if (name == "table.insert") { out = insert_fn(state, args, where); return true; }
    if (name == "table.remove") { out = remove_fn(state, args, where); return true; }
    if (name == "table.move") { out = move_fn(state, args, where); return true; }
    if (name == "table.pack") { out = pack_fn(state, args, where); return true; }
    if (name == "table.unpack") { out = unpack_fn(state, args, where); return true; }
    if (name == "table.sort") { out = sort_fn(state, args, where); return true; }
    return false;
}

}  // namespace table
}  // namespace ccamr::stdlib
