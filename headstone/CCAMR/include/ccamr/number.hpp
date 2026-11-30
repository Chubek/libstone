#pragma once
/// @file number.hpp
/// @implstring Bounds-checked, locale-independent Lua 5.4 numeral parsing and
/// formatting. Decimal floats use std::from_chars (correctly rounded, locale
/// free); hexadecimal floats use Lua's own digit-accumulation algorithm so
/// results match lobject.c's lua_strx2number bit for bit. Decimal integers
/// follow lobject.c's l_str2int exactly: accepted only when the magnitude fits
/// lua_Integer, while hexadecimal numerals wrap modulo 2^64. Float formatting
/// matches lua_number2str ("%.14g") plus Lua's ".0" rule, computed without
/// printf on the primary path. No locale state is read and no input length is
/// unbounded beyond the caller's own string.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <system_error>

namespace ccamr {

/// Result of a Lua `str2num`: exactly one of nil, integer or float.
enum class NumKind : unsigned char { none, integer, floating };

struct Number {
    NumKind kind = NumKind::none;
    std::int64_t integer = 0;
    double real = 0.0;

    bool is_none() const noexcept { return kind == NumKind::none; }
    bool is_integer() const noexcept { return kind == NumKind::integer; }
    bool is_float() const noexcept { return kind == NumKind::floating; }
};

namespace number_detail {

constexpr bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}
constexpr bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool is_alnum(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
constexpr int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline std::string_view trim(std::string_view s) noexcept {
    std::size_t b = 0, e = s.size();
    while (b < e && is_space(s[b])) ++b;
    while (e > b && is_space(s[e - 1])) --e;
    return s.substr(b, e - b);
}
/// Strip one leading '+'/'-'; returns true when the sign was '-'.
inline bool take_sign(std::string_view& s) noexcept {
    if (!s.empty() && (s[0] == '+' || s[0] == '-')) {
        const bool neg = s[0] == '-';
        s.remove_prefix(1);
        return neg;
    }
    return false;
}
inline bool has_hex_prefix(std::string_view s) noexcept {
    return s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
}
/// Reinterpret an unsigned 64-bit two's-complement pattern as int64_t.
constexpr std::int64_t bits_to_signed(std::uint64_t u) noexcept {
    return u <= std::uint64_t(INT64_MAX)
               ? static_cast<std::int64_t>(u)
               : -1 - static_cast<std::int64_t>(~u);
}
/// Saturating decimal digit accumulation for exponents (never overflows).
inline long long accumulate_exp(long long acc, char digit) noexcept {
    constexpr long long cap = 1LL << 40;
    if (acc >= cap) return cap;
    return acc * 10 + (digit - '0');
}

/// Lua `l_str2int` (lobject.c): decimal must fit lua_Integer; hex wraps.
inline bool parse_integer(std::string_view s, std::int64_t& out) noexcept {
    s = trim(s);
    if (s.empty()) return false;
    const bool neg = take_sign(s);
    std::uint64_t acc = 0;
    bool any = false;
    if (has_hex_prefix(s)) {
        s.remove_prefix(2);
        for (const char c : s) {  // accumulation wraps modulo 2^64, as in Lua
            const int d = hex_value(c);
            if (d < 0) return false;
            acc = acc * 16u + static_cast<std::uint64_t>(d);
            any = true;
        }
        if (!any) return false;  // "0x" alone is not an integer
    } else {
        // Accept only magnitudes representable as lua_Integer (INT64_MIN too).
        const std::uint64_t limit =
            neg ? (std::uint64_t(1) << 63) : std::uint64_t(INT64_MAX);
        for (const char c : s) {
            if (!is_digit(c)) return false;
            const std::uint64_t d = static_cast<std::uint64_t>(c - '0');
            if (acc > (limit - d) / 10u) return false;  // does not fit: not an integer
            acc = acc * 10u + d;
            any = true;
        }
        if (!any) return false;
    }
    if (neg) acc = std::uint64_t(0) - acc;  // wraps like Lua's 0u - a
    out = bits_to_signed(acc);
    return true;
}

/// Lua `lua_strx2number`: "0x<hex>[.<hex>][p[+/-]<dec>]", sign removed already.
inline bool parse_hex_float(std::string_view s, double& out) noexcept {
    constexpr int max_sig_digits = 30;  // Lua's MAXSIGDIG
    if (has_hex_prefix(s)) s.remove_prefix(2);  // caller passed the whole numeral
    double r = 0.0;
    long long e = 0;
    int sigdig = 0, nosigdig = 0;
    bool seendot = false;
    std::size_t i = 0;
    for (;; ++i) {
        const char c = i < s.size() ? s[i] : '\0';
        if (c == '.') {
            if (seendot) break;  // a second dot ends the numeral
            seendot = true;
            continue;
        }
        const int d = c == '\0' ? -1 : hex_value(c);
        if (d < 0) break;
        if (sigdig == 0 && d == 0) {
            ++nosigdig;  // leading zeros are not significant
        } else {
            ++sigdig;
            if (sigdig <= max_sig_digits) {
                r = r * 16.0 + static_cast<double>(d);
            } else {
                ++e;  // dropped digit: value still grows by a factor of 16
            }
        }
        if (seendot) --e;  // digit after the point halves the weight
    }
    if (nosigdig + sigdig == 0) return false;  // no digits at all
    constexpr long long cap = 1LL << 40;
    e = (e > cap / 4) ? cap : (e < -cap / 4) ? -cap : e * 4;
    if (i < s.size() && (s[i] == 'p' || s[i] == 'P')) {
        ++i;
        bool eneg = false;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
            eneg = s[i] == '-';
            ++i;
        }
        if (i >= s.size() || !is_digit(s[i])) return false;  // 'p' needs digits
        long long ev = 0;
        while (i < s.size() && is_digit(s[i])) ev = accumulate_exp(ev, s[i++]);
        e = std::max<long long>(-cap, std::min<long long>(cap, eneg ? e - ev : e + ev));
    }
    if (i != s.size()) return false;  // trailing junk
    const long long clamped = std::max<long long>(-4096, std::min<long long>(4096, e));
    out = std::ldexp(r, static_cast<int>(clamped));
    return true;
}

#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
#define CCAMR_NUMBER_HAS_FROM_CHARS 1
#else
#define CCAMR_NUMBER_HAS_FROM_CHARS 0
#endif

/// Lua `l_str2d`: "digits[.digits][e[+/-]digits]", sign removed already.
inline bool parse_dec_float(std::string_view s, double& out) noexcept {
    std::size_t i = 0;
    const std::size_t int_len = [&] {
        std::size_t k = 0;
        while (k < s.size() && is_digit(s[k])) ++k;
        return k;
    }();
    i = int_len;
    std::size_t frac_len = 0, frac_begin = 0;
    if (i < s.size() && s[i] == '.') {
        frac_begin = ++i;
        while (i < s.size() && is_digit(s[i])) ++i;
        frac_len = i - frac_begin;
    }
    if (int_len + frac_len == 0) return false;  // a numeral needs a digit
    long long explicit_exp = 0;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        bool eneg = false;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
            eneg = s[i] == '-';
            ++i;
        }
        if (i >= s.size() || !is_digit(s[i])) return false;  // "1e" is not a numeral
        long long ev = 0;
        while (i < s.size() && is_digit(s[i])) ev = accumulate_exp(ev, s[i++]);
        explicit_exp = eneg ? -ev : ev;
    }
    if (i != s.size()) return false;  // trailing junk ("1 2", "0x", "inf")
    // Decimal exponent of the first significant digit, used only to choose
    // between infinity and zero when the conversion reports out-of-range.
    long long sig_index = -1;
    for (std::size_t k = 0; k < int_len; ++k)
        if (s[k] != '0') { sig_index = static_cast<long long>(k); break; }
    if (sig_index < 0)
        for (std::size_t k = 0; k < frac_len; ++k)
            if (s[frac_begin + k] != '0') {
                sig_index = static_cast<long long>(int_len) + static_cast<long long>(k);
                break;
            }
    const long long mag10 =
        sig_index < 0 ? 0 : static_cast<long long>(int_len) - 1 - sig_index + explicit_exp;
#if CCAMR_NUMBER_HAS_FROM_CHARS
    double v = 0.0;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), v,
                                     std::chars_format::general);
    if (res.ptr != s.data() + s.size()) return false;
    if (res.ec == std::errc::result_out_of_range) {
        out = mag10 > 0 ? HUGE_VAL : 0.0;  // "1e999" -> inf, "1e-999" -> 0.0
        return true;
    }
    if (res.ec != std::errc()) return false;
    out = v;
    return true;
#else
    // Portable fallback: no correctly-rounded decimal conversion available.
    long double acc = 0.0L;
    for (std::size_t k = 0; k < int_len; ++k)
        acc = acc * 10.0L + static_cast<long double>(s[k] - '0');
    long double scale = 1.0L;
    for (std::size_t k = 0; k < frac_len; ++k) {
        scale /= 10.0L;
        acc += static_cast<long double>(s[frac_begin + k] - '0') * scale;
    }
    out = static_cast<double>(std::scalbnl(acc, static_cast<int>(
              std::max<long long>(-4000, std::min<long long>(4000, explicit_exp)))));
    if (!std::isfinite(out)) out = explicit_exp > 0 ? HUGE_VAL : 0.0;
    return true;
#endif
}

}  // namespace number_detail

/// Full Lua numeral grammar: `str2int`, else decimal/hex float, else nil.
inline Number str2num(std::string_view text) noexcept {
    const std::string_view s = number_detail::trim(text);
    if (s.empty()) return Number{};
    std::int64_t iv = 0;
    if (number_detail::parse_integer(s, iv)) return Number{NumKind::integer, iv, 0.0};
    std::string_view body = s;
    const bool neg = number_detail::take_sign(body);
    if (body.empty()) return Number{};
    double dv = 0.0;
    const bool ok = number_detail::has_hex_prefix(body)
                        ? number_detail::parse_hex_float(body, dv)
                        : number_detail::parse_dec_float(body, dv);
    if (!ok) return Number{};
    return Number{NumKind::floating, 0, neg ? -dv : dv};
}

/// Integer-only conversion (used by lexer/literal and coercion paths).
inline bool str2int(std::string_view text, std::int64_t& out) noexcept {
    return number_detail::parse_integer(text, out);
}

/// Float-only conversion; integer spellings are also accepted (like `l_str2d`).
inline bool str2float(std::string_view text, double& out) noexcept {
    const Number n = str2num(text);
    if (n.kind == NumKind::none) return false;
    out = n.kind == NumKind::integer ? static_cast<double>(n.integer) : n.real;
    return true;
}

/// `tonumber(s, base)` for base 2..36: integer digits only, wrapping like Lua.
inline bool str2int_base(std::string_view text, int base, std::int64_t& out) noexcept {
    if (base < 2 || base > 36) return false;
    std::string_view s = number_detail::trim(text);
    if (s.empty()) return false;
    bool neg = false;
    if (s[0] == '-' || s[0] == '+') {
        neg = s[0] == '-';
        s.remove_prefix(1);
    }
    if (s.empty() || !number_detail::is_alnum(s[0])) return false;
    std::uint64_t acc = 0;
    std::size_t used = 0;
    for (const char c : s) {
        if (!number_detail::is_alnum(c)) break;
        const int digit = number_detail::is_digit(c)
                              ? c - '0'
                              : (c >= 'a' ? c - 'a' + 10 : c - 'A' + 10);
        if (digit >= base) return false;  // invalid numeral for this base
        acc = acc * static_cast<std::uint64_t>(base) + static_cast<std::uint64_t>(digit);
        ++used;
    }
    if (used == 0) return false;
    if (!number_detail::trim(s.substr(used)).empty()) return false;  // trailing junk
    out = number_detail::bits_to_signed(neg ? std::uint64_t(0) - acc : acc);
    return true;
}

/// Exact float -> integer conversion (Lua `luaV_flttointeger`, mode F2Ieq).
inline bool float_to_integer(double v, std::int64_t& out) noexcept {
    if (!(v >= -9223372036854775808.0 && v < 9223372036854775808.0)) return false;
    const double f = std::floor(v);
    if (f != v) return false;
    out = static_cast<std::int64_t>(f);
    return true;
}

/// Lua `lua_integer2str`: exact decimal, no printf, INT64_MIN safe.
inline std::string num2str(std::int64_t v) {
    std::uint64_t u = static_cast<std::uint64_t>(v);
    const bool neg = v < 0;
    if (neg) u = std::uint64_t(0) - u;
    char buf[24];
    std::size_t n = 0;
    do {
        buf[n++] = static_cast<char>('0' + static_cast<int>(u % 10u));
        u /= 10u;
    } while (u != 0);
    std::string s;
    s.reserve(n + (neg ? 1 : 0));
    if (neg) s.push_back('-');
    while (n > 0) s.push_back(buf[--n]);
    return s;
}

/// Lua `lua_number2str` ("%.14g") plus the ".0" rule for integer-looking floats.
inline std::string num2str(double v) {
    char buf[64];
    std::size_t len = 0;
#if CCAMR_NUMBER_HAS_FROM_CHARS
    const auto res = std::to_chars(buf, buf + sizeof buf - 2, v,
                                   std::chars_format::general, 14);
    if (res.ec == std::errc()) {
        len = static_cast<std::size_t>(res.ptr - buf);
    } else {
        len = 0;
    }
#else
    len = 0;
#endif
    if (len == 0) {
        // Fallback only; printf is locale-dependent, so fix the separator up.
        const int written = std::snprintf(buf, sizeof buf, "%.14g", v);
        len = written > 0 ? static_cast<std::size_t>(written) : 0;
        for (std::size_t k = 0; k < len; ++k)
            if (buf[k] == ',') buf[k] = '.';
    }
    std::string s(buf, len);
    if (!s.empty() && s.find_first_not_of("-0123456789") == std::string::npos) {
        s += ".0";  // Lua keeps float identity visible in output
    }
    return s;
}

/// Hexadecimal float text compatible with C's "%a" and Lua's number2strx.
inline std::string num2str_hex(double v) {
    char buf[64];
    std::size_t len = 0;
#if CCAMR_NUMBER_HAS_FROM_CHARS
    const auto res = std::to_chars(buf, buf + sizeof buf - 1, v, std::chars_format::hex);
    if (res.ec == std::errc()) len = static_cast<std::size_t>(res.ptr - buf);
#endif
    if (len == 0) {
        const int written = std::snprintf(buf, sizeof buf, "%a", v);
        len = written > 0 ? static_cast<std::size_t>(written) : 0;
        for (std::size_t k = 0; k < len; ++k)
            if (buf[k] == ',') buf[k] = '.';
    }
    std::string s(buf, len);
    if (std::isfinite(v)) {  // inf/nan print without a prefix, as in C's "%a"
        const bool neg = !s.empty() && s[0] == '-';
        s.insert(neg ? std::size_t(1) : std::size_t(0), "0x");
    }
    return s;
}

}  // namespace ccamr
