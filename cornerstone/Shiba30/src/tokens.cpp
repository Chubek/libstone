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

static uint32_t universal_character(string_view text, size_t &i) {
    char kind = text[i + 1];
    i += 2; // backslash and u/U
    uint32_t value = 0;
    auto consume_digit = [&] {
        require(i < text.size() && hex_digit(text[i]), "bad universal character name");
        char c = text[i];
        require(value <= 0x10ffff >> 4, "invalid universal character name");
        value = (value << 4) + (digit(c) ? c - '0' : (c | 32) - 'a' + 10);
        ++i;
    };
    if (kind == 'u' && i < text.size() && text[i] == '{') {
        size_t start = ++i;
        while (i < text.size() && hex_digit(text[i]))
            consume_digit();
        require(i > start && i < text.size() && text[i] == '}', "bad universal character name");
        ++i;
    } else {
        for (size_t digits = kind == 'u' ? 4 : 8; digits; --digits)
            consume_digit();
    }
    require(value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff),
            "invalid universal character name");
    // Outside literals, the basic character set and control characters are forbidden.
    require(value >= 0xa0, "universal character name denotes basic or control character");
    return value;
}

static void identifier_character(string_view text, size_t &i) {
    if (text[i] == '\\')
        (void) universal_character(text, i);
    else
        ++i;
}

string identifier_key(string_view spelling) {
    string result;
    for (size_t i = 0; i < spelling.size();) {
        if (spelling[i] != '\\' || i + 1 == spelling.size() ||
            (spelling[i + 1] != 'u' && spelling[i + 1] != 'U')) {
            result += spelling[i++];
            continue;
        }
        uint32_t c = universal_character(spelling, i);
        if (c <= 0x7ff) {
            result += char(0xc0 | (c >> 6));
        } else if (c <= 0xffff) {
            result += char(0xe0 | (c >> 12));
            result += char(0x80 | ((c >> 6) & 0x3f));
        } else {
            result += char(0xf0 | (c >> 18));
            result += char(0x80 | ((c >> 12) & 0x3f));
            result += char(0x80 | ((c >> 6) & 0x3f));
        }
        result += char(0x80 | (c & 0x3f));
    }
    return result;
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
