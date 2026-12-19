#include "tokens.hpp"
#include <liblr/LexerGenerator.hpp>

static auto punctuation() {
    using namespace firestone::lr;
    vector<LexerRule> rules;
    for (auto op :
         {"[",  "]",  "(",  ")", "{",  "}",   ".",  "->", "++", "--", "&",  "*",    "+",   "-",
          "~",  "!",  "/",  "%", "<<", ">>",  "<",  ">",  "<=", ">=", "==", "!=",   "^",   "|",
          "&&", "||", "?",  ":", ";",  "...", "=",  "*=", "/=", "%=", "+=", "-=",   "<<=", ">>=",
          "&=", "^=", "|=", ",", "#",  "##",  "<:", ":>", "<%", "%>", "%:", "%:%:", "::"})
        rules.push_back(LexerRule::literal(op, 1));
    return make_lexer(rules);
}

static bool digit(char ch) {
    return ch >= '0' && ch <= '9';
}

static bool hex_digit(char ch) {
    return digit(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

static bool identifier_start(string_view text, size_t i) {
    auto ch = static_cast<unsigned char>(text[i]);
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch >= 128 ||
           (ch == '\\' && i + 1 < text.size() && (text[i + 1] == 'u' || text[i + 1] == 'U'));
}

static void identifier_character(string_view text, size_t &i) {
    if (text[i++] != '\\') return;
    char kind = text[i++];
    if (kind == 'u' && i < text.size() && text[i] == '{') {
        size_t start = ++i;
        while (i < text.size() && hex_digit(text[i]))
            ++i;
        require(i > start && i < text.size() && text[i] == '}', "bad universal character name");
        ++i;
        return;
    }
    for (size_t digits = kind == 'u' ? 4 : 8; digits; --digits) {
        require(i < text.size() && hex_digit(text[i]), "bad universal character name");
        ++i;
    }
}

Tokens scan(string_view s, bool &comment, size_t line) {
    static const auto lexer = punctuation();
    Tokens out;
    bool gap = false;
    for (size_t i = 0; i < s.size();) {
        auto rest = s.substr(i);
        char ch = s[i];
        if (comment || rest.starts_with("/*")) {
            if (!comment) i += 2;
            comment = gap = true;
            while (i < s.size() && !s.substr(i).starts_with("*/"))
                line += s[i++] == '\n';
            if (i < s.size()) {
                comment = false;
                i += 2;
            }
            continue;
        }
        if (rest.starts_with("//")) {
            while (i < s.size() && s[i] != '\n')
                ++i;
            gap = true;
            continue;
        }
        if (string_view(" \t\v\f\r\n").find(ch) != string_view::npos) {
            gap = true;
            line += ch == '\n';
            ++i;
            continue;
        }
        size_t start = i;
        Kind k = punct;
        size_t prefix = rest.starts_with("u8") ? 2 : (ch == 'L' || ch == 'u' || ch == 'U');
        if (i + prefix < s.size() && (s[i + prefix] == '"' || s[i + prefix] == '\'')) {
            i += prefix;
            char q = s[i++];
            k = q == '"' ? literal : character;
            while (i < s.size() && s[i] != q && s[i] != '\n') {
                if (s[i++] == '\\' && i < s.size()) ++i;
            }
            if (i < s.size() && s[i] == q)
                ++i;
            else
                k = other;
        } else if (digit(ch) || (ch == '.' && i + 1 < s.size() && digit(s[i + 1]))) {
            k = number;
            ++i;
            while (i < s.size()) {
                auto c = s[i];
                if (identifier_start(s, i))
                    identifier_character(s, i);
                else if (digit(c) || c == '.' ||
                    (c == '\'' && i + 1 < s.size() &&
                     (identifier_start(s, i + 1) || digit(s[i + 1]))) ||
                    ((c == '+' || c == '-') &&
                      string_view("eEpP").find(s[i - 1]) != string_view::npos))
                    ++i;
                else
                    break;
            }
        } else if (identifier_start(s, i)) {
            k = ident;
            while (i < s.size() && (identifier_start(s, i) || digit(s[i])))
                identifier_character(s, i);
        } else if (lexer.next(s, i).status != firestone::lr::LexStatus::Token)
            k = other;
        out.push_back({string(s.substr(start, i - start)), k, start, i, line, gap, {}});
        gap = false;
        require(out.size() <= 2000000, "token budget exceeded");
    }
    return out;
}
