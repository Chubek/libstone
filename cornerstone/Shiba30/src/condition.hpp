#pragma once
#include "tokens.hpp"
#include <charconv>
#include <climits>
#include <type_traits>

// Preprocessing expressions use intmax_t / uintmax_t. Keep the bit pattern
// unsigned during arithmetic and keep the type even in a skipped operand.
namespace pp {
struct Integer {
    uint64_t bits;
    bool uns = false;
    explicit operator bool() const { return bits != 0; }
};
inline Integer constant(string s, bool character_constant = false) {
    if (character_constant) {
        size_t prefix = s.find('\'');
        require(prefix != string::npos && s.back() == '\'' &&
                    one(string_view(s).substr(0, prefix), {"", "L", "u", "U", "u8"}),
                "invalid character constant");
        size_t i = prefix + 1, count = 0;
        uint64_t value = 0;
        require(i + 1 < s.size(), "empty character constant");
        while (i + 1 < s.size()) {
            uint32_t c = (unsigned char)s[i++];
            bool numeric_escape = false;
            if (c == '\\') {
                require(i + 1 < s.size(), "missing escape");
                c = s[i++];
                auto p = string_view("abfnrtv").find(char(c));
                if (p != string::npos)
                    c = "\a\b\f\n\r\t\v"[p];
                else if (c == 'x' || c == 'o' || c == 'u' || c == 'U' || (c >= '0' && c <= '7')) {
                    bool oct = c >= '0' && c <= '7';
                    if (oct) --i;
                    bool braced = !oct && i < s.size() - 1 && s[i] == '{';
                    require(c != 'o' || braced, "invalid escape");
                    if (braced) ++i;
                    size_t n = braced ? s.size() : oct ? 3 : c == 'u' ? 4 : c == 'U' ? 8 : s.size();
                    auto start = i;
                    int base = oct || c == 'o' ? 8 : 16;
                    bool ucn = c == 'u' || c == 'U';
                    numeric_escape = !ucn;
                    auto r = std::from_chars(s.data() + i, s.data() + std::min(s.size() - 1, i + n), c, base);
                    require(r.ec == std::errc{}, "invalid escape");
                    i = r.ptr - s.data();
                    require(!ucn || braced || i - start == n, "invalid universal character name");
                    if (braced) {
                        require(i < s.size() - 1 && s[i] == '}', "invalid braced escape");
                        ++i;
                    }
                    if (ucn)
                        require(c <= 0x10ffff && !(c >= 0xd800 && c <= 0xdfff),
                                "invalid universal character name");
                } else {
                    require(one(string_view(s).substr(i - 1, 1), {"'", "\"", "?", "\\"}),
                            "invalid escape");
                }
            } else if (c >= 0x80) {
                unsigned length = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc2 ? 2 : 0;
                require(length && c <= 0xf4, "invalid UTF-8 character");
                c &= (1u << (7 - length)) - 1;
                for (unsigned j = 1; j < length; ++j) {
                    require(i < s.size() - 1 && ((unsigned char)s[i] & 0xc0) == 0x80,
                            "invalid UTF-8 character");
                    c = (c << 6) | ((unsigned char)s[i++] & 0x3f);
                }
                require(c >= (length == 2 ? 0x80u : length == 3 ? 0x800u : 0x10000u) &&
                            c <= 0x10ffff && !(c >= 0xd800 && c <= 0xdfff),
                        "invalid UTF-8 character");
            }
            if (prefix == 0)
                require(c <= UCHAR_MAX, "character not representable in one byte");
            else if (s.starts_with("u8"))
                require(c <= (numeric_escape ? 0xffu : 0x7fu),
                        "character not representable in UTF-8");
            else if (s[0] == 'u')
                require(c <= 0xffff,
                        "character not representable in UTF-16");
            value = (value << 8) | c;
            ++count;
        }
        require(prefix == 0 || count == 1, "multiple characters in wide character constant");
        if (prefix == 0 && count == 1 && value <= UCHAR_MAX)
            value = uint64_t(static_cast<char>(value));
        return {value, prefix != 0 && (s[0] != 'L' || std::is_unsigned_v<wchar_t>)};
    }
    string original = s;
    for (char &c : s)
        c = char(tolower((unsigned char)c));
    int base = s.starts_with("0x") ? 16 : s.starts_with("0b") ? 2 : s.starts_with("0") ? 8 : 10;
    size_t start = base == 16 || base == 2 ? 2 : 0;
    auto digits = string_view("0123456789abcdef").substr(0, base);
    for (size_t i = s.find('\''); i != string::npos; i = s.find('\'', i + 1))
        require(i > start && i + 1 < s.size() &&
                    digits.find(s[i - 1]) != string::npos &&
                    digits.find(s[i + 1]) != string::npos,
                "invalid digit separator in #if");
    std::erase(s, '\'');
    uint64_t v;
    auto r = std::from_chars(s.data() + start, s.data() + s.size(), v, base);
    string_view tail(r.ptr, s.data() + s.size() - r.ptr);
    // Digit separators were removed from s, so use the suffix itself from
    // the end of the original spelling.
    string_view original_tail = string_view(original).substr(original.size() - tail.size());
    require(r.ec == std::errc{} &&
                one(tail, {"", "u", "l", "ul", "lu", "ll", "ull", "llu", "wb", "uwb", "wbu"}) &&
                original_tail.find("lL") == string_view::npos &&
                original_tail.find("Ll") == string_view::npos &&
                original_tail.find("wB") == string_view::npos &&
                original_tail.find("Wb") == string_view::npos,
            "invalid preprocessing integer: " + s);
    bool explicit_unsigned = tail.find('u') != string_view::npos;
    require(v <= INT64_MAX || explicit_unsigned || (base != 10 && tail.find("wb") == string_view::npos),
            "signed preprocessing integer out of range");
    return {v, explicit_unsigned || v > INT64_MAX};
}
class Condition {
    const Tokens &t;
    size_t i = 0;
    bool eat(string_view s) {
        if (i == t.size() || !t[i].is(s)) return false;
        ++i;
        return true;
    }
    Integer expr(int min, bool live, int depth) {
        require(depth < 192 && i < t.size(), "invalid or deeply nested #if expression");
        auto a = t[i++];
        Integer v{0};
        if (a.is("(")) {
            v = expr(1, live, depth + 1);
            require(eat(")"), "unbalanced #if expression");
        } else if (one(a.s, {"+", "-", "!", "~"})) {
            v = expr(14, live, depth + 1);
            if (a.is("!"))
                v = {live && !v};
            else if (live && a.is("-"))
                v.bits = -v.bits;
            else if (live && a.is("~"))
                v.bits = ~v.bits;
        } else if (a.kind == ident)
            v = {a.is("true")};
        else {
            require(a.kind == number || a.kind == character, "expected integer in #if");
            v = constant(a.s, a.kind == character);
        }
        if (!live) v.bits = 0;
        while (i < t.size() && precedence(t[i].s) >= min) {
            auto op = t[i++].s;
            int p = precedence(op);
            if (op == "?") {
                auto yes = expr(1, live && v, depth + 1);
                require(eat(":"), "missing ':' in #if");
                auto no = expr(3, live && !v, depth + 1);
                v = {v ? yes.bits : no.bits, yes.uns || no.uns};
                continue;
            }
            require(p > 3 || (p == 1 && !live), "invalid operator in #if");
            auto rhs = expr(p + 1, live && !(op == "&&" && !v) && !(op == "||" && v), depth + 1);
            auto x = v.bits, y = rhs.bits;
            bool u = v.uns || rhs.uns;
            if (!live) {
                // Skipped operands still determine the type of an enclosing ?:.
                if (op == ",")
                    v.uns = rhs.uns;
                else if (p != 11)
                    v.uns = u && ((p >= 6 && p <= 8) || p >= 12); // Bitwise and arithmetic
                continue;
            }
            bool less = u ? x < y : int64_t(x) < int64_t(y);
            if (op == "&&")
                v = {x && y};
            else if (op == "||")
                v = {x || y};
            else if (op == "==")
                v = {x == y};
            else if (op == "!=")
                v = {x != y};
            else if (op == "<")
                v = {less};
            else if (op == ">")
                v = {!less && x != y};
            else if (op == "<=")
                v = {less || x == y};
            else if (op == ">=")
                v = {!less};
            else if (op == "&")
                v = {x & y, u};
            else if (op == "|")
                v = {x | y, u};
            else if (op == "^")
                v = {x ^ y, u};
            else if (op == "+")
                v = {x + y, u};
            else if (op == "-")
                v = {x - y, u};
            else if (op == "*")
                v = {x * y, u};
            else if (op == "<<" || op == ">>") {
                require(y < 64, "invalid shift count in #if");
                if (op == "<<")
                    v.bits = x << y;
                else
                    v.bits = v.uns ? x >> y : uint64_t(int64_t(x) >> y);
            } else {
                require(y != 0, "division by zero in #if");
                require(u || x != (1ULL << 63) || y != UINT64_MAX, "division overflow in #if");
                if (op == "/")
                    v = {u ? x / y : uint64_t(int64_t(x) / int64_t(y)), u};
                else
                    v = {u ? x % y : uint64_t(int64_t(x) % int64_t(y)), u};
            }
        }
        return v;
    }

  public:
    explicit Condition(const Tokens &ts) : t(ts) {}
    uint64_t eval() {
        auto v = expr(3, true, 0);
        require(i == t.size(), "trailing tokens in #if");
        return v.bits;
    }
};
} // namespace pp
