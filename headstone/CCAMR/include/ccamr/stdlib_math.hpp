#pragma once
/// @implstring `math` exactly as Lua 5.4: every documented function, 64-bit
/// integer results preserved where Lua preserves them, float results for
/// transcendental functions and angle conversions, and a
/// deterministic xoshiro256** generator matching Lua's `math.random` projection
/// and `randomseed` seeding. The generator state lives in the per-state
/// registry (four int64 words), never in a global. `math.type` does not coerce
/// numeric strings and returns nil for non-numbers.
#include "stdlib.hpp"

namespace ccamr::stdlib::math {
namespace rng {

using U64 = std::uint64_t;
using Rng = std::uint64_t[4];

inline U64 rotl(U64 x, unsigned n) noexcept { return (x << n) | (x >> (64u - n)); }

/// Lua 5.4's `nextrand`: xoshiro256**.
inline U64 nextrand(Rng& s) noexcept {
    const U64 s0 = s[0];
    const U64 s1 = s[1];
    const U64 s2 = s[2] ^ s0;
    const U64 s3 = s[3] ^ s1;
    const U64 res = rotl(s1 * 5u, 7) * 9u;
    s[0] = s0 ^ s3;
    s[1] = s1 ^ s2;
    s[2] = s2 ^ (s1 << 17);
    s[3] = rotl(s3, 45);
    return res;
}

/// Lua's `setseed`: spread a 128-bit seed through 16 discarded draws.
inline void setseed(Rng& s, U64 n1, U64 n2) noexcept {
    s[0] = n1;
    s[1] = 0xffu;  // never a zero state
    s[2] = n2;
    s[3] = 0;
    for (int i = 0; i < 16; ++i) nextrand(s);
}

/// Lua's `I2d`: 53 random bits scaled into [0, 1).
inline double i2d(U64 x) noexcept {
    return static_cast<double>(x >> 11) * (1.0 / 9007199254740992.0);
}

/// Lua's unbiased `project`: uniform value in [0, n].
inline U64 project(U64 ran, U64 n, Rng& s) noexcept {
    if ((n & (n + 1)) == 0) return ran & n;  // n + 1 is a power of two
    U64 lim = n;
    lim |= lim >> 1;
    lim |= lim >> 2;
    lim |= lim >> 4;
    lim |= lim >> 8;
    lim |= lim >> 16;
    lim |= lim >> 32;
    while ((ran &= lim) > n) ran = nextrand(s);
    return ran;
}

inline constexpr const char* kRngNames[4] = {"__ccamr.math.rng0", "__ccamr.math.rng1",
                                             "__ccamr.math.rng2", "__ccamr.math.rng3"};

/// Copies the per-state generator into `out`; seeds a documented fixed state
/// when the state has never been seeded (Lua seeds from time+address, which is
/// not deterministic; this implementation prefers reproducibility).
inline void load_rng(State& state, Rng& out) {
    bool present = true;
    for (int i = 0; i < 4; ++i) {
        const Value* v = state.find_value(kRngNames[i]);
        if (v == nullptr || v->as_integer() == nullptr) {
            present = false;
            break;
        }
        out[i] = unsigned_bits(*v->as_integer());
    }
    if (!present) {
        setseed(out, 0, 0);
        for (int i = 0; i < 4; ++i)
            state.register_value(kRngNames[i], Value(signed_bits(out[i])));
    }
}

inline void save_rng(State& state, const Rng& rng) {
    for (int i = 0; i < 4; ++i)
        state.register_value(kRngNames[i], Value(signed_bits(rng[i])));
}

/// Lua's `pushnumint`: keep the integer subtype when the value is integral.
inline Value push_number(double v) {
    std::int64_t i = 0;
    if (float_to_integer(v, i)) return Value(i);
    return Value(v);
}

inline U64 integer_bits(std::span<const Value> args, std::size_t index, std::string_view fname,
                        Span where) {
    return unsigned_bits(stdlib::detail::check_integer(args, index, fname, where));
}

}  // namespace rng

using stdlib::detail::one;

inline ResultList abs_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "abs";
    if (const std::int64_t* i = stdlib::detail::arg(args, 0).as_integer())
        return one(Value(*i < 0 ? wrap_neg(*i) : *i));
    const double v = stdlib::detail::check_float(args, 0, f, where);
    return one(Value(std::fabs(v)));
}

inline ResultList ceil_fn(State&, std::span<const Value> args, Span where) {
    if (stdlib::detail::arg(args, 0).is_integer())
        return one(stdlib::detail::arg(args, 0));
    return one(rng::push_number(std::ceil(stdlib::detail::check_float(args, 0, "ceil", where))));
}

inline ResultList floor_fn(State&, std::span<const Value> args, Span where) {
    if (stdlib::detail::arg(args, 0).is_integer())
        return one(stdlib::detail::arg(args, 0));
    return one(rng::push_number(std::floor(stdlib::detail::check_float(args, 0, "floor", where))));
}

inline ResultList fmod_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "fmod";
    const auto* a = stdlib::detail::arg(args, 0).as_integer();
    const auto* b = stdlib::detail::arg(args, 1).as_integer();
    if (a && b) {
        if (*b == 0) stdlib::detail::arg_error(where, f, 2, "zero");
        if (*b == -1) return one(Value(std::int64_t(0)));
        // C's remainder truncates toward zero, which is Lua's fmod.
        return one(Value(*a % *b));
    }
    const double x = stdlib::detail::check_float(args, 0, f, where);
    const double y = stdlib::detail::check_float(args, 1, f, where);
    return one(Value(std::fmod(x, y)));
}

inline ResultList modf_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "modf";
    if (const auto* n = stdlib::detail::arg(args, 0).as_integer())
        return ResultList{Value(*n), Value(0.0)};
    const double x = stdlib::detail::check_float(args, 0, f, where);
    double ip = 0.0;
    std::modf(x, &ip);
    const double fp = x == ip ? 0.0 : x - ip;
    return ResultList{rng::push_number(ip), Value(fp)};
}

inline constexpr double kRadiansPerDegree = 3.141592653589793238462643383279502884 / 180.0;

#define CCAMR_MATH_FLOAT1(cname, expr)                                             \
    inline ResultList cname##_fn(State&, std::span<const Value> args, Span where) { \
        const double x = stdlib::detail::check_float(args, 0, #cname, where);              \
        return one(Value(expr));                                                   \
    }

CCAMR_MATH_FLOAT1(sqrt, std::sqrt(x))
CCAMR_MATH_FLOAT1(exp, std::exp(x))
CCAMR_MATH_FLOAT1(sin, std::sin(x))
CCAMR_MATH_FLOAT1(cos, std::cos(x))
CCAMR_MATH_FLOAT1(tan, std::tan(x))
CCAMR_MATH_FLOAT1(asin, std::asin(x))
CCAMR_MATH_FLOAT1(acos, std::acos(x))
CCAMR_MATH_FLOAT1(deg, x / kRadiansPerDegree)
CCAMR_MATH_FLOAT1(rad, x * kRadiansPerDegree)
#undef CCAMR_MATH_FLOAT1

inline ResultList atan_fn(State&, std::span<const Value> args, Span where) {
    const double y = stdlib::detail::check_float(args, 0, "atan", where);
    const double x = stdlib::detail::arg(args, 1).is_nil()
        ? 1.0 : stdlib::detail::check_float(args, 1, "atan", where);
    return one(Value(std::atan2(y, x)));
}

inline ResultList log_fn(State&, std::span<const Value> args, Span where) {
    const double x = stdlib::detail::check_float(args, 0, "log", where);
    if (stdlib::detail::arg(args, 1).is_nil()) return one(Value(std::log(x)));
    const double base = stdlib::detail::check_float(args, 1, "log", where);
    if (base == 2.0) return one(Value(std::log2(x)));
    if (base == 10.0) return one(Value(std::log10(x)));
    return one(Value(std::log(x) / std::log(base)));
}

inline ResultList min_fn(State&, std::span<const Value> args, Span where) {
    if (args.empty()) stdlib::detail::arg_error(where, "min", 1, "value expected");
    for (std::size_t i = 0; i < args.size(); ++i) stdlib::detail::check_number(args, i, "min", where);
    std::size_t best = 0;
    for (std::size_t i = 1; i < args.size(); ++i)
        if (value_less(args[i], args[best])) best = i;
    return one(args[best]);
}

inline ResultList max_fn(State&, std::span<const Value> args, Span where) {
    if (args.empty()) stdlib::detail::arg_error(where, "max", 1, "value expected");
    for (std::size_t i = 0; i < args.size(); ++i) stdlib::detail::check_number(args, i, "max", where);
    std::size_t best = 0;
    for (std::size_t i = 1; i < args.size(); ++i)
        if (value_less(args[best], args[i])) best = i;
    return one(args[best]);
}

inline ResultList tointeger_fn(State&, std::span<const Value> args, Span where) {
    if (args.empty()) stdlib::detail::arg_error(where, "tointeger", 1, "value expected");
    std::int64_t out = 0;
    if (!tointeger(stdlib::detail::arg(args, 0), out)) return one(Value());
    return one(Value(out));
}

inline ResultList type_fn(State&, std::span<const Value> args, Span where) {
    if (args.empty()) stdlib::detail::arg_error(where, "type", 1, "value expected");
    const char* type = args[0].number_type();
    return one(type == nullptr ? Value() : Value(type));
}

inline ResultList ult_fn(State&, std::span<const Value> args, Span where) {
    const std::uint64_t a = rng::integer_bits(args, 0, "ult", where);
    const std::uint64_t b = rng::integer_bits(args, 1, "ult", where);
    return one(Value(a < b));
}

inline ResultList randomseed_fn(State& state, std::span<const Value> args, Span where) {
    rng::Rng rng{};
    std::uint64_t n1 = 0;
    std::uint64_t n2 = 0;
    if (args.empty()) {
        // Generate a replayable seed pair without observing host time or addresses.
        rng::load_rng(state, rng);
        n1 = rng::nextrand(rng);
        n2 = rng::nextrand(rng);
    } else {
        n1 = rng::integer_bits(args, 0, "randomseed", where);
        if (args.size() > 1 && !args[1].is_nil()) n2 = rng::integer_bits(args, 1, "randomseed", where);
    }
    rng::setseed(rng, n1, n2);
    rng::save_rng(state, rng);
    return ResultList{Value(signed_bits(n1)), Value(signed_bits(n2))};
}

inline ResultList random_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "random";
    rng::Rng rng{};
    rng::load_rng(state, rng);
    const std::uint64_t rv = rng::nextrand(rng);
    rng::save_rng(state, rng);
    if (args.empty()) return one(Value(rng::i2d(rv)));
    if (args.size() > 2) stdlib::detail::arg_error(where, f, 3, "wrong number of arguments");
    std::int64_t low = 1, up = 0;
    if (args.size() == 1) {
        up = stdlib::detail::check_integer(args, 0, f, where);
        if (up == 0) return one(Value(signed_bits(rv)));  // full 64-bit random integer
    } else {
        low = stdlib::detail::check_integer(args, 0, f, where);
        up = stdlib::detail::check_integer(args, 1, f, where);
    }
    if (!(low <= up)) stdlib::detail::arg_error(where, f, args.size(), "interval is empty");
    const std::uint64_t range = unsigned_bits(up) - unsigned_bits(low);
    const std::uint64_t p = rng::project(rv, range, rng);
    rng::save_rng(state, rng);
    return one(Value(signed_bits(unsigned_bits(low) + p)));
}

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args, Span where,
                     ResultList& out) {
    if (name == "math.abs") { out = abs_fn(state, args, where); return true; }
    if (name == "math.ceil") { out = ceil_fn(state, args, where); return true; }
    if (name == "math.floor") { out = floor_fn(state, args, where); return true; }
    if (name == "math.fmod") { out = fmod_fn(state, args, where); return true; }
    if (name == "math.modf") { out = modf_fn(state, args, where); return true; }
    if (name == "math.sqrt") { out = sqrt_fn(state, args, where); return true; }
    if (name == "math.exp") { out = exp_fn(state, args, where); return true; }
    if (name == "math.log") { out = log_fn(state, args, where); return true; }
    if (name == "math.sin") { out = sin_fn(state, args, where); return true; }
    if (name == "math.cos") { out = cos_fn(state, args, where); return true; }
    if (name == "math.tan") { out = tan_fn(state, args, where); return true; }
    if (name == "math.asin") { out = asin_fn(state, args, where); return true; }
    if (name == "math.acos") { out = acos_fn(state, args, where); return true; }
    if (name == "math.atan") { out = atan_fn(state, args, where); return true; }
    if (name == "math.deg") { out = deg_fn(state, args, where); return true; }
    if (name == "math.rad") { out = rad_fn(state, args, where); return true; }
    if (name == "math.min") { out = min_fn(state, args, where); return true; }
    if (name == "math.max") { out = max_fn(state, args, where); return true; }
    if (name == "math.tointeger") { out = tointeger_fn(state, args, where); return true; }
    if (name == "math.type") { out = type_fn(state, args, where); return true; }
    if (name == "math.ult") { out = ult_fn(state, args, where); return true; }
    if (name == "math.randomseed") { out = randomseed_fn(state, args, where); return true; }
    if (name == "math.random") { out = random_fn(state, args, where); return true; }
    return false;
}

}  // namespace ccamr::stdlib::math
