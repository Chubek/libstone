#pragma once
#include "internal.hpp"
enum Kind { punct, ident, number, literal, character, other };
struct Token {
    string s;
    Kind kind = punct;
    size_t begin = 0, end = 0, line = 1;
    bool space = false;
    vector<string> hidden;
    bool is(string_view v) const { return s == v; }
};
using Tokens = vector<Token>;
Tokens scan(string_view, bool &comment, size_t line = 1);
// Decode UCNs for identifier lookup without losing the spelling used by #.
string identifier_key(string_view spelling);
inline Tokens tokenize(string_view text) {
    bool comment = false;
    auto t = scan(text, comment);
    require(!comment, "unterminated block comment");
    return t;
}
inline bool one(string_view value, std::initializer_list<string_view> values) {
    return std::find(values.begin(), values.end(), value) != values.end();
}
inline int precedence(string_view op) {
    if (op == ",") return 1;
    if (one(op, {"=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "^=", "|="})) return 2;
    if (op == "?") return 3;
    if (op == "||") return 4;
    if (op == "&&") return 5;
    if (op == "|") return 6;
    if (op == "^") return 7;
    if (op == "&") return 8;
    if (one(op, {"==", "!="})) return 9;
    if (one(op, {"<", ">", "<=", ">="})) return 10;
    if (one(op, {"<<", ">>"})) return 11;
    if (one(op, {"+", "-"})) return 12;
    if (one(op, {"*", "/", "%"})) return 13;
    return 0;
}
