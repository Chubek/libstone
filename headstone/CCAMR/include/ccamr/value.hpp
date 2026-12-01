#pragma once
/// @file value.hpp
/// @implstring Lua 5.4 value model and numeric semantics. A `Value` holds
/// exactly one of nil, boolean, integer (int64_t), float (double), string,
/// light userdata identity, or a pointer to a heap `Object` (tables, functions,
/// userdata and threads). Integer arithmetic wraps; `/` and `^` always produce floats;
/// `//` and `%` follow floor semantics; bitwise operators go through exact
/// integer conversion and Lua's shift rules. Number formatting is "%.14g" plus
/// the ".0" rule and exact integers, implemented in number.hpp without printf
/// locale dependence. Objects are identified by pointer and *never* freed here:
/// allocation, GC, metatables and metamethod dispatch live in object.hpp,
/// table.hpp and metamethod.hpp.
#include "diagnostic.hpp"
#include "number.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace ccamr {

/// Heap object placeholder; defined by object.hpp (owner: object model task).
struct Object;

/// Lua type name of a heap object. Every real object starts with
/// `object_detail::ObjectPrefix` (magic + kind byte); value.hpp only needs that
/// standard-layout prefix, so this is the single definition and object.hpp
/// embeds the prefix first in `Object`.
namespace object_detail {

/// First member of `Object`; layout is frozen by a static_assert in object.hpp.
/// The magic distinguishes real heap objects from the scaffold's provisional
/// `Object` stand-in used by early tests: a foreign pointer reports "table",
/// exactly like the provisional hook did, instead of guessing from bytes.
inline constexpr std::uint64_t object_prefix_magic = 0x4343414D524F424Au;  // "CCAMROBJ"

struct ObjectPrefix {
    std::uint64_t magic;
    std::uint8_t kind;
};

inline bool has_object_prefix(const ObjectPrefix* prefix) noexcept {
    return prefix->magic == object_prefix_magic;
}

inline const char* object_kind_name_from_tag(std::uint8_t kind) noexcept {
    switch (kind) {
        case 0: return "table";
        case 1: return "function";
        case 2: return "userdata";
        case 3: return "thread";
    }
    return "userdata";
}

}  // namespace object_detail

inline const char* object_type_name(const Object* object) noexcept {
    if (object == nullptr) return "nil";
    const object_detail::ObjectPrefix* prefix =
        reinterpret_cast<const object_detail::ObjectPrefix*>(object);
    if (!object_detail::has_object_prefix(prefix)) return "table";
    return object_detail::object_kind_name_from_tag(prefix->kind);
}

/// A non-owning identity; it neither traces nor dereferences the referent.
enum class LightUserdata : std::uintptr_t {};

class Value {
public:
    using Storage =
        std::variant<std::monostate, bool, std::int64_t, double, std::string, Object*, LightUserdata>;

    Value() = default;
    Value(std::nullptr_t) : data_(std::monostate{}) {}
    Value(bool v) : data_(v) {}
    Value(std::int64_t v) : data_(v) {}
    /// Any other integer type maps to lua_Integer (Lua has one integer type).
    template <class T, std::enable_if_t<std::is_integral_v<T> &&
                                            !std::is_same_v<T, bool> &&
                                            !std::is_same_v<T, std::int64_t>,
                                        int> = 0>
    Value(T v) : data_(static_cast<std::int64_t>(v)) {}
    Value(double v) : data_(v) {}
    // PUC Lua 5.4 interns strings through 40 bytes. Longer strings need a
    // per-allocation identity that survives ordinary Value copies.
    static constexpr std::size_t short_string_limit = 40;
    Value(std::string v) : data_(std::move(v)) {
        if (as_string()->size() > short_string_limit)
            long_string_identity_ = std::make_shared<char>();
    }
    const void* long_string_identity() const noexcept { return long_string_identity_.get(); }
    std::weak_ptr<char> weak_long_string_identity() const noexcept {
        return long_string_identity_;
    }
    Value(std::string_view v) : Value(std::string(v)) {}
    Value(const char* v) : Value(std::string(v)) {}
    Value(Object* v) : data_(v) {}
    explicit Value(LightUserdata v) : data_(v) {}

    const Storage& storage() const noexcept { return data_; }

    /// Lua `type` name: nil, boolean, number, string, table, function,
    /// userdata or thread. Integer and float both report "number".
    const char* type() const noexcept {
        switch (data_.index()) {
            case 0: return "nil";
            case 1: return "boolean";
            case 2: case 3: return "number";
            case 4: return "string";
            case 5: return object_type_name(std::get<Object*>(data_));
            default: return "userdata";
        }
    }

    /// Lua truthiness: only nil and false are falsy.
    bool truthy() const noexcept {
        if (const bool* b = std::get_if<bool>(&data_)) return *b;
        if (Object* const* o = std::get_if<Object*>(&data_)) return *o != nullptr;
        return !std::holds_alternative<std::monostate>(data_);
    }

    bool is_nil() const noexcept { return std::holds_alternative<std::monostate>(data_); }
    bool is_boolean() const noexcept { return std::holds_alternative<bool>(data_); }
    bool is_integer() const noexcept { return std::holds_alternative<std::int64_t>(data_); }
    bool is_float() const noexcept { return std::holds_alternative<double>(data_); }
    bool is_number() const noexcept { return is_integer() || is_float(); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(data_); }
    bool is_object() const noexcept {
        Object* const* o = std::get_if<Object*>(&data_);
        return o != nullptr && *o != nullptr;
    }

    /// Checked typed accessors; each returns false instead of throwing.
    const bool* as_boolean() const noexcept { return std::get_if<bool>(&data_); }
    const std::int64_t* as_integer() const noexcept { return std::get_if<std::int64_t>(&data_); }
    const double* as_float() const noexcept { return std::get_if<double>(&data_); }
    const std::string* as_string() const noexcept { return std::get_if<std::string>(&data_); }
    const LightUserdata* as_light_userdata() const noexcept {
        return std::get_if<LightUserdata>(&data_);
    }
    Object* as_object() const noexcept {
        Object* const* o = std::get_if<Object*>(&data_);
        return o == nullptr ? nullptr : *o;
    }

    /// Lua `math.type` result: "integer", "float" or nullptr (not a number).
    const char* number_type() const noexcept {
        if (is_integer()) return "integer";
        if (is_float()) return "float";
        return nullptr;
    }

private:
    Storage data_{};
    std::shared_ptr<char> long_string_identity_{};
};

// ---------------------------------------------------------------------------
// Bit-level integer helpers (two's complement, no implementation-defined casts)
// ---------------------------------------------------------------------------

inline std::int64_t signed_bits(std::uint64_t u) noexcept {
    return u <= std::uint64_t(INT64_MAX) ? static_cast<std::int64_t>(u)
                                         : -1 - static_cast<std::int64_t>(~u);
}
inline std::uint64_t unsigned_bits(std::int64_t v) noexcept {
    return static_cast<std::uint64_t>(v);
}

inline std::int64_t wrap_add(std::int64_t a, std::int64_t b) noexcept {
    return signed_bits(unsigned_bits(a) + unsigned_bits(b));
}
inline std::int64_t wrap_sub(std::int64_t a, std::int64_t b) noexcept {
    return signed_bits(unsigned_bits(a) - unsigned_bits(b));
}
inline std::int64_t wrap_mul(std::int64_t a, std::int64_t b) noexcept {
    return signed_bits(unsigned_bits(a) * unsigned_bits(b));
}
inline std::int64_t wrap_neg(std::int64_t a) noexcept {
    return signed_bits(std::uint64_t(0) - unsigned_bits(a));
}
inline std::int64_t wrap_bnot(std::int64_t a) noexcept {
    return signed_bits(~unsigned_bits(a));
}
inline std::int64_t wrap_band(std::int64_t a, std::int64_t b) noexcept {
    return signed_bits(unsigned_bits(a) & unsigned_bits(b));
}
inline std::int64_t wrap_bor(std::int64_t a, std::int64_t b) noexcept {
    return signed_bits(unsigned_bits(a) | unsigned_bits(b));
}
inline std::int64_t wrap_bxor(std::int64_t a, std::int64_t b) noexcept {
    return signed_bits(unsigned_bits(a) ^ unsigned_bits(b));
}
/// Lua `luaV_shiftl`: logical shifts, counts >= 64 (or <= -64) give 0, and a
/// negative count shifts the other way.
inline std::int64_t wrap_shiftl(std::int64_t x, std::int64_t count) noexcept {
    constexpr std::int64_t nbits = 64;
    if (count < 0) {
        if (count <= -nbits) return 0;
        return signed_bits(unsigned_bits(x) >> static_cast<unsigned>(-count));
    }
    if (count >= nbits) return 0;
    return signed_bits(unsigned_bits(x) << static_cast<unsigned>(count));
}
inline std::int64_t wrap_shiftr(std::int64_t x, std::int64_t count) noexcept {
    return wrap_shiftl(x, wrap_neg(count));
}

/// Floor division for integers; false when the divisor is zero (Lua error).
/// INT64_MIN // -1 wraps to INT64_MIN, exactly like Lua.
inline bool wrap_idiv(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept {
    if (b == 0) return false;
    if (b == -1) {  // avoids the only overflowing case
        out = wrap_neg(a);
        return true;
    }
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;  // floor, not truncation
    out = q;
    return true;
}
/// Lua integer modulo: result has the divisor's sign; false on zero divisor.
inline bool wrap_imod(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept {
    if (b == 0) return false;
    if (b == -1) {  // a % -1 is always 0, and a == INT64_MIN would overflow
        out = 0;
        return true;
    }
    std::int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    out = r;
    return true;
}

/// Exact comparison of an integer with a float (no int->double rounding).
/// Returns -1, 0, 1, or 2 when the float is NaN (unordered).
inline int compare_int_float(std::int64_t i, double f) noexcept {
    if (std::isnan(f)) return 2;
    constexpr double two63 = 9223372036854775808.0;
    if (f >= two63) return -1;   // every int64 is below 2^63
    if (f < -two63) return 1;    // every int64 is above -2^63 - 1 ulp
    const double fl = std::floor(f);
    const std::int64_t fi = static_cast<std::int64_t>(fl);  // in range here
    if (i < fi) return -1;
    if (i > fi) return 1;
    return f > fl ? -1 : 0;  // i == floor(f): i < f when f has a fraction
}

// ---------------------------------------------------------------------------
// Numeric conversions with Lua's string coercion
// ---------------------------------------------------------------------------

/// Number view of a value without string coercion (nil when not a number).
inline Number value_number(const Value& v) noexcept {
    if (const std::int64_t* i = v.as_integer()) return Number{NumKind::integer, *i, 0.0};
    if (const double* d = v.as_float()) return Number{NumKind::floating, 0, *d};
    return Number{};
}
/// Number view including Lua's string-to-number coercion (`"10"+1`, `"1e1"*1`).
inline Number value_tonumber(const Value& v) noexcept {
    if (const std::string* s = v.as_string()) return str2num(*s);
    return value_number(v);
}
/// Lua `tonumber(x)`: float view; strings and integers are accepted.
inline bool tonumber(const Value& v, double& out) noexcept {
    const Number n = value_tonumber(v);
    if (n.is_none()) return false;
    out = n.is_integer() ? static_cast<double>(n.integer) : n.real;
    return true;
}
/// Lua `math.tointeger` / `luaV_tointeger`: exact integer value only.
inline bool tointeger(const Value& v, std::int64_t& out) noexcept {
    const Number n = value_tonumber(v);
    if (n.is_integer()) {
        out = n.integer;
        return true;
    }
    if (n.is_float()) return float_to_integer(n.real, out);
    return false;
}
/// Lua `raw_equal`: subtype-exact, no metamethods; NaN is never equal and
/// objects compare by identity.
inline bool raw_equal(const Value& a, const Value& b) noexcept {
    if (a.is_integer() && b.is_integer()) return *a.as_integer() == *b.as_integer();
    if (a.is_float() && b.is_float()) return *a.as_float() == *b.as_float();
    if (a.is_integer() && b.is_float())
        return compare_int_float(*a.as_integer(), *b.as_float()) == 0;
    if (a.is_float() && b.is_integer())
        return compare_int_float(*b.as_integer(), *a.as_float()) == 0;
    if (a.is_string() && b.is_string()) return *a.as_string() == *b.as_string();
    if (a.is_nil() && b.is_nil()) return true;
    if (a.is_boolean() && b.is_boolean()) return *a.as_boolean() == *b.as_boolean();
    if (a.is_object() && b.is_object()) return a.as_object() == b.as_object();
    if (const auto* left = a.as_light_userdata()) {
        const auto* right = b.as_light_userdata();
        return right != nullptr && *left == *right;
    }
    return false;
}
inline bool is_nil(const Value& v) noexcept { return v.is_nil(); }

// ---------------------------------------------------------------------------
// Numeric ordering without double rounding
// ---------------------------------------------------------------------------

/// Compare two numbers: -1, 0, 1, or 2 when unordered (a NaN is involved).
inline int compare_numbers(const Value& a, const Value& b) noexcept {
    if (const std::int64_t* ai = a.as_integer()) {
        if (const std::int64_t* bi = b.as_integer())
            return *ai < *bi ? -1 : (*ai == *bi ? 0 : 1);
        return compare_int_float(*ai, *b.as_float());
    }
    const double x = *a.as_float();
    if (const std::int64_t* bi = b.as_integer()) {
        const int c = compare_int_float(*bi, x);
        return c == 2 ? 2 : -c;
    }
    const double y = *b.as_float();
    if (x < y) return -1;
    if (x > y) return 1;
    if (x == y) return 0;
    return 2;
}

namespace value_detail {
inline Error bad_operand(Span where, const char* what, const char* type) {
    return Error(where, std::string("attempt to perform ") + what + " on a " + type +
                           " value");
}
inline Error bad_bitwise(Span where, const char* type) {
    return Error(where, std::string("attempt to perform bitwise operation on a ") + type +
                           " value");
}
/// Bitwise operands use `tointegerns`: numbers only, exactly integral.
inline std::int64_t want_integer(const Value& v, Span where) {
    if (const std::int64_t* i = v.as_integer()) return *i;
    if (const double* d = v.as_float()) {
        std::int64_t out = 0;
        if (float_to_integer(*d, out)) return out;
        throw Error(where, "number has no integer representation");
    }
    throw bad_bitwise(where, v.type());
}
inline bool same_binary_order(Span where, const Value& a, const Value& b, bool& out) {
    if (a.is_number() && b.is_number()) {
        return false;  // numeric order handled by the caller
    }
    if (const std::string* as = a.as_string()) {
        if (const std::string* bs = b.as_string()) {
            out = *as < *bs;  // byte-wise; Lua collates per locale, see docs
            return true;
        }
    }
    throw Error(where, std::string("attempt to compare ") + a.type() + " with " + b.type());
}
}  // namespace value_detail

/// `<` for numbers (exact mixed comparison) and strings; other types throw.
inline bool value_less(const Value& a, const Value& b, Span where = {}) {
    bool out = false;
    if (value_detail::same_binary_order(where, a, b, out)) return out;
    const int c = compare_numbers(a, b);
    if (c == 2) return false;  // NaN compares false, as in Lua
    return c < 0;
}
/// `<=` with the same operand rules as `value_less`.
inline bool value_less_equal(const Value& a, const Value& b, Span where = {}) {
    bool out = false;
    if (value_detail::same_binary_order(where, a, b, out)) {
        return out || *a.as_string() == *b.as_string();
    }
    const int c = compare_numbers(a, b);
    if (c == 2) return false;
    return c <= 0;
}

// ---------------------------------------------------------------------------
// Arithmetic, bitwise and concatenation over values
// ---------------------------------------------------------------------------

enum class ArithOp {
    unm, add, sub, mul, div, idiv, mod, pow,
    bnot, band, bor, bxor, shl, shr
};

/// Lua arithmetic on values: integers wrap, `/` and `^` are float, `//` and `%`
/// floor. Strings coerce for arithmetic but not for bitwise operations (5.4).
inline Value arith(ArithOp op, const Value& a, const Value& b = Value(), Span where = {}) {
    using value_detail::bad_operand;
    using value_detail::want_integer;
    switch (op) {
        case ArithOp::unm:
            if (const std::int64_t* i = a.as_integer()) return Value(wrap_neg(*i));
            if (const double* f = a.as_float()) return Value(-*f);
            if (const Number n = value_tonumber(a); !n.is_none()) {
                // Strings coerce for arithmetic and keep their integer/float subtype.
                return n.is_integer() ? Value(wrap_neg(n.integer)) : Value(-n.real);
            }
            throw bad_operand(where, "arithmetic", a.type());
        case ArithOp::bnot:
            return Value(wrap_bnot(want_integer(a, where)));
        default:
            break;
    }
    const bool bitwise = op == ArithOp::band || op == ArithOp::bor || op == ArithOp::bxor ||
                         op == ArithOp::shl || op == ArithOp::shr;
    if (bitwise) {
        const std::int64_t x = want_integer(a, where);
        const std::int64_t y = want_integer(b, where);
        switch (op) {
            case ArithOp::band: return Value(wrap_band(x, y));
            case ArithOp::bor: return Value(wrap_bor(x, y));
            case ArithOp::bxor: return Value(wrap_bxor(x, y));
            case ArithOp::shl: return Value(wrap_shiftl(x, y));
            default: return Value(wrap_shiftr(x, y));
        }
    }
    const Number na = value_tonumber(a);
    const Number nb = value_tonumber(b);
    if (na.is_none()) throw bad_operand(where, "arithmetic", a.type());
    if (nb.is_none()) throw bad_operand(where, "arithmetic", b.type());
    const bool integer_op = na.is_integer() && nb.is_integer() &&
                            (op == ArithOp::add || op == ArithOp::sub ||
                             op == ArithOp::mul || op == ArithOp::idiv ||
                             op == ArithOp::mod);
    if (integer_op) {
        const std::int64_t x = na.integer, y = nb.integer;
        std::int64_t out = 0;
        switch (op) {
            case ArithOp::add: return Value(wrap_add(x, y));
            case ArithOp::sub: return Value(wrap_sub(x, y));
            case ArithOp::mul: return Value(wrap_mul(x, y));
            case ArithOp::idiv:
                if (!wrap_idiv(x, y, out)) throw Error(where, "attempt to divide by zero");
                return Value(out);
            default:
                if (!wrap_imod(x, y, out)) throw Error(where, "attempt to perform 'n%0'");
                return Value(out);
        }
    }
    const double x = na.is_integer() ? static_cast<double>(na.integer) : na.real;
    const double y = nb.is_integer() ? static_cast<double>(nb.integer) : nb.real;
    switch (op) {
        case ArithOp::add: return Value(x + y);
        case ArithOp::sub: return Value(x - y);
        case ArithOp::mul: return Value(x * y);
        case ArithOp::div: return Value(x / y);
        case ArithOp::idiv: return Value(std::floor(x / y));
        case ArithOp::mod: {
            double m = std::fmod(x, y);  // Lua's luai_nummod sign fixup
            if (m > 0 ? y < 0 : (m < 0 && y > 0)) m += y;
            return Value(m);
        }
        default: return Value(std::pow(x, y));
    }
}

/// `..`: strings pass through, numbers use Lua's tostring formatting.
inline Value value_concat(const Value& a, const Value& b, Span where = {}) {
    auto piece = [&](const Value& v, bool& ok) -> std::string {
        if (const std::string* s = v.as_string()) return *s;
        if (const std::int64_t* i = v.as_integer()) return num2str(*i);
        if (const double* d = v.as_float()) return num2str(*d);
        ok = false;
        return std::string();
    };
    bool ok = true;
    std::string head = piece(a, ok);
    if (!ok) throw Error(where, std::string("attempt to concatenate a ") + a.type() + " value");
    std::string tail = piece(b, ok);
    if (!ok) throw Error(where, std::string("attempt to concatenate a ") + b.type() + " value");
    head += tail;
    return Value(std::move(head));
}

/// Lua `tostring` for nil, booleans, numbers and strings. Returns false for
/// heap objects, which need `__tostring` or a default "type: 0x..." form.
inline bool value_tostring(const Value& v, std::string& out) {
    if (v.is_nil()) { out = "nil"; return true; }
    if (const bool* b = v.as_boolean()) { out = *b ? "true" : "false"; return true; }
    if (const std::int64_t* i = v.as_integer()) { out = num2str(*i); return true; }
    if (const double* d = v.as_float()) { out = num2str(*d); return true; }
    if (const std::string* s = v.as_string()) { out = *s; return true; }
    return false;
}

// Convenience spellings used by the interpreter and standard library.
inline Value value_add(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::add, a, b, where);
}
inline Value value_sub(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::sub, a, b, where);
}
inline Value value_mul(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::mul, a, b, where);
}
inline Value value_div(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::div, a, b, where);
}
inline Value value_idiv(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::idiv, a, b, where);
}
inline Value value_mod(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::mod, a, b, where);
}
inline Value value_pow(const Value& a, const Value& b, Span where = {}) {
    return arith(ArithOp::pow, a, b, where);
}
inline Value value_unm(const Value& a, Span where = {}) { return arith(ArithOp::unm, a, {}, where); }
/// Lua `math.type` equivalent: "integer"/"float"/nullptr.
inline const char* math_type(const Value& v) noexcept { return v.number_type(); }

}  // namespace ccamr
