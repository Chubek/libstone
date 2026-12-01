#pragma once
/// @implstring Lua 5.4's `table` library on top of the object model's raw
/// primitives. Sequence length (`concat`/`insert`/`remove`/`unpack`/`sort`)
/// honours `__len` with Lua's `object length is not an integer` error, falling
/// back to `__ccamr.table.len`. The primitives are discovered per state in the
/// `LibraryRegistry` (`__ccamr.table.new/get/set/len/next`); until an object
/// model registers them every table function raises `ErrorKind::unsupported`
/// instead of pretending. No table layout, hash or GC policy lives here.
#include "stdlib.hpp"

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
    return table_get(state, table, Value(index), where);
}

inline void table_set_int(State& state, const Value& table, std::int64_t index,
                          const Value& value, Span where) {
    table_set(state, table, Value(index), value, where);
}

/// `luaL_len`: integer length, honouring `__len`, raising on a non-integer result.
inline std::int64_t table_sequence_length(State& state, const Value& table, std::string_view fname,
                                          Span where) {
    check_table_arg(state, table, 0, fname, where);
    const Value mm = native_seams::metamethod_field(state, table, "__len", where);
    if (!mm.is_nil()) {
        const std::array<Value, 1> self{{table}};
        const ValueList produced = native_seams::call_value(
            state, mm, std::span<const Value>(self.data(), self.size()), where);
        const Value length = produced.empty() ? Value() : produced[0];
        if (const std::int64_t* i = length.as_integer()) return *i;
        std::int64_t out = 0;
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
    detail::check_table_arg(state, t, 0, f, where);
    const std::string sep = detail::arg(args, 1).is_nil()
                                ? std::string()
                                : detail::check_string(args, 1, f, where);
    const std::int64_t i = detail::opt_integer(args, 2, f, 1, where);
    const std::int64_t j =
        detail::opt_integer(args, 3, f, detail::table_sequence_length(state, t, f, where), where);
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
    detail::check_table_arg(state, t, 0, f, where);
    const std::int64_t n = detail::table_sequence_length(state, t, f, where);
    std::int64_t pos = n + 1;
    const Value* value = nullptr;
    if (args.size() == 2) {
        value = &args[1];
    } else if (args.size() == 3) {
        pos = detail::check_integer(args, 1, f, where);
        if (pos < 1 || pos > n + 1) detail::arg_error(where, f, 2, "position out of bounds");
        value = &args[2];
    } else {
        detail::arg_error(where, f, 1, "wrong number of arguments to 'insert'");
    }
    for (std::int64_t k = n; k >= pos; --k)
        detail::table_set_int(state, t, k + 1, detail::table_get_int(state, t, k, where), where);
    detail::table_set_int(state, t, pos, *value, where);
    return ResultList{};
}

inline ResultList remove_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "remove";
    const Value& t = detail::arg(args, 0);
    detail::check_table_arg(state, t, 0, f, where);
    const std::int64_t size = detail::table_sequence_length(state, t, f, where);
    const std::int64_t pos = detail::opt_integer(args, 1, f, size, where);
    if (pos != size && (pos < 1 || pos > size + 1))
        detail::arg_error(where, f, 2, "position out of bounds");
    Value removed = detail::table_get_int(state, t, pos, where);
    for (std::int64_t k = pos; k < size; ++k)
        detail::table_set_int(state, t, k, detail::table_get_int(state, t, k + 1, where), where);
    detail::table_set_int(state, t, size, Value(), where);
    return one(std::move(removed));
}

inline ResultList move_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "move";
    const Value& a1 = detail::arg(args, 0);
    detail::check_table_arg(state, a1, 0, f, where);
    const std::int64_t from = detail::check_integer(args, 1, f, where);
    const std::int64_t to = detail::check_integer(args, 2, f, where);
    const std::int64_t target = detail::check_integer(args, 3, f, where);
    Value a2 = a1;
    if (args.size() > 4 && !args[4].is_nil()) {
        a2 = args[4];
        detail::check_table_arg(state, a2, 4, f, where);
    }
    if (to >= from) {  // non-empty range
        const std::uint64_t count = unsigned_bits(to) - unsigned_bits(from);
        constexpr auto max_integer = std::numeric_limits<std::int64_t>::max();
        if (count >= static_cast<std::uint64_t>(max_integer))
            detail::arg_error(where, f, 3, "too many elements to move");
        if (target > max_integer - static_cast<std::int64_t>(count))
            detail::arg_error(where, f, 4, "destination wrap around");
        if (count >= state.limits().instructions)
            throw StateError(ErrorKind::limit, where, "table.move: element count exceeds Limits::instructions");
        const bool same = raw_equal(a1, a2);
        if (same && target > from && target <= to) {
            for (std::int64_t step = count + 1; step > 0; --step) {
                const std::int64_t k = from + (step - 1);
                detail::table_set_int(state, a2, target + (step - 1),
                                      detail::table_get_int(state, a1, k, where), where);
            }
        } else {
            for (std::int64_t k = 0; k <= static_cast<std::int64_t>(count); ++k)
                detail::table_set_int(state, a2, target + k,
                                      detail::table_get_int(state, a1, from + k, where), where);
        }
    }
    return one(std::move(a2));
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
    detail::check_table_arg(state, t, 0, f, where);
    const std::int64_t i = detail::opt_integer(args, 1, f, 1, where);
    const std::int64_t j =
        detail::opt_integer(args, 2, f, detail::table_sequence_length(state, t, f, where), where);
    if (i > j) return ResultList{};
    constexpr std::uint64_t max_results = 1000000;
    const std::uint64_t distance = unsigned_bits(j) - unsigned_bits(i);
    if (distance >= max_results)
        detail::runtime_error(where, "too many results to unpack");
    const std::int64_t count = static_cast<std::int64_t>(distance + 1);
    ResultList out;
    out.reserve(static_cast<std::size_t>(count));
    for (std::int64_t offset = 0; offset < count; ++offset)
        out.push_back(detail::table_get_int(state, t, i + offset, where));
    return out;
}

/// Sorts the 1..n sequence in place. With no comparator the deterministic
/// insertion sort uses the ordinary value order (stable for equal elements).
/// A comparator is called through the VM call seam; its first result is
/// tested for truthiness, and its errors propagate unchanged.
inline ResultList sort_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "table.sort";
    const Value& t = detail::arg(args, 0);
    detail::check_table_arg(state, t, 0, f, where);
    const std::int64_t n = detail::table_sequence_length(state, t, f, where);
    if (n <= 1) return ResultList{};
    const bool has_comparator = args.size() > 1 && !args[1].is_nil();
    Value comparator{};
    if (has_comparator) {
        comparator = args[1];
        if (std::string_view(comparator.type()) != "function")
            detail::arg_error(where, f, 2,
                              "function expected, got " + std::string(comparator.type()));
    }
    auto less = [&](const Value& a, const Value& b) -> bool {
        if (!has_comparator) return value_less(a, b, where);
        const std::array<Value, 2> call_args{{a, b}};
        const ValueList verdict = native_seams::call_value(
            state, comparator,
            std::span<const Value>(call_args.data(), call_args.size()), where);
        return !verdict.empty() && verdict[0].truthy();
    };
    for (std::int64_t i = 2; i <= n; ++i) {
        const Value key = detail::table_get_int(state, t, i, where);
        std::int64_t j = i - 1;
        while (j >= 1) {
            const Value prev = detail::table_get_int(state, t, j, where);
            if (!less(key, prev)) break;
            detail::table_set_int(state, t, j + 1, prev, where);
            --j;
        }
        detail::table_set_int(state, t, j + 1, key, where);
    }
    return ResultList{};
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
