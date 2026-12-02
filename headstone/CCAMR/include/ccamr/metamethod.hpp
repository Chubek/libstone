#pragma once
/// @file metamethod.hpp
/// @implstring Lua 5.4 metatable and metamethod dispatch as free functions over
/// an abstract MetamethodHost. This header never includes vm.hpp, object.hpp or
/// stdlib.hpp: the host supplies function calls, object-to-table conversion and
/// raw metatable storage. Tables store only an opaque metatable Value; all
/// __index/__newindex chains, operand order rules, comparison fallbacks,
/// __metatable protection and the __close/__gc/__mode hooks live here.
///
/// Every chain is bounded by `metamethod_chain_limit` (Lua's MAXTAGLOOP is
/// 2000). Dispatch uses raw table primitives from table.hpp; no metamethod is
/// consulted twice for the same operation.
#include "table.hpp"

// std::span<const Value> is the frozen host signature. C++17 consumers borrow
// the minimal read-only span shim from state.hpp (which also defines
// CCAMR_SPAN_AVAILABLE); no other dependency of state.hpp is used here.
#include "state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr {

/// Lua's MAXTAGLOOP, used for every __index/__newindex/metamethod chain.
inline constexpr std::size_t metamethod_chain_limit = 2000;

/// Lua metamethod inventory plus the CCAMR `__arrow` extension and hooks
/// called by the VM/GC (__close, __gc, __mode).
enum class MetaEvent {
    index, newindex,
    add, sub, mul, mod, pow, div, idiv,
    band, bor, bxor, shl, shr,
    unm, bnot, concat,
    len, eq, lt, le,
    call, tostring, name, metatable, pairs,
    close, gc, mode, arrow
};

inline const char* metamethod_name(MetaEvent event) noexcept {
    switch (event) {
        case MetaEvent::index: return "__index";
        case MetaEvent::newindex: return "__newindex";
        case MetaEvent::add: return "__add";
        case MetaEvent::sub: return "__sub";
        case MetaEvent::mul: return "__mul";
        case MetaEvent::mod: return "__mod";
        case MetaEvent::pow: return "__pow";
        case MetaEvent::div: return "__div";
        case MetaEvent::idiv: return "__idiv";
        case MetaEvent::band: return "__band";
        case MetaEvent::bor: return "__bor";
        case MetaEvent::bxor: return "__bxor";
        case MetaEvent::shl: return "__shl";
        case MetaEvent::shr: return "__shr";
        case MetaEvent::unm: return "__unm";
        case MetaEvent::bnot: return "__bnot";
        case MetaEvent::concat: return "__concat";
        case MetaEvent::len: return "__len";
        case MetaEvent::eq: return "__eq";
        case MetaEvent::lt: return "__lt";
        case MetaEvent::le: return "__le";
        case MetaEvent::call: return "__call";
        case MetaEvent::tostring: return "__tostring";
        case MetaEvent::name: return "__name";
        case MetaEvent::metatable: return "__metatable";
        case MetaEvent::pairs: return "__pairs";
        case MetaEvent::close: return "__close";
        case MetaEvent::gc: return "__gc";
        case MetaEvent::mode: return "__mode";
        case MetaEvent::arrow: return "__arrow";
    }
    return "__index";
}

/// Map a Lua arithmetic/bitwise operator to its metamethod event.
inline MetaEvent meta_event_for(ArithOp op) noexcept {
    switch (op) {
        case ArithOp::unm: return MetaEvent::unm;
        case ArithOp::add: return MetaEvent::add;
        case ArithOp::sub: return MetaEvent::sub;
        case ArithOp::mul: return MetaEvent::mul;
        case ArithOp::div: return MetaEvent::div;
        case ArithOp::idiv: return MetaEvent::idiv;
        case ArithOp::mod: return MetaEvent::mod;
        case ArithOp::pow: return MetaEvent::pow;
        case ArithOp::bnot: return MetaEvent::bnot;
        case ArithOp::band: return MetaEvent::band;
        case ArithOp::bor: return MetaEvent::bor;
        case ArithOp::bxor: return MetaEvent::bxor;
        case ArithOp::shl: return MetaEvent::shl;
        case ArithOp::shr: return MetaEvent::shr;
    }
    return MetaEvent::add;
}

/// Abstract host seam. `call` is the frozen cross-task entry point; every other
/// virtual is additive and has a default so a host can start with just `call`
/// and `as_table`. Hosts own error policy: `call` may throw `ccamr::Error`.
struct MetamethodHost {
    virtual ~MetamethodHost() = default;

    /// Invoke `fn` with `args`; used for every metamethod call.
    virtual Value call(const Value& fn, std::span<const Value> args, Span where) = 0;
    virtual Value invoke(MetaEvent, const Value& fn, std::span<const Value> args, Span where) {
        return call(fn, args, where);
    }
    virtual bool compare(MetaEvent event, const Value& fn, const Value& a, const Value& b, Span where,
                         bool negate = false) {
        const std::array<Value, 2> args{{a, b}};
        return invoke(event, fn, args, where).truthy() != negate;
    }

    /// Embedders may supply their own finalizer error policy.
    virtual void call_finalizer(const Value& fn, const Value& object) {
        (void)call(fn, std::span<const Value>(&object, 1), Span{});
    }

    /// Raw table view of a value, or nullptr when the value is not a table.
    /// The object model implements this from its kind tag; a table's own
    /// metatable is then read through Table::metatable().
    virtual Table* as_table(const Value& value) {
        (void)value;
        return nullptr;
    }

    /// Raw metatable of a value (nil when none). Default: table metatables.
    virtual Value raw_metatable(const Value& value) {
        if (Table* t = as_table(value)) return t->metatable();
        return Value();
    }

    /// Attach/replace a raw metatable; returns false when unsupported.
    virtual bool raw_set_metatable(const Value& value, const Value& metatable) {
        Table* t = as_table(value);
        if (t == nullptr) return false;
        t->set_metatable(metatable);
        return true;
    }

    /// True when the value can be called without consulting __call (functions).
    virtual bool is_callable(const Value& value) const {
        (void)value;
        return false;
    }

    /// Default textual identity used by tostring when there is no __tostring.
    virtual std::string object_identity(const Value& value) const {
        std::string out = value.type();
        out += ": 0x";
        std::uintptr_t bits = 0;
        if (const Object* object = value.as_object())
            bits = reinterpret_cast<std::uintptr_t>(object);
        else if (const auto* identity = value.as_light_userdata())
            bits = static_cast<std::uintptr_t>(*identity);
        char buf[2 * sizeof(std::uintptr_t)];
        std::size_t n = 0;
        do {
            const unsigned digit = static_cast<unsigned>(bits & 0xFu);
            buf[n++] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + (digit - 10));
            bits >>= 4;
        } while (bits != 0);
        while (n > 0) out.push_back(buf[--n]);
        return out;
    }
};

namespace meta_detail {

inline Value raw_lookup(MetamethodHost& host, const Value& value, MetaEvent event) {
    const Value mt = host.raw_metatable(value);
    if (mt.is_nil()) return Value();
    Table* table = host.as_table(mt);
    if (table == nullptr) return Value();
    return table->raw_get(Value(metamethod_name(event)));
}

inline Value call1(MetamethodHost& host, const Value& fn, const Value& a, Span where) {
    const std::array<Value, 1> args{{a}};
    return host.call(fn, std::span<const Value>(args.data(), args.size()), where);
}

inline Value call2(MetamethodHost& host, const Value& fn, const Value& a, const Value& b,
                   Span where) {
    const std::array<Value, 2> args{{a, b}};
    return host.call(fn, std::span<const Value>(args.data(), args.size()), where);
}

inline Value invoke2(MetamethodHost& host, MetaEvent event, const Value& fn,
                     const Value& a, const Value& b, Span where) {
    const std::array<Value, 2> args{{a, b}};
    return host.invoke(event, fn, args, where);
}

/// Type name used in error messages; honours a string __name, as Lua does.
inline std::string type_name(MetamethodHost& host, const Value& value) {
    const Value name = raw_lookup(host, value, MetaEvent::name);
    if (const std::string* s = name.as_string()) return *s;
    return value.type();
}

inline Error index_error(MetamethodHost& host, const Value& value, Span where,
                         const diagnostic_detail::Name& name) {
    return Error(where, "attempt to index a " + type_name(host, value) + " value" +
                            diagnostic_detail::variable_suffix(name));
}

inline Error call_order_error(MetamethodHost& host, const Value& a, const Value& b, Span where) {
    const auto left = type_name(host, a);
    const auto right = type_name(host, b);
    if (left == right) return Error(where, "attempt to compare two " + left + " values");
    return Error(where, "attempt to compare " + left + " with " + right);
}

/// Exact integer view used by bitwise raw fast paths (no string coercion).
inline bool try_integer(const Value& value, std::int64_t& out) noexcept {
    if (const std::int64_t* i = value.as_integer()) {
        out = *i;
        return true;
    }
    if (const double* d = value.as_float()) return float_to_integer(*d, out);
    return false;
}

}  // namespace meta_detail

/// Raw metamethod lookup: the value of `event` in the value's metatable.
inline Value metamethod_raw(MetamethodHost& host, const Value& value, MetaEvent event) {
    return meta_detail::raw_lookup(host, value, event);
}

// ---------------------------------------------------------------------------
// __index / __newindex
// ---------------------------------------------------------------------------

/// `object[key]`. Raw hit first; on a miss (or for a non-table) consult
/// __index. A function is called as fn(object, key); any other value becomes
/// the new object. The chain is bounded; a loop raises.
inline Value metamethod_get(MetamethodHost& host, const Value& object, const Value& key,
                            Span where = {},
                            std::size_t max_steps = metamethod_chain_limit,
                            const diagnostic_detail::Name& name = {}) {
    Value current = object;
    for (std::size_t step = 0; step < max_steps; ++step) {
        Table* table = host.as_table(current);
        if (table != nullptr) {
            const Value raw = table->raw_get(key);
            if (!raw.is_nil()) return raw;
        }
        const Value mm = meta_detail::raw_lookup(host, current, MetaEvent::index);
        if (mm.is_nil()) {
            if (table != nullptr) return Value();
            throw meta_detail::index_error(host, current, where, step == 0 ? name : diagnostic_detail::Name{});
        }
        // Only an actual function is called; a table with __call is chained.
        if (host.is_callable(mm))
            return meta_detail::invoke2(host, MetaEvent::index, mm, current, key, where);
        current = mm;
    }
    throw Error(where, "'__index' chain too long; possible loop");
}

/// `object[key] = value`. An existing raw key is assigned without consulting
/// __newindex. A miss consults __newindex: a function is called as
/// fn(object, key, value), any other value becomes the new target.
inline void metamethod_set(MetamethodHost& host, const Value& object, const Value& key,
                           Value value, Span where = {},
                           std::size_t max_steps = metamethod_chain_limit,
                           const diagnostic_detail::Name& name = {}) {
    Value current = object;
    for (std::size_t step = 0; step < max_steps; ++step) {
        Table* table = host.as_table(current);
        if (table != nullptr && !table->raw_get(key).is_nil()) {
            table->raw_set(key, std::move(value), where);
            return;
        }
        const Value mm = meta_detail::raw_lookup(host, current, MetaEvent::newindex);
        if (mm.is_nil()) {
            if (table != nullptr) {
                table->raw_set(key, std::move(value), where);
                return;
            }
            throw meta_detail::index_error(host, current, where, step == 0 ? name : diagnostic_detail::Name{});
        }
        if (host.is_callable(mm)) {
            const std::array<Value, 3> args{{current, key, value}};
            (void)host.invoke(MetaEvent::newindex, mm, args, where);
            return;
        }
        current = mm;
    }
    throw Error(where, "'__newindex' chain too long; possible loop");
}

// ---------------------------------------------------------------------------
// Arithmetic, bitwise and concatenation
// ---------------------------------------------------------------------------

namespace meta_detail {

inline Error arithmetic_error(MetamethodHost& host, const Value& a, const Value& b,
                              Span where, const diagnostic_detail::Name& lhs,
                              const diagnostic_detail::Name& rhs) {
    const bool left_bad = !a.is_number();
    return Error(where, "attempt to perform arithmetic on a " +
                            type_name(host, left_bad ? a : b) + " value" +
                            diagnostic_detail::variable_suffix(left_bad ? lhs : rhs));
}

inline Error bitwise_error(MetamethodHost& host, const Value& a, const Value& b,
                           Span where, const diagnostic_detail::Name& lhs,
                           const diagnostic_detail::Name& rhs) {
    if (a.is_number() && b.is_number()) {
        std::int64_t ignored = 0;
        const auto& name = try_integer(a, ignored) ? rhs : lhs;
        return Error(where, "number" + diagnostic_detail::variable_suffix(name) +
                                " has no integer representation");
    }
    const bool left_bad = !a.is_number();
    return Error(where, "attempt to perform bitwise operation on a " +
                            type_name(host, left_bad ? a : b) + " value" +
                            diagnostic_detail::variable_suffix(left_bad ? lhs : rhs));
}

inline Error concat_error(MetamethodHost& host, const Value& a, const Value& b,
                          Span where, const diagnostic_detail::OperandNames& names) {
    const bool a_ok = a.is_string() || a.is_number();
    return Error(where, "attempt to concatenate a " + type_name(host, a_ok ? b : a) + " value" +
                            diagnostic_detail::variable_suffix(a_ok ? names.second : names.first));
}

}  // namespace meta_detail

/// Lua arithmetic with metamethod fallback. The raw operation runs first only
/// where Lua runs it: arithmetic accepts numeric strings, bitwise operations do
/// not and require exact integers. Metamethods are looked up on the left
/// operand first, then the right; unary operators receive the operand twice.
inline Value metamethod_arith(MetamethodHost& host, ArithOp op, const Value& a,
                              const Value& b = Value(), Span where = {},
                              const diagnostic_detail::OperandNames& names = {}) {
    using meta_detail::try_integer;
    const bool unary = op == ArithOp::unm || op == ArithOp::bnot;
    const bool bitwise = op == ArithOp::bnot || op == ArithOp::band ||
                         op == ArithOp::bor || op == ArithOp::bxor ||
                         op == ArithOp::shl || op == ArithOp::shr;
    if (bitwise) {
        std::int64_t ia = 0, ib = 0;
        const bool oka = try_integer(a, ia);
        if (unary ? oka : (oka && try_integer(b, ib))) return arith(op, a, b, where);
    } else {
        const bool oka = !value_tonumber(a).is_none();
        if (unary ? oka : (oka && !value_tonumber(b).is_none()))
            return arith(op, a, b, where);
    }
    const MetaEvent event = meta_event_for(op);
    Value mm = meta_detail::raw_lookup(host, a, event);
    if (mm.is_nil() && !unary) mm = meta_detail::raw_lookup(host, b, event);
    if (!mm.is_nil())
        return meta_detail::invoke2(host, event, mm, a, unary ? a : b, where);
    const auto& rhs = unary ? names.first : names.second;
    if (bitwise) throw meta_detail::bitwise_error(host, a, unary ? a : b, where, names.first, rhs);
    // Lua's string library handles numeric-string arithmetic in its built-in
    // metamethods; when coercion fails it reports the operation and both types.
    if (a.is_string() || (!unary && b.is_string()))
        throw Error(where, std::string("attempt to ") + (metamethod_name(event) + 2) +
                           " a '" + a.type() + "' with a '" + (unary ? a : b).type() + "'");
    throw meta_detail::arithmetic_error(host, a, unary ? a : b, where, names.first, rhs);
}

/// `a .. b`: raw for strings/numbers, otherwise __concat on a then b.
inline Value metamethod_concat(MetamethodHost& host, const Value& a, const Value& b,
                               Span where = {}, const diagnostic_detail::OperandNames& names = {}) {
    const bool raw_ok = (a.is_string() || a.is_number()) &&
                        (b.is_string() || b.is_number());
    if (raw_ok) return value_concat(a, b, where);
    Value mm = meta_detail::raw_lookup(host, a, MetaEvent::concat);
    if (mm.is_nil()) mm = meta_detail::raw_lookup(host, b, MetaEvent::concat);
    if (!mm.is_nil()) return meta_detail::invoke2(host, MetaEvent::concat, mm, a, b, where);
    throw meta_detail::concat_error(host, a, b, where, names);
}

/// `#value`: strings use their byte length without metamethods; tables consult
/// __len and fall back to the raw border; other values require __len.
inline Value metamethod_len(MetamethodHost& host, const Value& value, Span where = {},
                             const diagnostic_detail::Name& name = {}) {
    if (const std::string* s = value.as_string())
        return Value(static_cast<std::int64_t>(s->size()));
    if (Table* table = host.as_table(value)) {
        const Value mm = meta_detail::raw_lookup(host, value, MetaEvent::len);
        if (!mm.is_nil()) return meta_detail::invoke2(host, MetaEvent::len, mm, value, value, where);
        return Value(static_cast<std::int64_t>(table->raw_len(where)));
    }
    const Value mm = meta_detail::raw_lookup(host, value, MetaEvent::len);
    if (!mm.is_nil()) return meta_detail::invoke2(host, MetaEvent::len, mm, value, value, where);
    throw Error(where, "attempt to get length of a " + meta_detail::type_name(host, value) +
                            " value" + diagnostic_detail::variable_suffix(name));
}

// ---------------------------------------------------------------------------
// Comparisons
// ---------------------------------------------------------------------------

/// `a == b` with __eq. Raw equality always wins. Lua only consults __eq when
/// both operands are tables or both are (non-table) userdata; mixed kinds and
/// primitive types never invoke it.
inline bool metamethod_equal(MetamethodHost& host, const Value& a, const Value& b,
                             Span where = {}) {
    if (raw_equal(a, b)) return true;
    if (!a.is_object() || !b.is_object()) return false;
    const bool a_table = host.as_table(a) != nullptr;
    const bool b_table = host.as_table(b) != nullptr;
    if (a_table != b_table) return false;
    if (!a_table && (std::string_view(a.type()) != "userdata" ||
                     std::string_view(b.type()) != "userdata")) return false;
    Value mm = meta_detail::raw_lookup(host, a, MetaEvent::eq);
    if (mm.is_nil()) mm = meta_detail::raw_lookup(host, b, MetaEvent::eq);
    if (mm.is_nil()) return false;
    return host.compare(MetaEvent::eq, mm, a, b, where);
}

/// `a < b`. Numbers and strings compare raw. Otherwise __lt on a then b is
/// required. Lua 5.4 does *not* fall back from __lt to __le (the 5.3
/// LUA_COMPAT_LT_LE rule was removed); only __le has the `not (b < a)` fallback.
inline bool metamethod_less(MetamethodHost& host, const Value& a, const Value& b,
                            Span where = {}) {
    if ((a.is_number() && b.is_number()) || (a.is_string() && b.is_string()))
        return value_less(a, b, where);
    Value mm = meta_detail::raw_lookup(host, a, MetaEvent::lt);
    if (mm.is_nil()) mm = meta_detail::raw_lookup(host, b, MetaEvent::lt);
    if (!mm.is_nil()) return host.compare(MetaEvent::lt, mm, a, b, where);
    throw meta_detail::call_order_error(host, a, b, where);
}

/// `a <= b`. Raw for numbers/strings; otherwise __le on a then b, falling back
/// to `not (b < a)` (`__lt` on b then a with swapped operands).
inline bool metamethod_less_equal(MetamethodHost& host, const Value& a, const Value& b,
                                  Span where = {}) {
    if ((a.is_number() && b.is_number()) || (a.is_string() && b.is_string()))
        return value_less_equal(a, b, where);
    Value mm = meta_detail::raw_lookup(host, a, MetaEvent::le);
    if (mm.is_nil()) mm = meta_detail::raw_lookup(host, b, MetaEvent::le);
    if (!mm.is_nil()) return host.compare(MetaEvent::le, mm, a, b, where);
    mm = meta_detail::raw_lookup(host, b, MetaEvent::lt);
    if (mm.is_nil()) mm = meta_detail::raw_lookup(host, a, MetaEvent::lt);
    if (!mm.is_nil()) return host.compare(MetaEvent::lt, mm, b, a, where, true);
    throw meta_detail::call_order_error(host, a, b, where);
}

// ---------------------------------------------------------------------------
// Calls, tostring, metatable access and protected metatables
// ---------------------------------------------------------------------------

/// `value(args...)`. A plain function is called directly; otherwise __call is
/// consulted and the value is prepended to the argument list.
inline Value metamethod_call(MetamethodHost& host, const Value& value,
                             std::span<const Value> args, Span where = {}) {
    if (host.is_callable(value)) return host.call(value, args, where);
    const Value mm = meta_detail::raw_lookup(host, value, MetaEvent::call);
    if (!mm.is_nil()) {
        std::vector<Value> forwarded;
        forwarded.reserve(args.size() + 1);
        forwarded.push_back(value);
        for (std::size_t i = 0; i < args.size(); ++i) forwarded.push_back(args[i]);
        return host.call(mm, std::span<const Value>(forwarded.data(), forwarded.size()),
                         where);
    }
    throw Error(where, "attempt to call a " + meta_detail::type_name(host, value) +
                            " value");
}

/// `tostring(value)`: __tostring must return a string; otherwise primitive
/// values use their Lua spelling and objects use host identity text.
inline std::string metamethod_tostring(MetamethodHost& host, const Value& value,
                                       Span where = {}) {
    const Value mm = meta_detail::raw_lookup(host, value, MetaEvent::tostring);
    if (!mm.is_nil()) {
        const Value result = meta_detail::call1(host, mm, value, where);
        if (const std::string* s = result.as_string()) return *s;
        throw Error(where, "'__tostring' must return a string");
    }
    std::string text;
    if (value_tostring(value, text)) return text;
    return host.object_identity(value);
}

/// Lua type name used in diagnostics: a string __name when present.
inline std::string metamethod_type_name(MetamethodHost& host, const Value& value) {
    return meta_detail::type_name(host, value);
}

/// `getmetatable(value)`: the raw metatable, except that a non-nil
/// `__metatable` field is returned instead (Lua's protection rule).
inline Value metamethod_get_metatable(MetamethodHost& host, const Value& value) {
    const Value mt = host.raw_metatable(value);
    if (mt.is_nil()) return mt;
    if (Table* table = host.as_table(mt)) {
        const Value protected_value = table->raw_get(Value("__metatable"));
        if (!protected_value.is_nil()) return protected_value;
    }
    return mt;
}

/// `setmetatable(value, mt)`. Returns false instead of raising when the current
/// metatable is protected by a non-nil __metatable field, or when the host
/// cannot store a metatable for this value. Callers raise
/// "cannot change a protected metatable" on false.
inline bool metamethod_set_metatable(MetamethodHost& host, const Value& value,
                                     const Value& metatable) {
    const Value current = host.raw_metatable(value);
    if (Table* table = host.as_table(current))
        if (!table->raw_get(Value("__metatable")).is_nil()) return false;
    return host.raw_set_metatable(value, metatable);
}

/// The `__pairs` metamethod, or nil. The VM/base library owns the `next`
/// fallback and the exact multiple-result packing.
inline Value metamethod_pairs(MetamethodHost& host, const Value& value) {
    return meta_detail::raw_lookup(host, value, MetaEvent::pairs);
}

// ---------------------------------------------------------------------------
// Declared hooks for the GC and VM owners (__close, __gc, __mode)
// ---------------------------------------------------------------------------

/// Weakness of a table, derived from a string __mode field. Unknown characters
/// are ignored, matching Lua's 'k'/'v' check.
struct WeakMode {
    bool keys = false;
    bool values = false;

    bool any() const noexcept { return keys || values; }
};

inline WeakMode metamethod_weak_mode(MetamethodHost& host, const Value& value) {
    WeakMode mode;
    const Value raw = meta_detail::raw_lookup(host, value, MetaEvent::mode);
    const std::string* text = raw.as_string();
    if (text == nullptr) return mode;
    for (char c : *text) {
        if (c == 'k') mode.keys = true;
        if (c == 'v') mode.values = true;
    }
    return mode;
}

/// Call `__gc(value)` if present. The GC owner should normally use
/// `metamethod_raw(..., MetaEvent::gc)` to enqueue finalizers and call them
/// outside collection; this helper is the direct-call form.
inline bool metamethod_gc(MetamethodHost& host, const Value& value, Span where = {}) {
    const Value mm = meta_detail::raw_lookup(host, value, MetaEvent::gc);
    if (mm.is_nil()) return false;
    (void)meta_detail::call1(host, mm, value, where);
    return true;
}

/// Call `__close(value, error)` if present. Returns false when absent.
inline bool metamethod_close(MetamethodHost& host, const Value& value,
                             const Value& error, Span where = {}) {
    const Value mm = meta_detail::raw_lookup(host, value, MetaEvent::close);
    if (mm.is_nil()) return false;
    (void)meta_detail::call2(host, mm, value, error, where);
    return true;
}

}  // namespace ccamr
