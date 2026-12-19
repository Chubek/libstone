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
Tokens scan(string_view s, bool &comment, size_t line) {
    static const auto lexer = punctuation();
    Tokens out;
    bool gap = false;
    for (size_t i = 0; i < s.size();) {
        auto rest = s.substr(i);
        unsigned char ch = s[i];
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
        if (isspace(ch)) {
            gap = true;
            line += ch == '\n';
            ++i;
            continue;
        }
        size_t start = i;
        Kind k = punct;
        size_t prefix = rest.starts_with("u8") ? 2 : (ch == 'L' || ch == 'u' || ch == 'U');
        auto id = [&](size_t p) {
            unsigned char c = s[p];
            return isalpha(c) || c == '_' || c >= 128 ||
                   (c == '\\' && p + 1 < s.size() && (s[p + 1] == 'u' || s[p + 1] == 'U'));
        };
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
        } else if (isdigit(ch) ||
                   (ch == '.' && i + 1 < s.size() && isdigit((unsigned char)s[i + 1]))) {
            k = number;
            ++i;
            while (i < s.size()) {
                auto c = s[i];
                if (id(i) || isdigit((unsigned char)c) || c == '.' ||
                    (c == '\'' && i + 1 < s.size() &&
                     (id(i + 1) || isdigit((unsigned char)s[i + 1]))) ||
                    ((c == '+' || c == '-') &&
                     string_view("eEpP").find(s[i - 1]) != string_view::npos))
                    ++i;
                else
                    break;
            }
        } else if (id(i)) {
            k = ident;
            while (i < s.size() && (id(i) || isdigit((unsigned char)s[i]))) {
                if (s[i++] == '\\') {
                    size_t digits = s[i++] == 'u' ? 4 : 8;
                    while (digits--) {
                        require(i < s.size() && isxdigit((unsigned char)s[i]),
                                "bad universal character name");
                        ++i;
                    }
                }
            }
        } else if (lexer.next(s, i).status != firestone::lr::LexStatus::Token)
            k = other;
        out.push_back({string(s.substr(start, i - start)), k, start, i, line, gap, {}});
        gap = false;
        require(out.size() <= 2000000, "token budget exceeded");
    }
    return out;
}
