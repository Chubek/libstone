#pragma once
/// @implstring Lua 5.4's `utf8` library: strict and lax decoding with Lua's
/// exact validity rules (`utf8_decode`), `char`, `codepoint`, `len` (including
/// the nil+position failure result), `offset`, `codes` and `charpattern`.
/// `codes` returns a real iterator function plus its string and start position
/// (the iterator is stateless: the control variable is the position), and
/// honours the optional `lax` argument; without an attached VM no function
/// value can be produced and it raises `ErrorKind::unsupported`.
#include "stdlib.hpp"

namespace ccamr::stdlib::utf8 {
namespace u {

constexpr std::uint32_t kMaxUnicode = 0x10FFFFu;
constexpr std::uint32_t kMaxUtf = 0x7FFFFFFFu;

inline bool is_cont(unsigned char c) noexcept { return (c & 0xC0u) == 0x80u; }

/// Lua's `utf8_decode`: returns the byte length, or 0 when invalid.
inline std::size_t decode(const char* s, std::size_t len, std::uint32_t& value, bool strict) {
    if (len == 0) return 0;
    const unsigned char c0 = static_cast<unsigned char>(s[0]);
    std::uint32_t res = 0;
    std::size_t consumed = 0;
    if (c0 < 0x80u) {
        res = c0;
        consumed = 1;
    } else {
        static constexpr std::uint32_t limits[] = {~0u, 0x80u, 0x800u, 0x10000u, 0x200000u,
                                                   0x4000000u};
        unsigned int c = c0;
        int count = 0;
        for (; (c & 0x40u) != 0; c <<= 1) {
            ++count;
            if (count >= 6 || static_cast<std::size_t>(count) >= len) return 0;
            const unsigned char cc = static_cast<unsigned char>(s[count]);
            if (!is_cont(cc)) return 0;
            res = (res << 6) | (cc & 0x3Fu);
        }
        res |= static_cast<std::uint32_t>(c & 0x7Fu) << (count * 5);
        if (res > kMaxUtf || res < limits[count]) return 0;
        consumed = static_cast<std::size_t>(count) + 1;
    }
    if (strict) {
        if (res > kMaxUnicode || (res >= 0xD800u && res <= 0xDFFFu)) return 0;
    }
    value = res;
    return consumed;
}

inline std::string encode(std::uint32_t code) {
    std::string out;
    if (code < 0x80u) {
        out.push_back(static_cast<char>(code));
    } else {
        char buf[6];
        int n = 0;
        std::uint32_t mfb = 0x3F;  // maximum that fits in first byte
        do {
            buf[6 - ++n] = static_cast<char>(0x80u | (code & 0x3Fu));
            code >>= 6;
            mfb >>= 1;
        } while (code > mfb);
        buf[6 - ++n] = static_cast<char>((~mfb << 1) | code);
        out.assign(buf + 6 - n, static_cast<std::size_t>(n));
    }
    return out;
}

/// Lua's `u_posrelat`: negative positions count from the end.
inline std::int64_t posrelat(std::int64_t pos, std::size_t len) {
    if (pos >= 0) return pos;
    if (0u - static_cast<std::uint64_t>(pos) > len) return 0;
    return static_cast<std::int64_t>(len) + pos + 1;
}

}  // namespace u

inline ResultList char_fn(State&, std::span<const Value> args, Span where) {
    std::string out;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::int64_t code = stdlib::detail::check_integer(args, i, "char", where);
        if (code < 0 || static_cast<std::uint64_t>(code) > u::kMaxUtf)
            stdlib::detail::arg_error(where, "char", i + 1, "value out of range");
        out += u::encode(static_cast<std::uint32_t>(code));
    }
    return ResultList{Value(std::move(out))};
}

inline ResultList codepoint_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "codepoint";
    const std::string s = stdlib::detail::check_string(args, 0, f, where);
    const std::int64_t posi = stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 1, f, 1, where), s.size());
    const std::int64_t pose =
        stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 2, f, posi, where), s.size());
    const bool lax = stdlib::detail::opt_boolean(args, 3, false);
    if (posi < 1 || posi > stdlib::detail::size_as_integer(s.size()))
        stdlib::detail::arg_error(where, f, 2, "out of bounds");
    if (pose > stdlib::detail::size_as_integer(s.size())) stdlib::detail::arg_error(where, f, 3, "out of bounds");
    ResultList out;
    std::int64_t pos = posi;
    while (pos <= pose) {
        std::uint32_t code = 0;
        const std::size_t used = u::decode(s.data() + (pos - 1), s.size() - (pos - 1), code,
                                                !lax);
        if (used == 0) stdlib::detail::runtime_error(where, "invalid UTF-8 code");
        out.push_back(Value(static_cast<std::int64_t>(code)));
        pos += static_cast<std::int64_t>(used);
    }
    return out;
}

inline ResultList len_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "len";
    const std::string s = stdlib::detail::check_string(args, 0, f, where);
    std::int64_t posi = stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 1, f, 1, where), s.size());
    const std::int64_t posj =
        stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 2, f, -1, where), s.size());
    const bool lax = stdlib::detail::opt_boolean(args, 3, false);
    if (posi < 1 || posi > stdlib::detail::size_as_integer(s.size()) + 1)
        stdlib::detail::arg_error(where, f, 2, "initial position out of bounds");
    if (posj > stdlib::detail::size_as_integer(s.size()))
        stdlib::detail::arg_error(where, f, 3, "final position out of bounds");
    std::int64_t count = 0;
    while (posi <= posj) {
        std::uint32_t code = 0;
        const std::size_t used =
            u::decode(s.data() + (posi - 1), s.size() - (posi - 1), code, !lax);
        if (used == 0) return ResultList{Value(), Value(posi)};
        posi += static_cast<std::int64_t>(used);
        ++count;
    }
    return ResultList{Value(count)};
}

inline ResultList offset_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "offset";
    const std::string s = stdlib::detail::check_string(args, 0, f, where);
    const std::int64_t len = stdlib::detail::size_as_integer(s.size());
    std::int64_t n = stdlib::detail::check_integer(args, 1, f, where);
    const std::int64_t default_pos = n >= 0 ? 1 : len + 1;
    std::int64_t pos = stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 2, f, default_pos, where),
                                        s.size());
    if (pos < 1 || pos - 1 > len) stdlib::detail::arg_error(where, f, 3, "position out of bounds");
    --pos;  // 0-based
    if (n == 0) {
        while (pos > 0 && u::is_cont(static_cast<unsigned char>(s[static_cast<std::size_t>(pos)])))
            --pos;
    } else {
        if (pos < len && u::is_cont(static_cast<unsigned char>(s[static_cast<std::size_t>(pos)])))
            stdlib::detail::runtime_error(where, "initial position is a continuation byte");
        if (n < 0) {
            while (n < 0 && pos > 0) {
                do {
                    --pos;
                } while (pos > 0 &&
                         u::is_cont(static_cast<unsigned char>(s[static_cast<std::size_t>(pos)])));
                ++n;
            }
        } else {
            --n;
            while (n > 0 && pos < len) {
                do {
                    ++pos;
                } while (u::is_cont(static_cast<unsigned char>(s[static_cast<std::size_t>(pos)])));
                --n;
            }
        }
    }
    if (n == 0) return ResultList{Value(pos + 1)};
    return ResultList{Value()};
}

/// `utf8.codes(s [, lax])`: returns the iterator, the string and the initial
/// position 0. A leading continuation byte is rejected exactly as Lua does.
inline ResultList codes_fn(State& state, std::span<const Value> args, Span where) {
    const std::string s = stdlib::detail::check_string(args, 0, "codes", where);
    const bool lax = stdlib::detail::opt_boolean(args, 1, false);
    if (!s.empty() && u::is_cont(static_cast<unsigned char>(s[0])))
        stdlib::detail::arg_error(where, "codes", 1, "invalid UTF-8 code");
    const char* name = lax ? native_seams::kIterUtf8Lax : native_seams::kIterUtf8;
    return ResultList{native_seams::callable(state, name, where), Value(s),
                      Value(std::int64_t(0))};
}

/// Iterator half of `utf8.codes`: `(s, p) -> next position, codepoint`.
/// Stateless: the control variable *is* the position. `strict` follows Lua's
/// `iter_auxstrict`/`iter_auxlax` split, so a lax loop passes raw bytes through
/// as code points while the strict default raises "invalid UTF-8 code".
inline ResultList codes_iter_fn(State& state, std::span<const Value> args, Span where,
                               bool strict) {
    (void)state;
    const std::string s = stdlib::detail::check_string(args, 0, "codes", where);
    const std::int64_t len = stdlib::detail::size_as_integer(s.size());
    std::int64_t n = stdlib::detail::opt_integer(args, 1, "codes", 0, where);
    if (n < 0) n = 0;
    if (n < len) {
        while (n < len && u::is_cont(static_cast<unsigned char>(s[static_cast<std::size_t>(n)])))
            ++n;
    }
    if (n >= len) return ResultList{};
    std::uint32_t code = 0;
    const std::size_t used =
        u::decode(s.data() + n, s.size() - static_cast<std::size_t>(n), code, strict);
    if (used == 0 || (static_cast<std::size_t>(n) + used < s.size() &&
                      u::is_cont(static_cast<unsigned char>(s[static_cast<std::size_t>(n) + used]))))
        stdlib::detail::runtime_error(where, "invalid UTF-8 code");
    return ResultList{Value(n + 1), Value(static_cast<std::int64_t>(code))};
}

/// `utf8.charpattern` as Lua defines it, including its leading NUL byte.
inline std::string charpattern() { return std::string("[\0-\x7F\xC2-\xFD][\x80-\xBF]*", 14); }

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args, Span where,
                     ResultList& out) {
    if (name == "utf8.char") { out = char_fn(state, args, where); return true; }
    if (name == "utf8.codepoint") { out = codepoint_fn(state, args, where); return true; }
    if (name == "utf8.len") { out = len_fn(state, args, where); return true; }
    if (name == "utf8.offset") { out = offset_fn(state, args, where); return true; }
    if (name == "utf8.codes") { out = codes_fn(state, args, where); return true; }
    return false;
}

}  // namespace ccamr::stdlib::utf8
