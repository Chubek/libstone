#pragma once
#include "tokens.hpp"
#include <climits>
#include <type_traits>
#include <ctime>

namespace pp {
inline string quote(string_view s) {
    string r = "\"";
    for (char c : s) {
        if (c == '\\' || c == '"') r += '\\';
        r += c;
    }
    return r + '"';
}
inline string spell(const Tokens &t, bool preserve = false) {
    string s;
    for (auto &x : t) {
        if (!s.empty() && (!preserve || x.space)) s += ' ';
        s += x.s;
        require(s.size() <= limit, "expanded text too large");
    }
    return s;
}
inline Token synthetic(string s, Kind k, size_t line) {
    return {std::move(s), k, 0, 0, line, false, {}};
}
inline Tokens slice(const Tokens &t, size_t a, size_t b = SIZE_MAX) {
    return {t.begin() + a, t.begin() + std::min(b, t.size())};
}
inline bool hash(const Token &x) {
    return x.is("#") || x.is("%:");
}
inline bool paste(const Token &x) {
    return x.is("##") || x.is("%:%:");
}
inline size_t closing(const Tokens &v, size_t i) {
    require(i < v.size() && v[i].is("("), "expected '('");
    size_t depth = 1;
    while (++i < v.size()) {
        if (v[i].is("(")) ++depth;
        if (v[i].is(")") && !--depth) return i;
    }
    throw std::runtime_error("missing ')'");
}
struct Macro {
    bool fn = false, variadic = false;
    vector<string> params;
    Tokens body;
};
struct Macros {
    std::map<string, Macro> defs;
    string file;
    size_t steps = 0;
    template <class T> void hostType(string key) {
        using S = std::make_signed_t<T>;
        string base = std::is_same_v<S, signed char> ? "char"
                      : std::is_same_v<S, short>     ? "short"
                      : std::is_same_v<S, int>       ? "int"
                      : std::is_same_v<S, long>      ? "long"
                                                     : "long long";
        string sign = std::is_unsigned_v<T> ? "unsigned " : base == "char" ? "signed " : "";
        define(tokenize("__" + key + "_TYPE__ " + sign + base));
    }
    void host() {
        hostType<size_t>("SIZE");
        hostType<ptrdiff_t>("PTRDIFF");
        hostType<wchar_t>("WCHAR");
        hostType<uint8_t>("CHAR8");
        hostType<uint16_t>("CHAR16");
        hostType<uint32_t>("CHAR32");
        hostType<intmax_t>("INTMAX");
        hostType<uintmax_t>("UINTMAX");
        hostType<intptr_t>("INTPTR");
        hostType<uintptr_t>("UINTPTR");
#define INT_TYPES(bits)                                                                            \
    hostType<int_fast##bits##_t>("INT_FAST" #bits);                                                \
    hostType<uint_fast##bits##_t>("UINT_FAST" #bits);                                              \
    hostType<int_least##bits##_t>("INT_LEAST" #bits);                                              \
    hostType<uint_least##bits##_t>("UINT_LEAST" #bits)
        INT_TYPES(8);
        INT_TYPES(16);
        INT_TYPES(32);
        INT_TYPES(64);
#undef INT_TYPES
        define(tokenize("__CHAR_BIT__ " + std::to_string(CHAR_BIT)));
        define(tokenize("__INT_MAX__ " + std::to_string(INT_MAX)));
        define(tokenize("__LONG_MAX__ " + std::to_string(LONG_MAX) + "L"));
        define(tokenize("__LONG_LONG_MAX__ " + std::to_string(LLONG_MAX) + "LL"));
        define(tokenize("__SHRT_MAX__ " + std::to_string(SHRT_MAX)));
        define(tokenize("__SCHAR_MAX__ " + std::to_string(SCHAR_MAX)));
        define(tokenize("__SIZEOF_POINTER__ " + std::to_string(sizeof(void *))));
#if defined(__x86_64__)
        define(tokenize("__x86_64__ 1"));
#elif defined(__aarch64__)
        define(tokenize("__aarch64__ 1"));
#endif
#ifdef __linux__
        define(tokenize("__linux__ 1"));
        define(tokenize("__unix__ 1"));
#endif
#ifdef __LP64__
        define(tokenize("__LP64__ 1"));
        define(tokenize("_LP64 1"));
#endif
    }
    Macros() {
        host();
        auto now = std::time(nullptr);
        std::tm tm{};
        localtime_r(&now, &tm);
        char buf[64];
        strftime(buf, sizeof buf, "%b %e %Y", &tm);
        define(tokenize("__DATE__ " + quote(buf)));
        strftime(buf, sizeof buf, "%T", &tm);
        define(tokenize("__TIME__ " + quote(buf)));
        for (auto x :
             {"__STDC__ 1", "__STDC_VERSION__ 202311L", "__STDC_HOSTED__ 1",
              "__STDC_EMBED_NOT_FOUND__ 0", "__STDC_EMBED_FOUND__ 1", "__STDC_EMBED_EMPTY__ 2"})
            define(tokenize(x));
    }
    bool defined(const string &x) const {
        return defs.contains(x) || one(x, {"__FILE__", "__LINE__", "__has_embed", "__has_include",
                                           "__has_include_next", "__has_c_attribute"});
    }
    void define(const Tokens &t) {
        require(!t.empty() && t[0].kind == ident, "macro name required");
        Macro m;
        size_t i = 1;
        if (i < t.size() && t[i].is("(") && !t[i].space) {
            ++i;
            m.fn = true;
            if (i < t.size() && !t[i].is(")")) {
                for (;;) {
                    require(i < t.size(), "unfinished parameter list");
                    if (t[i].is("...")) {
                        m.variadic = true;
                        ++i;
                        break;
                    }
                    require(t[i].kind == ident && std::find(m.params.begin(), m.params.end(),
                                                            t[i].s) == m.params.end(),
                            "invalid macro parameter");
                    m.params.push_back(t[i++].s);
                    if (i == t.size() || !t[i].is(",")) break;
                    ++i;
                }
            }
            require(i < t.size() && t[i++].is(")"), "macro parameter list needs ')'");
        }
        m.body = slice(t, i);
        if (!m.body.empty())
            require(!paste(m.body.front()) && !paste(m.body.back()), "misplaced ##");
        for (size_t j = 0; j < m.body.size(); ++j) {
            auto &x = m.body[j];
            if (x.is("__VA_OPT__") || x.is("__VA_ARGS__"))
                require(m.variadic, "non-variadic macro");
            if (hash(x) && m.fn)
                require(j + 1 < m.body.size() && (m.body[j + 1].is("__VA_ARGS__") ||
                                                  std::find(m.params.begin(), m.params.end(),
                                                            m.body[j + 1].s) != m.params.end()),
                        "invalid stringification");
        }
        auto it = defs.find(t.front().s);
        if (it != defs.end()) {
            auto &old = it->second;
            require(old.fn == m.fn && old.variadic == m.variadic && old.params == m.params &&
                        spell(old.body, true) == spell(m.body, true),
                    "incompatible redefinition: " + t.front().s);
        }
        defs[t.front().s] = std::move(m);
    }
    Tokens substitute(const Macro &m, const Token &call, vector<Tokens> args, unsigned depth) {
        std::map<string, Tokens> raw, expanded;
        for (size_t i = 0; i < m.params.size(); ++i)
            raw[m.params[i]] = std::move(args[i]);
        if (m.variadic && args.size() > m.params.size())
            raw["__VA_ARGS__"] = std::move(args.back());
        else if (m.variadic)
            raw["__VA_ARGS__"] = {};
        auto prescan = [&](const string &name) -> const Tokens & {
            if (!expanded.contains(name)) expanded[name] = expand(raw.at(name), depth + 1);
            return expanded.at(name);
        };
        Tokens body;
        for (size_t i = 0; i < m.body.size(); ++i) {
            const auto &x = m.body[i];
            if (x.is("__VA_OPT__")) {
                size_t end = closing(m.body, i + 1);
                if (!prescan("__VA_ARGS__").empty() && end > i + 2)
                    body.insert(body.end(), m.body.begin() + i + 2, m.body.begin() + end);
                else
                    body.push_back(synthetic("", other, call.line));
                i = end;
            } else
                body.push_back(x);
        }
        Tokens out;
        bool join = false;
        for (size_t i = 0; i < body.size(); ++i) {
            auto x = body[i];
            x.line = call.line;
            if (paste(x)) {
                require(!join, "consecutive ##");
                join = true;
                continue;
            }
            Tokens part;
            if (m.fn && hash(x)) {
                require(++i < body.size() && raw.contains(body[i].s), "bad # operand");
                part.push_back(
                    synthetic(quote(spell(raw.at(body[i].s), true)), literal, call.line));
            } else if (raw.contains(x.s)) {
                part = (join || (i + 1 < body.size() && paste(body[i + 1]))) ? raw.at(x.s)
                                                                             : prescan(x.s);
            } else
                part.push_back(x);
            if (part.empty()) part.push_back(synthetic("", other, call.line));
            part.front().space = x.space;
            if (join) {
                require(!out.empty(), "missing left paste operand");
                string word = out.back().s + part.front().s;
                if (!word.empty()) {
                    auto p = tokenize(word);
                    require(p.size() == 1 && p[0].s == word, "invalid token paste: " + word);
                    p[0].line = call.line;
                    p[0].space = out.back().space;
                    out.back() = std::move(p[0]);
                }
                join = false;
            } else
                out.push_back(std::move(part.front()));
            require(part.size() + out.size() < 1000000, "macro too large");
            out.insert(out.end(), part.begin() + 1, part.end());
        }
        std::erase_if(out, [](auto &x) { return x.s.empty(); });
        return out;
    }
    Tokens expand(const Tokens &in, unsigned depth = 0) {
        require(depth < 128, "macro argument nesting limit exceeded");
        std::deque<Token> q(in.begin(), in.end());
        Tokens out;
        while (!q.empty()) {
            require(++steps <= 8000000 && q.size() + out.size() < 2000000,
                    "macro expansion budget exceeded");
            auto x = std::move(q.front());
            q.pop_front();
            if (x.is("__FILE__") || x.is("__LINE__")) {
                x.kind = x.is("__FILE__") ? literal : number;
                x.s = x.kind == literal ? quote(file) : std::to_string(x.line);
            }
            auto it = defs.find(x.s);
            if (it == defs.end() ||
                std::find(x.hidden.begin(), x.hidden.end(), x.s) != x.hidden.end() ||
                (it->second.fn && (q.empty() || !q.front().is("(")))) {
                out.push_back(std::move(x));
                continue;
            }
            auto &m = it->second;
            vector<Tokens> args;
            if (m.fn) {
                q.pop_front();
                args.emplace_back();
                int parens = 0;
                for (;;) {
                    require(!q.empty(), "unfinished invocation of " + x.s);
                    Token y = std::move(q.front());
                    q.pop_front();
                    if (y.is(")") && !parens) {
                        std::erase_if(x.hidden, [&](auto &s) {
                            return std::find(y.hidden.begin(), y.hidden.end(), s) == y.hidden.end();
                        });
                        break;
                    }
                    if (y.is("(")) ++parens;
                    if (y.is(")")) --parens;
                    if (!parens && y.is(",") && (!m.variadic || args.size() <= m.params.size()))
                        args.emplace_back();
                    else
                        args.back().push_back(std::move(y));
                }
                if (!m.variadic && m.params.empty() && args.size() == 1 && args[0].empty())
                    args.clear();
                require(args.size() >= m.params.size() &&
                            args.size() <= m.params.size() + m.variadic,
                        "wrong arity: " + x.s);
            }
            Tokens repl = substitute(m, x, std::move(args), depth);
            if (!repl.empty()) repl[0].space = x.space;
            require(x.hidden.size() < 256, "macro nesting limit exceeded");
            for (auto i = repl.rbegin(); i != repl.rend(); ++i) {
                for (auto &h : x.hidden)
                    if (std::find(i->hidden.begin(), i->hidden.end(), h) == i->hidden.end())
                        i->hidden.push_back(h);
                i->hidden.push_back(x.s);
                q.push_front(std::move(*i));
            }
        }
        return out;
    }
};
} // namespace pp
