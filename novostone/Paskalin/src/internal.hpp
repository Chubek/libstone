#pragma once
#include "paskalin.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
namespace pask {
using namespace std;
[[noreturn]] inline void fail(string s) {
    throw runtime_error(s);
}
inline void require(bool b, string s) {
    if (!b)
        fail(s);
}
inline string head(string s) {
    return s.substr(0, s.find('.'));
}
inline string tail(string s) {
    auto p = s.find('.');
    return p == string::npos ? "" : s.substr(p + 1);
}
inline bool oneof(string s, string set) {
    return !s.empty() && s.find_first_of(" \t\n") == string::npos &&
           (" " + set + " ").find(" " + s + " ") != string::npos;
}
inline string quote(string s) {
    ostringstream o;
    o << quoted(s);
    return o.str();
}
inline string join(const Ports &p, string sep = ",") {
    string r;
    for (auto &s : p) {
        if (!r.empty())
            r += sep;
        r += s;
    }
    return r;
}
inline string target(const Node &n) {
    return n.attr("graph", n.attr("target"));
}
inline string base(string t) {
    return t.substr(0, t.find('<'));
}
inline string element(string t) {
    auto i = t.find('<');
    if (i == string::npos)
        return "";
    int d = 0;
    for (size_t j = i + 1; j < t.size(); ++j) {
        if (t[j] == '<')
            d++;
        if (t[j] == '>' && !d)
            return t.substr(i + 1, j - i - 1);
        if (t[j] == '>')
            d--;
        if (t[j] == ',' && !d)
            return t.substr(i + 1, j - i - 1);
    }
    return "";
}
inline bool fixedInt(string t) {
    return oneof(t, "i8 i16 i32 i64 i128 u8 u16 u32 u64 u128 isize usize");
}
inline bool floating(string t) {
    return oneof(t, "f32 f64");
}
inline bool numeric(string t) {
    return fixedInt(t) || floating(t) || oneof(t, "integer rational nat");
}
inline bool sequence(string t) {
    return oneof(base(t), "vector array matrix tensor");
}
string kind(const Value &);
Value convert(Value, string, bool cast = false);
Value binary(string, Value, Value, string type = "");
Value unary(string, Value, string type = "");
Value tensorOp(const Node &, const Args &);
Results primitive(const Node &, const Args &);
Ports signature(string);
struct Lexer {
    string s, t;
    size_t pos = 0;
    int line = 1;
    explicit Lexer(string text) : s(move(text)) { advance(); }
    void advance();
    string get() {
        string v = t;
        if (v.empty())
            error("unexpected end");
        advance();
        return v;
    }
    bool eat(string x) {
        if (t != x)
            return false;
        advance();
        return true;
    }
    void need(string x) {
        if (!eat(x))
            error("expected '" + x + "'");
    }
    [[noreturn]] void error(string x) {
        fail("line " + to_string(line) + " near '" + t + "': " + x);
    }
    string group(string open, string close);
    string id();
    string type();
    Value literal();
};
} // namespace pask
