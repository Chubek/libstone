#pragma once
/// @implstring Lua 5.4's `string` library: the full pattern matcher ported from
/// lstrlib.c (`%b`, `%f`, anchors, `-`/`*`/`+`/`?`, bracket classes, capture
/// groups and position captures, Lua's exact malformed-pattern errors), plus
/// `byte`, `char`, `find`, `match`, `gsub`, `len`, `lower`, `upper`, `rep`,
/// `reverse`, `sub` and `format`. With a VM, `gmatch` yields a native closure
/// capturing its matching state, and `gsub` supports calling Lua replacements
/// and ordinary (metamethod-aware) table access. `pack`/`packsize`/`unpack` implement Lua 5.4's byte
/// format rules including endianness, alignment and size overflow checks.
#include "stdlib.hpp"

namespace ccamr::stdlib::string {
namespace pat {

constexpr char kEsc = '%';
constexpr std::ptrdiff_t kCapUnfinished = -1;
constexpr std::ptrdiff_t kCapPosition = -2;
constexpr std::size_t kMaxCaptures = 32;
constexpr std::size_t kMaxMatchCalls = 200;

// ASCII classification (locale independent, so results are deterministic).
inline bool c_alpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool c_digit(int c) { return c >= '0' && c <= '9'; }
inline bool c_alnum(int c) { return c_alpha(c) || c_digit(c); }
inline bool c_cntrl(int c) { return c < 32 || c == 127; }
inline bool c_graph(int c) { return c > 32 && c < 127; }
inline bool c_lower(int c) { return c >= 'a' && c <= 'z'; }
inline bool c_upper(int c) { return c >= 'A' && c <= 'Z'; }
inline bool c_punct(int c) { return c_graph(c) && !c_alnum(c); }
inline bool c_space(int c) { return c == ' ' || (c >= 9 && c <= 13); }
inline bool c_xdigit(int c) { return c_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

inline bool is_special(char c) {
    switch (c) {
    case '^': case '$': case '*': case '+': case '?': case '.': case '(': case '[':
    case '%': case '-':
        return true;
    default:
        return false;
    }
}

struct Capture {
    std::ptrdiff_t init = 0;
    std::ptrdiff_t len = 0;
};

/// Pattern-matching state; `src` and `pat` must outlive it.
struct MatchState {
    const char* src_init = nullptr;
    const char* src_end = nullptr;
    const char* pat_end = nullptr;
    const char* p = nullptr;
    std::size_t level = 0;
    std::size_t matchdepth = kMaxMatchCalls;
    Span where{};
    Capture capture[kMaxCaptures] = {};

    [[noreturn]] void fail(const std::string& message) const { throw Error(where, message); }
    Capture& cap(std::size_t i) { return capture[i]; }
    const Capture& completed_capture(std::size_t i) const {
        if (capture[i].len == kCapUnfinished) fail("unfinished capture");
        return capture[i];
    }
};

inline const char* class_end(MatchState& ms, const char* p) {
    switch (*p++) {
    case kEsc:
        if (p == ms.pat_end) ms.fail("malformed pattern (ends with '%')");
        return p + 1;
    case '[':
        if (*p == '^') ++p;
        do {  // look for a ']'
            if (p == ms.pat_end) ms.fail("malformed pattern (missing ']')");
            if (*(p++) == kEsc && p < ms.pat_end) ++p;  // skip escapes like '%]'
        } while (p < ms.pat_end && *p != ']');
        if (p == ms.pat_end) ms.fail("malformed pattern (missing ']')");
        return p + 1;
    default:
        return p;
    }
}

inline bool match_class(int c, int cl) {
    const bool negate = c_upper(cl);
    bool res = false;
    switch (negate ? cl - 'A' + 'a' : cl) {
    case 'a': res = c_alpha(c); break;
    case 'c': res = c_cntrl(c); break;
    case 'd': res = c_digit(c); break;
    case 'g': res = c_graph(c); break;
    case 'l': res = c_lower(c); break;
    case 'p': res = c_punct(c); break;
    case 's': res = c_space(c); break;
    case 'u': res = c_upper(c); break;
    case 'w': res = c_alnum(c); break;
    case 'x': res = c_xdigit(c); break;
    case 'z': res = c == 0; break;
    default: return cl == c;
    }
    return negate ? !res : res;
}

inline bool match_bracket_class(int c, const char* p, const char* ec) {
    bool sig = true;
    if (*(p + 1) == '^') {
        sig = false;
        ++p;
    }
    while (++p < ec) {
        if (*p == kEsc) {
            ++p;
            if (match_class(c, static_cast<unsigned char>(*p))) return sig;
        } else if (*(p + 1) == '-' && p + 2 < ec) {
            p += 2;
            if (static_cast<unsigned char>(*(p - 2)) <= c &&
                c <= static_cast<unsigned char>(*p))
                return sig;
        } else if (static_cast<unsigned char>(*p) == c) {
            return sig;
        }
    }
    return !sig;
}

inline bool single_match(MatchState& ms, const char* s, const char* p, const char* ep) {
    if (s >= ms.src_end) return false;
    const int c = static_cast<unsigned char>(*s);
    switch (*p) {
    case '.': return true;
    case kEsc: return match_class(c, static_cast<unsigned char>(*(p + 1)));
    case '[': return match_bracket_class(c, p, ep - 1);
    default: return static_cast<unsigned char>(*p) == c;
    }
}

inline const char* match_balance(MatchState& ms, const char* s, const char* p) {
    if (p >= ms.pat_end - 1) ms.fail("malformed pattern (missing arguments to '%b')");
    if (s >= ms.src_end || *s != *p) return nullptr;
    const int b = static_cast<unsigned char>(*p);
    const int e = static_cast<unsigned char>(*(p + 1));
    std::ptrdiff_t cont = 1;
    while (++s < ms.src_end) {
        if (static_cast<unsigned char>(*s) == e) {
            if (--cont == 0) return s + 1;
        } else if (static_cast<unsigned char>(*s) == b) {
            ++cont;
        }
    }
    return nullptr;
}

inline const char* do_match(MatchState& ms, const char* s, const char* p);

inline const char* max_expand(MatchState& ms, const char* s, const char* p, const char* ep) {
    std::ptrdiff_t i = 0;
    while (single_match(ms, s + i, p, ep)) ++i;
    while (i >= 0) {
        const char* res = do_match(ms, s + i, ep + 1);
        if (res != nullptr) return res;
        --i;
    }
    return nullptr;
}

inline const char* min_expand(MatchState& ms, const char* s, const char* p, const char* ep) {
    for (;;) {
        const char* res = do_match(ms, s, ep + 1);
        if (res != nullptr) return res;
        if (single_match(ms, s, p, ep)) ++s;
        else return nullptr;
    }
}

inline const char* start_capture(MatchState& ms, const char* s, const char* p,
                                 std::ptrdiff_t what) {
    const std::size_t level = ms.level;
    if (level >= kMaxCaptures) ms.fail("too many captures");
    ms.cap(level).len = what;
    ms.cap(level).init = s - ms.src_init;
    ms.level = level + 1;
    const char* res = do_match(ms, s, p);
    if (res == nullptr) --ms.level;  // undo capture
    return res;
}

inline std::int32_t check_capture(MatchState& ms, std::int32_t l) {
    l -= '1';
    if (l < 0 || static_cast<std::size_t>(l) >= ms.level ||
        ms.cap(static_cast<std::size_t>(l)).len == kCapUnfinished)
        ms.fail("invalid capture index %" + std::to_string(l + 1));
    return l;
}

inline std::int32_t capture_to_close(MatchState& ms) {
    std::size_t level = ms.level;
    while (level > 0) {
        --level;
        if (ms.cap(level).len == kCapUnfinished) return static_cast<std::int32_t>(level);
    }
    ms.fail("invalid pattern capture");
}

inline const char* end_capture(MatchState& ms, const char* s, const char* p) {
    const std::int32_t l = capture_to_close(ms);
    Capture& capture = ms.cap(static_cast<std::size_t>(l));
    capture.len = (s - ms.src_init) - capture.init;
    const char* res = do_match(ms, s, p);
    if (res == nullptr) capture.len = kCapUnfinished;
    return res;
}

inline const char* match_capture(MatchState& ms, const char* s, std::int32_t l) {
    l = check_capture(ms, l);
    const Capture& c = ms.cap(static_cast<std::size_t>(l));
    const std::size_t len = static_cast<std::size_t>(c.len);
    if (static_cast<std::size_t>(ms.src_end - s) >= len &&
        std::memcmp(ms.src_init + c.init, s, len) == 0)
        return s + len;
    return nullptr;
}

inline const char* do_match(MatchState& ms, const char* s, const char* p) {
    if (ms.matchdepth-- == 0) ms.fail("pattern too complex");
    for (;;) {
        if (p == ms.pat_end) {
            ++ms.matchdepth;
            return s;
        }
        switch (*p) {
        case '(': {
            const char* res;
            if (*(p + 1) == ')') res = start_capture(ms, s, p + 2, kCapPosition);
            else res = start_capture(ms, s, p + 1, kCapUnfinished);
            ++ms.matchdepth;
            return res;
        }
        case ')': {
            const char* res = end_capture(ms, s, p + 1);
            ++ms.matchdepth;
            return res;
        }
        case '$': {
            if (p + 1 == ms.pat_end) {
                ++ms.matchdepth;
                return s == ms.src_end ? s : nullptr;
            }
            break;  // '$' elsewhere is a literal
        }
        case kEsc: {
            switch (*(p + 1)) {
            case 'b': {
                s = match_balance(ms, s, p + 2);
                if (s != nullptr) {
                    p += 4;
                    continue;
                }
                ++ms.matchdepth;
                return nullptr;
            }
            case 'f': {
                p += 2;
                if (*p != '[') ms.fail("missing '[' after '%f' in pattern");
                const char* ep = class_end(ms, p);
                const int previous =
                    s == ms.src_init ? 0 : static_cast<unsigned char>(*(s - 1));
                const int current = s == ms.src_end ? 0 : static_cast<unsigned char>(*s);
                if (!match_bracket_class(previous, p, ep - 1) &&
                    match_bracket_class(current, p, ep - 1)) {
                    p = ep;
                    continue;
                }
                ++ms.matchdepth;
                return nullptr;
            }
            case '0': case '1': case '2': case '3': case '4':
            case '5': case '6': case '7': case '8': case '9': {
                s = match_capture(ms, s, static_cast<unsigned char>(*(p + 1)));
                if (s != nullptr) {
                    p += 2;
                    continue;
                }
                ++ms.matchdepth;
                return nullptr;
            }
            default:
                break;  // default single match
            }
            break;
        }
        default:
            break;
        }
        const char* ep = class_end(ms, p);
        if (!single_match(ms, s, p, ep)) {
            if (*ep == '*' || *ep == '?' || *ep == '-') {
                p = ep + 1;  // accept empty
                continue;
            }
            ++ms.matchdepth;
            return nullptr;
        }
        switch (*ep) {
        case '?': {
            const char* res = do_match(ms, s + 1, ep + 1);
            if (res != nullptr) {
                ++ms.matchdepth;
                return res;
            }
            p = ep + 1;
            continue;
        }
        case '+':
            ++s;
            [[fallthrough]];
        case '*':
            ++ms.matchdepth;
            return max_expand(ms, s, p, ep);
        case '-':
            ++ms.matchdepth;
            return min_expand(ms, s, p, ep);
        default:
            ++s;
            p = ep;
            continue;
        }
    }
}

/// Result of one match: byte range plus captures.
struct MatchResult {
    bool ok = false;
    std::size_t start = 0;
    std::size_t end = 0;
    std::size_t level = 0;
    Capture capture[kMaxCaptures] = {};
};

inline void push_captures(MatchState& ms, std::size_t level, const char* s, const char* e,
                          ResultList& out, const std::string& whole,
                          bool whole_when_none = true) {
    const std::size_t n = level == 0 ? (whole_when_none ? 1 : 0) : level;
    for (std::size_t i = 0; i < n; ++i) {
        if (level == 0) {
            out.push_back(Value(whole.substr(static_cast<std::size_t>(s - ms.src_init),
                                             static_cast<std::size_t>(e - s))));
        } else if (ms.completed_capture(i).len == kCapPosition) {
            out.push_back(Value(static_cast<std::int64_t>(ms.cap(i).init) + 1));
        } else {
            out.push_back(Value(whole.substr(static_cast<std::size_t>(ms.cap(i).init),
                                             static_cast<std::size_t>(ms.cap(i).len))));
        }
    }
}

}  // namespace pat

using stdlib::detail::one;
using pat::MatchState;

inline std::int64_t posrelat_i(std::int64_t pos, std::size_t len) {
    if (pos > 0) return pos;
    if (pos == 0) return 1;
    if (pos < -static_cast<std::int64_t>(len)) return 1;
    return static_cast<std::int64_t>(len) + pos + 1;
}

inline ResultList len_fn(State&, std::span<const Value> args, Span where) {
    const std::string s = stdlib::detail::check_string(args, 0, "len", where);
    return one(Value(stdlib::detail::size_as_integer(s.size())));
}

inline ResultList sub_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "sub";
    const std::string s = stdlib::detail::check_string(args, 0, f, where);
    const std::int64_t len = stdlib::detail::size_as_integer(s.size());
    std::int64_t i = stdlib::detail::posrelat(stdlib::detail::check_integer(args, 1, f, where), s.size());
    std::int64_t j = stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 2, f, -1, where), s.size());
    if (i < 1) i = 1;
    if (j > len) j = len;
    if (i > j) return one(Value(std::string()));
    return one(Value(s.substr(static_cast<std::size_t>(i - 1), static_cast<std::size_t>(j - i + 1))));
}

inline ResultList upper_fn(State&, std::span<const Value> args, Span where) {
    std::string s = stdlib::detail::check_string(args, 0, "upper", where);
    for (char& c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u >= 'a' && u <= 'z') c = static_cast<char>(u - 'a' + 'A');
    }
    return one(Value(std::move(s)));
}

inline ResultList lower_fn(State&, std::span<const Value> args, Span where) {
    std::string s = stdlib::detail::check_string(args, 0, "lower", where);
    for (char& c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u >= 'A' && u <= 'Z') c = static_cast<char>(u - 'A' + 'a');
    }
    return one(Value(std::move(s)));
}

inline ResultList rep_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "rep";
    const std::string s = stdlib::detail::check_string(args, 0, f, where);
    const std::int64_t n = stdlib::detail::check_integer(args, 1, f, where);
    // `sep` is optional; an absent or nil separator means the empty string.
    const std::string sep = (args.size() > 2 && !args[2].is_nil())
                                ? stdlib::detail::check_string(args, 2, f, where)
                                : std::string();
    if (n <= 0 || (s.empty() && sep.empty())) return one(Value(std::string()));
    constexpr std::uint64_t max_size = std::numeric_limits<int>::max();
    const std::uint64_t piece_limit = max_size / static_cast<std::uint64_t>(n);
    if (s.size() > piece_limit || sep.size() > piece_limit - s.size())
        stdlib::detail::runtime_error(where, "resulting string too large");
    std::string out;
    const auto copies = static_cast<std::size_t>(n);
    out.reserve(copies * s.size() + (copies - 1) * sep.size());
    for (std::int64_t k = 0; k < n; ++k) {
        if (k != 0) out += sep;
        out += s;
    }
    return one(Value(std::move(out)));
}

inline ResultList reverse_fn(State&, std::span<const Value> args, Span where) {
    std::string s = stdlib::detail::check_string(args, 0, "reverse", where);
    std::reverse(s.begin(), s.end());
    return one(Value(std::move(s)));
}

inline ResultList byte_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view f = "byte";
    const std::string s = stdlib::detail::check_string(args, 0, f, where);
    const std::int64_t len = stdlib::detail::size_as_integer(s.size());
    const auto start = stdlib::detail::opt_integer(args, 1, f, 1, where);
    std::int64_t i = stdlib::detail::posrelat(start, s.size());
    std::int64_t j = stdlib::detail::posrelat(stdlib::detail::opt_integer(args, 2, f, start, where), s.size());
    if (i < 1) i = 1;
    if (j > len) j = len;
    ResultList out;
    if (i > j) return out;
    out.reserve(static_cast<std::size_t>(j - i + 1));
    for (std::int64_t k = i; k <= j; ++k)
        out.push_back(Value(static_cast<std::int64_t>(static_cast<unsigned char>(s[static_cast<std::size_t>(k - 1)]))));
    return out;
}

inline ResultList char_fn(State&, std::span<const Value> args, Span where) {
    std::string out;
    out.reserve(args.size());
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::int64_t c = stdlib::detail::check_integer(args, i, "char", where);
        if (c < 0 || c > 255) stdlib::detail::arg_error(where, "char", i + 1, "value out of range");
        out.push_back(static_cast<char>(static_cast<unsigned char>(c)));
    }
    return one(Value(std::move(out)));
}

inline bool no_specials(const std::string& p) {
    for (const char c : p)
        if (pat::is_special(c)) return false;
    return true;
}

/// Shared implementation of `find` and `match` (lstrlib.c `str_find_aux`).
inline ResultList find_aux(State&, std::span<const Value> args, Span where, bool find) {
    const std::string_view f = find ? "find" : "match";
    const std::string subject = stdlib::detail::check_string(args, 0, f, where);
    const std::string pattern = stdlib::detail::check_string(args, 1, f, where);
    const std::int64_t len = stdlib::detail::size_as_integer(subject.size());
    const std::int64_t init = posrelat_i(stdlib::detail::opt_integer(args, 2, f, 1, where), subject.size()) - 1;
    if (init > len) return one(Value());
    if (find && (stdlib::detail::opt_boolean(args, 3, false) || no_specials(pattern))) {
        const std::size_t at = subject.find(pattern, static_cast<std::size_t>(init));
        if (at == std::string::npos) return one(Value());
        return ResultList{Value(stdlib::detail::size_as_integer(at) + 1),
                          Value(stdlib::detail::size_as_integer(at + pattern.size()))};
    }
    MatchState ms;
    ms.where = where;
    const char* p = pattern.data();
    const char* p_end = p + pattern.size();
    ms.pat_end = p_end;
    bool anchor = false;
    if (p < p_end && *p == '^') {
        anchor = true;
        ++p;
    }
    ms.src_init = subject.data();
    ms.src_end = subject.data() + subject.size();
    const char* s1 = subject.data() + init;
    do {
        ms.level = 0;
        ms.matchdepth = pat::kMaxMatchCalls;
        const char* res = pat::do_match(ms, s1, p);
        if (res != nullptr) {
            if (find) {
                ResultList out{Value(static_cast<std::int64_t>(s1 - ms.src_init) + 1),
                               Value(static_cast<std::int64_t>(res - ms.src_init))};
                pat::push_captures(ms, ms.level, s1, res, out, subject, false);
                return out;
            }
            ResultList out;
            pat::push_captures(ms, ms.level, s1, res, out, subject);
            return out;
        }
    } while (s1++ < ms.src_end && !anchor);
    return one(Value());
}

inline ResultList find_fn(State& s, std::span<const Value> a, Span w) { return find_aux(s, a, w, true); }
inline ResultList match_fn(State& s, std::span<const Value> a, Span w) { return find_aux(s, a, w, false); }

/// `string.gmatch(s, p [, init])`: returns an iterator with heap-owned state.
inline ResultList gmatch_fn(State& state, std::span<const Value> args, Span where) {
    const std::string subject = stdlib::detail::check_string(args, 0, "gmatch", where);
    const std::string pattern = stdlib::detail::check_string(args, 1, "gmatch", where);
    const std::int64_t len = stdlib::detail::size_as_integer(subject.size());
    std::int64_t pos = posrelat_i(stdlib::detail::opt_integer(args, 2, "gmatch", 1, where),
                                 subject.size()) -
                      1;
    if (pos > len) pos = len + 1;
    const auto* closure = state.find_multi_function(native_seams::kGmatchClosure);
    const Value iter = closure == nullptr
                           ? native_seams::callable(state, native_seams::kIterGmatch, where) : Value();
    if (!stdlib::detail::table_seam_present(state))
        stdlib::detail::unsupported(where, "string.gmatch",
                                    "table storage is not attached to this State "
                                    "(__ccamr.table.* seam)");
    const std::array<Value, 4> keys{{Value("s"), Value("p"), Value("pos"), Value("last")}};
    const Value loop_state = stdlib::detail::table_new(state, where);
    stdlib::detail::table_set(state, loop_state, keys[0], Value(subject), where);
    stdlib::detail::table_set(state, loop_state, keys[1], Value(pattern), where);
    stdlib::detail::table_set(state, loop_state, keys[2], Value(pos), where);
    stdlib::detail::table_set(state, loop_state, keys[3], Value(std::int64_t(-1)), where);
    if (closure != nullptr) {
        const Value captured[] = {loop_state};
        return (*closure)(state, std::span<const Value>(captured, 1), where).to_vector();
    }
    return ResultList{iter, loop_state, Value()};
}

/// Iterator half of `string.gmatch`: `(loop-state, control) -> captures`.
/// Every Lua pattern feature (anchors excepted, as in Lua), captures, position
/// captures and `%b` come from the shared matcher.
inline ResultList gmatch_iter_fn(State& state, std::span<const Value> args, Span where) {
    const Value loop_state = stdlib::detail::arg(args, 0);
    if (std::string_view(loop_state.type()) != "table")
        stdlib::detail::arg_error(where, "gmatch", 1, "iterator state expected");
    const Value subject_value = stdlib::detail::table_get(state, loop_state, Value("s"), where);
    const Value pattern_value = stdlib::detail::table_get(state, loop_state, Value("p"), where);
    const Value pos_value = stdlib::detail::table_get(state, loop_state, Value("pos"), where);
    const Value last_value = stdlib::detail::table_get(state, loop_state, Value("last"), where);
    const std::string* subject = subject_value.as_string();
    const std::string* pattern = pattern_value.as_string();
    if (subject == nullptr || pattern == nullptr)
        stdlib::detail::runtime_error(where, "invalid gmatch iterator state");
    std::int64_t pos = 0;
    if (!tointeger(pos_value, pos) || pos < 0) pos = 0;
    if (static_cast<std::uint64_t>(pos) > subject->size()) return {};
    std::int64_t last = -1;
    if (!tointeger(last_value, last)) last = -1;

    MatchState ms;
    ms.where = where;
    ms.pat_end = pattern->data() + pattern->size();
    ms.src_init = subject->data();
    ms.src_end = subject->data() + subject->size();
    const char* src = ms.src_init + pos;
    for (; src <= ms.src_end; ++src) {
        ms.level = 0;
        ms.matchdepth = pat::kMaxMatchCalls;
        const char* e = pat::do_match(ms, src, pattern->data());
        if (e == nullptr) continue;
        const std::int64_t end = static_cast<std::int64_t>(e - ms.src_init);
        if (end == last) continue;  // Lua rejects an empty match at the last end
        stdlib::detail::table_set(state, loop_state, Value("pos"), Value(end), where);
        stdlib::detail::table_set(state, loop_state, Value("last"), Value(end), where);
        ResultList out;
        pat::push_captures(ms, ms.level, src, e, out, *subject);
        return out;
    }
    // Exhausted: remember the end so repeated calls stay cheap and stable.
    stdlib::detail::table_set(state, loop_state, Value("pos"),
                              Value(stdlib::detail::size_as_integer(subject->size()) + 1), where);
    return ResultList{};
}

inline void add_replacement_string(MatchState& ms, std::string& out, const char* s, const char* e,
                                   const std::string& repl, const std::string& subject) {
    for (std::size_t i = 0; i < repl.size();) {
        if (repl[i] != pat::kEsc) {
            out.push_back(repl[i++]);
            continue;
        }
        ++i;
        if (i >= repl.size()) ms.fail("invalid use of '%' in replacement string");
        const char c = repl[i++];
        if (c == pat::kEsc) {
            out.push_back(pat::kEsc);
        } else if (c == '0') {
            out.append(s, static_cast<std::size_t>(e - s));
        } else if (c >= '1' && c <= '9') {
            const std::int32_t idx = static_cast<std::int32_t>(c - '1');
            if (static_cast<std::size_t>(idx) >= ms.level) {
                if (idx != 0) ms.fail("invalid capture index %" + std::to_string(idx + 1));
                out.append(s, static_cast<std::size_t>(e - s));
            } else if (ms.completed_capture(static_cast<std::size_t>(idx)).len == pat::kCapPosition) {
                out += num2str(static_cast<std::int64_t>(ms.cap(static_cast<std::size_t>(idx)).init) + 1);
            } else {
                out.append(subject, static_cast<std::size_t>(ms.cap(static_cast<std::size_t>(idx)).init),
                           static_cast<std::size_t>(ms.cap(static_cast<std::size_t>(idx)).len));
            }
        } else {
            ms.fail(std::string("invalid use of '%' in replacement string"));
        }
    }
}

inline ResultList gsub_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "gsub";
    const std::string subject = stdlib::detail::check_string(args, 0, f, where);
    const std::string pattern = stdlib::detail::check_string(args, 1, f, where);
    const Value& repl = stdlib::detail::arg(args, 2);
    const std::int64_t max_s = stdlib::detail::opt_integer(args, 3, f, stdlib::detail::size_as_integer(subject.size()) + 1, where);
    const bool repl_is_string = repl.is_string() || repl.is_number();
    const bool repl_is_table = std::string_view(repl.type()) == "table";
    const bool repl_is_function = std::string_view(repl.type()) == "function";
    if (!repl_is_string && !repl_is_table && !repl_is_function)
        stdlib::detail::arg_error(where, f, 3,
                                  "string/function/table expected, got " +
                                      std::string(stdlib::detail::arg_type(args, 2)));
    if (repl_is_table) stdlib::detail::check_table_arg(state, repl, 2, f, where);
    std::string replacement;
    if (repl_is_string) {
        std::string text;
        if (!value_tostring(repl, text)) stdlib::detail::arg_error(where, f, 3, "string expected");
        replacement = std::move(text);
    }
    MatchState ms;
    ms.where = where;
    const char* p = pattern.data();
    ms.pat_end = p + pattern.size();
    const bool anchor = p < ms.pat_end && *p == '^';
    if (anchor) ++p;
    ms.src_init = subject.data();
    ms.src_end = subject.data() + subject.size();
    std::string out;
    const char* src = ms.src_init;
    const char* last_end = nullptr;
    std::int64_t count = 0;
    bool substituted = false;
    while (count < max_s) {
        ms.level = 0;
        ms.matchdepth = pat::kMaxMatchCalls;
        const char* e = pat::do_match(ms, src, p);
        // Lua 5.4 rejects an empty match exactly where the previous match ended.
        if (e != nullptr && e == src && last_end == src) e = nullptr;
        if (e != nullptr) {
            ++count;
            last_end = e;
            if (repl_is_string) {
                substituted = true;
                add_replacement_string(ms, out, src, e, replacement, subject);
            } else if (repl_is_function) {
                // The replacement receives the captures (or the whole match
                // when the pattern has none) and contributes one value: nil or
                // false keeps the match, string/number insert, anything else
                // is Lua's invalid-replacement error.
                ResultList captured;
                pat::push_captures(ms, ms.level, src, e, captured, subject);
                std::vector<Value> call_args(captured.begin(), captured.end());
                const ValueList produced = native_seams::call_value(
                    state, repl,
                    std::span<const Value>(call_args.data(), call_args.size()), where);
                const Value first = produced.empty() ? Value() : produced[0];
                if (!first.truthy()) {
                    out.append(src, static_cast<std::size_t>(e - src));
                } else if (first.is_string() || first.is_number()) {
                    std::string text;
                    if (!value_tostring(first, text))
                        stdlib::detail::runtime_error(
                            where, "invalid replacement value (a " +
                                       std::string(first.type()) + ")");
                    substituted = true;
                    out += text;
                } else {
                    stdlib::detail::runtime_error(
                        where,
                        "invalid replacement value (a " + std::string(first.type()) + ")");
                }
            } else {
                Value key;
                if (ms.level == 0) {
                    key = Value(subject.substr(static_cast<std::size_t>(src - ms.src_init),
                                               static_cast<std::size_t>(e - src)));
                } else if (ms.completed_capture(0).len == pat::kCapPosition) {
                    key = Value(static_cast<std::int64_t>(ms.cap(0).init) + 1);
                } else {
                    key = Value(subject.substr(static_cast<std::size_t>(ms.cap(0).init),
                                               static_cast<std::size_t>(ms.cap(0).len)));
                }
                Value value;
                if (!native_seams::index_read(state, repl, key, value, where))
                    value = stdlib::detail::table_get(state, repl, key, where);
                if (!value.truthy()) {
                    out.append(src, static_cast<std::size_t>(e - src));
                } else {
                    std::string text;
                    if (!value_tostring(value, text))
                        stdlib::detail::runtime_error(where, "invalid replacement value (a " +
                                                         std::string(value.type()) + ")");
                    substituted = true;
                    out += text;
                }
            }
        }
        if (e != nullptr && e > src) {
            src = e;
        } else if (src < ms.src_end) {
            out.push_back(*src++);
        } else {
            break;
        }
        if (anchor) break;
    }
    if (!substituted && args[0].is_string()) return ResultList{args[0], Value(count)};
    out.append(src, static_cast<std::size_t>(ms.src_end - src));
    return ResultList{Value(std::move(out)), Value(count)};
}


// --- string.format ---------------------------------------------------------

namespace pat {

inline std::string snprintf_ll(Span where, const std::string& form, long long value) {
    const int n = std::snprintf(nullptr, 0, form.c_str(), value);
    if (n < 0) throw Error(where, "invalid conversion to 'format'");
    std::string out(static_cast<std::size_t>(n) + 1, '\0');
    std::snprintf(&out[0], out.size(), form.c_str(), value);
    out.resize(static_cast<std::size_t>(n));
    return out;
}

inline std::string snprintf_ull(Span where, const std::string& form, unsigned long long value) {
    const int n = std::snprintf(nullptr, 0, form.c_str(), value);
    if (n < 0) throw Error(where, "invalid conversion to 'format'");
    std::string out(static_cast<std::size_t>(n) + 1, '\0');
    std::snprintf(&out[0], out.size(), form.c_str(), value);
    out.resize(static_cast<std::size_t>(n));
    return out;
}

inline std::string snprintf_double(Span where, const std::string& form, double value) {
    const int n = std::snprintf(nullptr, 0, form.c_str(), value);
    if (n < 0) throw Error(where, "invalid conversion to 'format'");
    std::string out(static_cast<std::size_t>(n) + 1, '\0');
    std::snprintf(&out[0], out.size(), form.c_str(), value);
    out.resize(static_cast<std::size_t>(n));
    return out;
}

template<class T>
inline std::string snprintf_pointer_arg(Span where, const std::string& form, T* value) {
    const int n = std::snprintf(nullptr, 0, form.c_str(), value);
    if (n < 0) throw Error(where, "invalid conversion to 'format'");
    std::string out(static_cast<std::size_t>(n) + 1, '\0');
    std::snprintf(&out[0], out.size(), form.c_str(), value);
    out.resize(static_cast<std::size_t>(n));
    return out;
}

inline std::string snprintf_char(Span where, const std::string& form, int value) {
    const int n = std::snprintf(nullptr, 0, form.c_str(), value);
    if (n < 0) throw Error(where, "invalid conversion to 'format'");
    std::string out(static_cast<std::size_t>(n) + 1, '\0');
    std::snprintf(&out[0], out.size(), form.c_str(), value);
    out.resize(static_cast<std::size_t>(n));
    return out;
}

struct Spec {
    std::string head;   // "%" + flags + width [+ "." + precision]
    char conv = '\0';
    bool has_modifier = false;
};

[[noreturn]] inline void bad_spec(Span where, std::string_view whole, std::size_t at) {
    throw Error(where, "invalid conversion specification: '" + std::string(whole.substr(at)) + "'");
}

/// Lua's `scanformat`: flags/width/precision then the conversion character.
inline Spec parse_spec(Span where, std::string_view f, std::size_t start) {
    std::size_t p = start + 1;  // just past '%'
    Spec out;
    out.head = "%";
    std::size_t flags = 0;
    while (p < f.size() && std::strchr("-+ #0", f[p]) != nullptr && f[p] != '\0') {
        out.head.push_back(f[p++]);
        ++flags;
    }
    int digits = 0;
    while (p < f.size() && f[p] >= '0' && f[p] <= '9' && digits < 2) {
        out.head.push_back(f[p++]);
        ++digits;
    }
    if (p < f.size() && f[p] >= '0' && f[p] <= '9') bad_spec(where, f, start);
    if (p < f.size() && f[p] == '.') {
        out.head.push_back(f[p++]);
        digits = 0;
        while (p < f.size() && f[p] >= '0' && f[p] <= '9' && digits < 2) {
            out.head.push_back(f[p++]);
            ++digits;
        }
        if (p < f.size() && f[p] >= '0' && f[p] <= '9') bad_spec(where, f, start);
    }
    if (p >= f.size()) bad_spec(where, f, start);
    out.conv = f[p++];
    if (out.conv == 'p') {
        // Lua 5.4.9 getformat reserves ten bytes of its 32-byte buffer.
        if (p - start - 1 >= 22) throw Error(where, "invalid format (too long)");
    } else if (flags >= 6) {
        bad_spec(where, f, start);
    }
    out.has_modifier = out.head.size() > 1;
    return out;
}

/// Adds a literal form of `v` for `%q` (lstrlib.c `addliteral`).
inline void add_literal(std::string& out, const Value& v, Span where) {
    if (const std::string* s = v.as_string()) {
        out.push_back('"');
        for (std::size_t i = 0; i < s->size(); ++i) {
            const unsigned char c = static_cast<unsigned char>((*s)[i]);
            if (c == '"' || c == '\\' || c == '\n') {
                out.push_back('\\');
                out.push_back(static_cast<char>(c));
            } else if (c_cntrl(c)) {
                const bool next_digit =
                    i + 1 < s->size() && (*s)[i + 1] >= '0' && (*s)[i + 1] <= '9';
                std::string digits = std::to_string(c);
                if (next_digit) digits = std::string(3 - digits.size(), '0') + digits;
                out.push_back('\\');
                out += digits;
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        out.push_back('"');
        return;
    }
    if (const std::int64_t* i = v.as_integer()) {
        if (*i == std::numeric_limits<std::int64_t>::min()) {
            out += "0x8000000000000000";
        } else {
            out += num2str(*i);
        }
        return;
    }
    if (const double* d = v.as_float()) {
        if (*d == std::numeric_limits<double>::infinity()) out += "1e9999";
        else if (*d == -std::numeric_limits<double>::infinity()) out += "-1e9999";
        else if (std::isnan(*d)) out += "(0/0)";
        else out += num2str_hex(*d);
        return;
    }
    if (v.is_nil() || v.is_boolean()) {
        out += v.is_nil() ? "nil" : (*v.as_boolean() ? "true" : "false");
        return;
    }
    throw Error(where, "value has no literal form");
}

}  // namespace pat

inline ResultList format_fn(State& state, std::span<const Value> args, Span where) {
    const std::string_view f = "format";
    const std::string format = stdlib::detail::check_string(args, 0, f, where);
    std::string out;
    std::size_t arg = 1;
    std::size_t i = 0;
    while (i < format.size()) {
        if (format[i] != '%') {
            out.push_back(format[i++]);
            continue;
        }
        if (i + 1 < format.size() && format[i + 1] == '%') {
            out.push_back('%');
            i += 2;
            continue;
        }
        if (++arg > args.size())
            stdlib::detail::arg_error(where, f, arg, "no value");
        const pat::Spec spec = pat::parse_spec(where, format, i);
        i += 1 + (spec.head.size() - 1) + 1;  // '%' + modifiers + conversion
        const std::size_t value_index = arg - 1;
        switch (spec.conv) {
        case 'c': {
            const std::int64_t n = stdlib::detail::check_integer(args, value_index, f, where);
            out += pat::snprintf_char(where, spec.head + "c",
                                      static_cast<int>(static_cast<unsigned char>(n)));
            break;
        }
        case 'd': case 'i': {
            const std::int64_t n = stdlib::detail::check_integer(args, value_index, f, where);
            out += pat::snprintf_ll(where, spec.head + "ll" + spec.conv, n);
            break;
        }
        case 'o': case 'u': case 'x': case 'X': {
            const std::int64_t n = stdlib::detail::check_integer(args, value_index, f, where);
            out += pat::snprintf_ull(where, spec.head + "ll" + spec.conv, unsigned_bits(n));
            break;
        }
        case 'a': case 'A': case 'e': case 'E': case 'f': case 'F':
        case 'g': case 'G': {
            const double d = stdlib::detail::check_float(args, value_index, f, where);
            out += pat::snprintf_double(where, spec.head + spec.conv, d);
            break;
        }
        case 'p': {
            const auto width = spec.head.find_first_not_of('-', 1);
            if (width != std::string::npos &&
                (spec.head[width] == '0' ||
                 spec.head.find_first_not_of("0123456789", width) != std::string::npos))
                throw Error(where, "invalid conversion specification: '" + spec.head + "p'");
            const Value& value = args[value_index];
            const void* pointer = value.as_object();
            if (const auto* light = value.as_light_userdata())
                pointer = reinterpret_cast<void*>(static_cast<std::uintptr_t>(*light));
            if (const auto* text = value.as_string())
                pointer = text->size() <= Value::short_string_limit
                    ? state.short_string_identity(*text, where) : value.long_string_identity();
            out += pointer ? pat::snprintf_pointer_arg(where, spec.head + "p", const_cast<void*>(pointer))
                           : pat::snprintf_pointer_arg(where, spec.head + "s", "(null)");
            break;
        }
        case 'q': {
            if (spec.has_modifier)
                throw Error(where, "specifier '%q' cannot have modifiers");
            pat::add_literal(out, stdlib::detail::arg(args, value_index), where);
            break;
        }
        case 's': {
            const Value rendered = stdlib::detail::display_string(
                state, args[value_index], "string.format", where);
            const std::string& text = *rendered.as_string();
            if (!spec.has_modifier) {
                out += text;
                break;
            }
            if (text.find('\0') != std::string::npos)
                stdlib::detail::arg_error(where, f, arg, "string contains zeros");
            out += pat::snprintf_pointer_arg(where, spec.head + "s", text.c_str());
            break;
        }
        default:
            throw Error(where, "invalid conversion '%" + std::string(1, spec.conv) +
                                   "' to 'format'");
        }
    }
    return stdlib::detail::one(Value(std::move(out)));
}


// --- string.pack / packsize / unpack ---------------------------------------

namespace pk {

constexpr std::size_t kMaxIntSize = 16;
constexpr std::size_t kIntSize = 8;  // sizeof(lua_Integer)
constexpr std::size_t kMaxSize = static_cast<std::size_t>(std::numeric_limits<int>::max());
constexpr std::size_t kNativeMaxAlign = 8;  // offsetof({char; max-align union}) on LP64

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }

struct Header {
    bool little = false;
    std::size_t maxalign = 1;
};

inline bool native_little_endian() noexcept;

inline std::size_t getnum(std::string_view f, std::size_t& p, long long fallback) {
    if (p >= f.size() || !is_digit(f[p])) return static_cast<std::size_t>(fallback);
    std::size_t a = 0;
    do {
        const std::size_t digit = static_cast<std::size_t>(f[p] - '0');
        a = a * 10 + digit;
        ++p;
    } while (p < f.size() && is_digit(f[p]) && a <= (kMaxSize - 9) / 10);
    return a;
}

inline std::size_t getnumlimit(Span where, std::string_view f, std::size_t& p, long long fallback) {
    const std::size_t sz = getnum(f, p, fallback);
    if (sz > kMaxIntSize || sz == 0)
        throw Error(where, "integral size (" + std::to_string(sz) + ") out of limits [1,16]");
    return sz;
}

struct Option {
    char opt = '\0';
    std::size_t size = 0;
};

inline bool is_signed_option(char c) {
    switch (c) {
    case 'b': case 'h': case 'l': case 'j': case 'i': return true;
    default: return false;
    }
}

inline Option getoption(Span where, std::string_view f, std::size_t& p, Header& h) {
    if (p >= f.size()) throw Error(where, "invalid format option");
    const char opt = f[p++];
    Option out;
    out.opt = opt;
    switch (opt) {
    case 'b': case 'B': out.size = 1; break;
    case 'h': case 'H': out.size = 2; break;
    case 'l': case 'L': out.size = 8; break;  // sizeof(long) on LP64
    case 'j': case 'J': out.size = kIntSize; break;
    case 'T': out.size = 8; break;
    case 'f': out.size = 4; break;
    case 'd': out.size = 8; break;
    case 'n': out.size = 8; break;
    case 'i': case 'I': out.size = getnumlimit(where, f, p, 4); break;
    case 's': out.size = getnumlimit(where, f, p, kIntSize); break;
    case 'c':
        if (p >= f.size() || !is_digit(f[p])) throw Error(where, "missing size for format option 'c'");
        out.size = getnum(f, p, 0);
        break;
    case 'z': out.size = 0; break;
    case 'x': out.size = 1; break;
    case ' ': out.size = 0; break;
    case '<': h.little = true; break;
    case '>': h.little = false; break;
    case '=': h.little = native_little_endian(); break;
    case '!': h.maxalign = getnumlimit(where, f, p, static_cast<long long>(kNativeMaxAlign)); break;
    case 'X': break;  // handled by getdetails
    default:
        throw Error(where, std::string("invalid format option '") + opt + "'");
    }
    return out;
}

inline bool native_little_endian() noexcept {
    const std::uint16_t probe = 1;
    return *reinterpret_cast<const unsigned char*>(&probe) == 1;
}

/// Alignment of one option expressed in bytes, clamped to `maxalign`.
inline std::size_t alignment_of(Span where, const Option& opt, std::size_t maxalign) {
    std::size_t align = opt.size;
    if (opt.opt == 'c' || opt.opt == 'z' || align == 0) align = 1;
    if (align > maxalign) align = maxalign;
    if ((align & (align - 1)) != 0)
        throw Error(where, "format asks for alignment not power of 2");
    return align;
}

inline std::size_t padding_for(std::size_t totalsize, std::size_t align) {
    return (align - (totalsize & (align - 1))) & (align - 1);
}

/// Details for one packing step: the option plus any alignment padding.
struct Details {
    Option option;
    bool align_only = false;
    std::size_t padding = 0;
};

inline Details getdetails(Span where, std::string_view fname, std::string_view f,
                          std::size_t& p, Header& h, std::size_t totalsize) {
    Details d;
    d.option = getoption(where, f, p, h);
    if (d.option.opt == 'X') {
        const Option next = p < f.size() ? getoption(where, f, p, h) : Option{};
        if (next.opt == 'c' || next.size == 0)
            stdlib::detail::arg_error(where, fname, 1, "invalid next option for option 'X'");
        d.align_only = true;
        d.padding = padding_for(totalsize, alignment_of(where, next, h.maxalign));
        return d;
    }
    d.padding = padding_for(totalsize, alignment_of(where, d.option, h.maxalign));
    return d;
}

}  // namespace pk

inline ResultList pack_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view fname = "pack";
    const std::string storage = stdlib::detail::check_string(args, 0, fname, where);
    const std::string_view format(storage.c_str());  // Lua format options stop at NUL.
    pk::Header h;
    h.little = pk::native_little_endian();
    std::size_t p = 0;
    std::size_t totalsize = 0;
    std::size_t argi = 1;
    std::string out;
    while (p < format.size()) {
        const pk::Details d = pk::getdetails(where, fname, format, p, h, totalsize);
        const pk::Option opt = d.option;
        if (opt.opt == '<') { h.little = true; continue; }
        if (opt.opt == '>') { h.little = false; continue; }
        if (opt.opt == '=') { h.little = pk::native_little_endian(); continue; }
        if (opt.opt == '!') continue;
        const std::size_t extra = d.padding + ((d.align_only || opt.opt == ' ') ? 0 : opt.size);
        if (totalsize > pk::kMaxSize - extra)
            stdlib::detail::arg_error(where, fname, argi + 1, "result too long");
        out.append(d.padding, '\0');
        totalsize += d.padding;
        if (d.align_only) continue;
        if (opt.opt == ' ') continue;
        if (opt.opt == 'x') {
            out.push_back('\0');
            ++totalsize;
            continue;
        }
        const std::size_t index = argi++;
        if (index >= args.size()) stdlib::detail::arg_error(where, fname, index + 1, "no value");
        if (opt.opt == 'b' || opt.opt == 'B' || opt.opt == 'h' || opt.opt == 'H' ||
            opt.opt == 'l' || opt.opt == 'L' || opt.opt == 'j' || opt.opt == 'J' ||
            opt.opt == 'T' || opt.opt == 'i' || opt.opt == 'I') {
            const std::int64_t v = stdlib::detail::check_integer(args, index, fname, where);
            const bool is_signed = pk::is_signed_option(opt.opt);
            if (opt.size < pk::kIntSize) {
                const unsigned bits = static_cast<unsigned>(opt.size) * 8u;
                if (is_signed) {
                    const std::int64_t limit = static_cast<std::int64_t>(1) << (bits - 1);
                    if (v < -limit || v >= limit)
                        stdlib::detail::arg_error(where, fname, index + 1, "integer overflow");
                } else {
                    const std::uint64_t limit = std::uint64_t(1) << bits;
                    if (unsigned_bits(v) >= limit)
                        stdlib::detail::arg_error(where, fname, index + 1, "unsigned overflow");
                }
            }
            const std::uint64_t u = unsigned_bits(v);
            const unsigned char fill =
                (is_signed && opt.size > pk::kIntSize && v < 0) ? 0xffu : 0x00u;
            for (std::size_t i = 0; i < opt.size; ++i) {
                const std::size_t src = h.little ? i : opt.size - 1 - i;
                const unsigned char byte = src < 8 ? static_cast<unsigned char>(u >> (src * 8)) : fill;
                out.push_back(static_cast<char>(byte));
            }
            totalsize += opt.size;
            continue;
        }
        if (opt.opt == 'f' || opt.opt == 'd' || opt.opt == 'n') {
            const double v = stdlib::detail::check_float(args, index, fname, where);
            if (opt.opt == 'f') {
                const float fv = static_cast<float>(v);
                std::uint32_t bits = 0;
                std::memcpy(&bits, &fv, sizeof bits);
                for (std::size_t i = 0; i < 4; ++i) {
                    const std::size_t src = h.little ? i : 3 - i;
                    out.push_back(static_cast<char>((bits >> (src * 8)) & 0xffu));
                }
            } else {
                std::uint64_t bits = 0;
                std::memcpy(&bits, &v, sizeof bits);
                for (std::size_t i = 0; i < 8; ++i) {
                    const std::size_t src = h.little ? i : 7 - i;
                    out.push_back(static_cast<char>((bits >> (src * 8)) & 0xffu));
                }
            }
            totalsize += opt.size;
            continue;
        }
        if (opt.opt == 'c') {
            const std::string text = stdlib::detail::check_string(args, index, fname, where);
            if (text.size() > opt.size)
                stdlib::detail::arg_error(where, fname, index + 1, "string longer than given size");
            out += text;
            out.append(opt.size - text.size(), '\0');
            totalsize += opt.size;
            continue;
        }
        if (opt.opt == 'z') {
            const std::string text = stdlib::detail::check_string(args, index, fname, where);
            if (text.find('\0') != std::string::npos)
                stdlib::detail::arg_error(where, fname, index + 1, "string contains zeros");
            out += text;
            out.push_back('\0');
            totalsize += text.size() + 1;
            continue;
        }
        if (opt.opt == 's') {
            const std::string text = stdlib::detail::check_string(args, index, fname, where);
            const std::uint64_t len = text.size();
            const std::uint64_t limit = opt.size < 8 ? (std::uint64_t(1) << (opt.size * 8))
                                                     : ~std::uint64_t(0);
            if (len >= limit)
                stdlib::detail::arg_error(where, fname, index + 1,
                                         "string length does not fit in given size");
            for (std::size_t i = 0; i < opt.size; ++i) {
                const std::size_t src = h.little ? i : opt.size - 1 - i;
                const unsigned char byte = src < 8 ? static_cast<unsigned char>(len >> (src * 8)) : 0;
                out.push_back(static_cast<char>(byte));
            }
            out += text;
            totalsize += opt.size + text.size();
            continue;
        }
        stdlib::detail::runtime_error(where, "invalid format option");
    }
    return stdlib::detail::one(Value(std::move(out)));
}

inline ResultList packsize_fn(State&, std::span<const Value> args, Span where) {
    const std::string storage = stdlib::detail::check_string(args, 0, "packsize", where);
    const std::string_view format(storage.c_str());
    pk::Header h;
    h.little = pk::native_little_endian();
    std::size_t p = 0;
    std::size_t totalsize = 0;
    while (p < format.size()) {
        const pk::Details d = pk::getdetails(where, "packsize", format, p, h, totalsize);
        const pk::Option opt = d.option;
        if (opt.opt == '<') { h.little = true; continue; }
        if (opt.opt == '>') { h.little = false; continue; }
        if (opt.opt == '=') { h.little = pk::native_little_endian(); continue; }
        if (opt.opt == '!') continue;
        if (!d.align_only && (opt.opt == 's' || opt.opt == 'z'))
            stdlib::detail::arg_error(where, "packsize", 1, "variable-length format");
        const std::size_t extra = d.padding + ((d.align_only || opt.opt == ' ') ? 0 : opt.size);
        if (totalsize > pk::kMaxSize - extra)
            stdlib::detail::arg_error(where, "packsize", 1, "format result too large");
        totalsize += extra;
    }
    return stdlib::detail::one(Value(static_cast<std::int64_t>(totalsize)));
}

inline std::int64_t unpack_integer(Span where, const std::string& data, std::size_t at,
                                   const pk::Option& opt, bool little, std::size_t limit) {
    const std::size_t size = opt.size;
    std::uint64_t res = 0;
    const std::size_t take = size <= pk::kIntSize ? size : pk::kIntSize;
    for (std::size_t k = take; k > 0; --k) {
        const std::size_t i = k - 1;
        res <<= 8;
        res |= static_cast<unsigned char>(data[at + (little ? i : size - 1 - i)]);
    }
    if (size < pk::kIntSize && pk::is_signed_option(opt.opt)) {
        const std::uint64_t mask = std::uint64_t(1) << (size * 8 - 1);
        res = (res ^ mask) - mask;
    } else if (size > pk::kIntSize) {
        const std::uint64_t sign = std::uint64_t(1) << (pk::kIntSize * 8 - 1);
        const unsigned char expect =
            (!pk::is_signed_option(opt.opt) || (res & sign) == 0) ? 0x00u : 0xffu;
        for (std::size_t i = limit; i < size; ++i) {
            if (static_cast<unsigned char>(data[at + (little ? i : size - 1 - i)]) != expect)
                throw Error(where, std::to_string(size) + "-byte integer does not fit into Lua Integer");
        }
    }
    return std::int64_t(res);
}

inline ResultList unpack_fn(State&, std::span<const Value> args, Span where) {
    const std::string_view fname = "unpack";
    const std::string storage = stdlib::detail::check_string(args, 0, fname, where);
    const std::string_view format(storage.c_str());
    const std::string data = stdlib::detail::check_string(args, 1, fname, where);
    const std::int64_t len = stdlib::detail::size_as_integer(data.size());
    const std::int64_t pos =
        posrelat_i(stdlib::detail::opt_integer(args, 2, fname, 1, where), data.size());
    if (pos > len + 1)
        stdlib::detail::arg_error(where, fname, 3, "initial position out of string");
    pk::Header h;
    h.little = pk::native_little_endian();
    std::size_t p = 0;
    std::size_t at = static_cast<std::size_t>(pos - 1);
    ResultList out;
    while (p < format.size()) {
        const pk::Details d = pk::getdetails(where, fname, format, p, h, at);
        const pk::Option opt = d.option;
        if (opt.opt == '<') { h.little = true; continue; }
        if (opt.opt == '>') { h.little = false; continue; }
        if (opt.opt == '=') { h.little = pk::native_little_endian(); continue; }
        if (opt.opt == '!') continue;
        if (d.padding > data.size() - at)
            stdlib::detail::arg_error(where, fname, 2, "data string too short");
        at += d.padding;
        if (d.align_only || opt.opt == ' ') continue;
        if (opt.opt == 'x') {
            if (at + 1 > data.size())
                stdlib::detail::arg_error(where, fname, 2, "data string too short");
            ++at;
            continue;
        }
        if (opt.opt == 'b' || opt.opt == 'B' || opt.opt == 'h' || opt.opt == 'H' ||
            opt.opt == 'l' || opt.opt == 'L' || opt.opt == 'j' || opt.opt == 'J' ||
            opt.opt == 'T' || opt.opt == 'i' || opt.opt == 'I') {
            if (at + opt.size > data.size())
                stdlib::detail::arg_error(where, fname, 2, "data string too short");
            out.push_back(Value(unpack_integer(where, data, at, opt, h.little, pk::kIntSize)));
            at += opt.size;
            continue;
        }
        if (opt.opt == 'f' || opt.opt == 'd' || opt.opt == 'n') {
            if (at + opt.size > data.size())
                stdlib::detail::arg_error(where, fname, 2, "data string too short");
            if (opt.opt == 'f') {
                std::uint32_t bits = 0;
                for (std::size_t i = 0; i < 4; ++i) bits |= std::uint32_t(static_cast<unsigned char>(data[at + (h.little ? i : 3 - i)])) << (i * 8);
                float fv = 0.0f;
                std::memcpy(&fv, &bits, sizeof fv);
                out.push_back(Value(static_cast<double>(fv)));
            } else {
                std::uint64_t bits = 0;
                for (std::size_t i = 0; i < 8; ++i) bits |= std::uint64_t(static_cast<unsigned char>(data[at + (h.little ? i : 7 - i)])) << (i * 8);
                double dv = 0.0;
                std::memcpy(&dv, &bits, sizeof dv);
                out.push_back(Value(dv));
            }
            at += opt.size;
            continue;
        }
        if (opt.opt == 'c') {
            if (at + opt.size > data.size())
                stdlib::detail::arg_error(where, fname, 2, "data string too short");
            out.push_back(Value(data.substr(at, opt.size)));
            at += opt.size;
            continue;
        }
        if (opt.opt == 'z') {
            const std::size_t zero = data.find('\0', at);
            if (zero == std::string::npos)
                stdlib::detail::arg_error(where, fname, 2, "unfinished string for format 'z'");
            out.push_back(Value(data.substr(at, zero - at)));
            at = zero + 1;
            continue;
        }
        if (opt.opt == 's') {
            if (at + opt.size > data.size())
                stdlib::detail::arg_error(where, fname, 2, "data string too short");
            pk::Option lenopt = opt;
            lenopt.opt = 'I';
            const std::int64_t length = unpack_integer(where, data, at, lenopt, h.little, pk::kIntSize);
            const std::size_t start = at + opt.size;
            if (length < 0 || static_cast<std::uint64_t>(length) > data.size() - start)
                stdlib::detail::arg_error(where, fname, 2, "data string too short");
            out.push_back(Value(data.substr(start, static_cast<std::size_t>(length))));
            at = start + static_cast<std::size_t>(length);
            continue;
        }
        stdlib::detail::runtime_error(where, "invalid format option");
    }
    out.push_back(Value(static_cast<std::int64_t>(at) + 1));
    return out;
}

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args, Span where,
                     ResultList& out) {
    if (name == "string.dump") {
        if (std::string_view(stdlib::detail::arg(args, 0).type()) != "function")
            stdlib::detail::type_error(where, "dump", 1, "function", stdlib::detail::arg_type(args, 0));
        const auto* dump = state.find_multi_function("__ccamr.string.dump");
        if (!dump) stdlib::detail::unsupported(where, "string.dump", "no attached VM");
        out = (*dump)(state, args, where).to_vector();
        return true;
    }
    if (name == "string.len") { out = len_fn(state, args, where); return true; }
    if (name == "string.sub") { out = sub_fn(state, args, where); return true; }
    if (name == "string.upper") { out = upper_fn(state, args, where); return true; }
    if (name == "string.lower") { out = lower_fn(state, args, where); return true; }
    if (name == "string.rep") { out = rep_fn(state, args, where); return true; }
    if (name == "string.reverse") { out = reverse_fn(state, args, where); return true; }
    if (name == "string.byte") { out = byte_fn(state, args, where); return true; }
    if (name == "string.char") { out = char_fn(state, args, where); return true; }
    if (name == "string.find") { out = find_fn(state, args, where); return true; }
    if (name == "string.match") { out = match_fn(state, args, where); return true; }
    if (name == "string.gmatch") { out = gmatch_fn(state, args, where); return true; }
    if (name == "string.gsub") { out = gsub_fn(state, args, where); return true; }
    if (name == "string.format") { out = format_fn(state, args, where); return true; }
    if (name == "string.pack") { out = pack_fn(state, args, where); return true; }
    if (name == "string.packsize") { out = packsize_fn(state, args, where); return true; }
    if (name == "string.unpack") { out = unpack_fn(state, args, where); return true; }
    return false;
}

}  // namespace ccamr::stdlib::string
