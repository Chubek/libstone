#include "dombuild/beeld_parser.h"
#include <cctype>
#include <cstring>
#include <sstream>
#include <unordered_map>

namespace dombuild {

enum class TokenKind {
    Eof,
    Identifier,
    String,
    Number,
    Lbrace,
    Rbrace,
    Lbracket,
    Rbracket,
    Lparen,
    Rparen,
    Equal,
    Comma,
    Colon,
    Dot,
    Comment,
    Unknown,
};

struct Token {
    TokenKind kind = TokenKind::Unknown;
    std::string text;
    int line = 0;
    int column = 0;
};

static const std::unordered_map<std::string, TokenKind> keywords = {
    {"project", TokenKind::Identifier},
    {"import", TokenKind::Identifier},
    {"profile", TokenKind::Identifier},
    {"buildlet", TokenKind::Identifier},
    {"toolchain", TokenKind::Identifier},
    {"option", TokenKind::Identifier},
    {"default", TokenKind::Identifier},
    {"lua", TokenKind::Identifier},
    {"meta", TokenKind::Identifier},
    {"if", TokenKind::Identifier},
    {"else", TokenKind::Identifier},
    {"for", TokenKind::Identifier},
    {"in", TokenKind::Identifier},
    {"return", TokenKind::Identifier},
    {"true", TokenKind::Identifier},
    {"false", TokenKind::Identifier},
    {"as", TokenKind::Identifier},
};

class BeeldLexer {
public:
    explicit BeeldLexer(const std::string &source, const std::string &name)
        : source_(source), name_(name), pos_(0), line_(1), col_(1) {}

    Token next() {
        skip_whitespace();
        if (pos_ >= source_.size()) return make_token(TokenKind::Eof);

        char c = source_[pos_];

        if (c == '#') return read_comment();
        if (c == '"') return read_string();
        if (c == '{') return read_char(TokenKind::Lbrace);
        if (c == '}') return read_char(TokenKind::Rbrace);
        if (c == '[') return read_char(TokenKind::Lbracket);
        if (c == ']') return read_char(TokenKind::Rbracket);
        if (c == '(') return read_char(TokenKind::Lparen);
        if (c == ')') return read_char(TokenKind::Rparen);
        if (c == '=') return read_char(TokenKind::Equal);
        if (c == ',') return read_char(TokenKind::Comma);
        if (c == ':') return read_char(TokenKind::Colon);
        if (c == '.') return read_char(TokenKind::Dot);
        if (std::isdigit(c) || (c == '-' && pos_ + 1 < source_.size() && std::isdigit(source_[pos_ + 1]))) {
            return read_number();
        }
        if (std::isalpha(c) || c == '_') return read_identifier();

        return read_char(TokenKind::Unknown);
    }

    const std::string &source_name() const { return name_; }

private:
    std::string source_;
    std::string name_;
    size_t pos_;
    int line_;
    int col_;

    void skip_whitespace() {
        while (pos_ < source_.size()) {
            char c = source_[pos_];
            if (c == ' ' || c == '\t' || c == '\r') {
                advance();
            } else if (c == '\n') {
                advance();
                line_++;
                col_ = 1;
            } else {
                break;
            }
        }
    }

    void advance() {
        if (pos_ < source_.size()) {
            pos_++;
            col_++;
        }
    }

    Token make_token(TokenKind kind, const std::string &text = "") {
        Token t;
        t.kind = kind;
        t.text = text;
        t.line = line_;
        t.column = col_;
        return t;
    }

    Token read_char(TokenKind kind) {
        Token t = make_token(kind, std::string(1, source_[pos_]));
        advance();
        return t;
    }

    Token read_comment() {
        std::string text;
        while (pos_ < source_.size() && source_[pos_] != '\n') {
            text += source_[pos_];
            advance();
        }
        return make_token(TokenKind::Comment, text);
    }

    Token read_string() {
        advance(); // skip opening quote
        std::string text;
        while (pos_ < source_.size() && source_[pos_] != '"') {
            if (source_[pos_] == '\\' && pos_ + 1 < source_.size()) {
                advance();
                char esc = source_[pos_];
                switch (esc) {
                    case 'n': text += '\n'; break;
                    case 't': text += '\t'; break;
                    case '\\': text += '\\'; break;
                    case '"': text += '"'; break;
                    default: text += esc; break;
                }
            } else {
                text += source_[pos_];
            }
            advance();
        }
        if (pos_ < source_.size()) advance(); // skip closing quote
        return make_token(TokenKind::String, text);
    }

    Token read_number() {
        std::string text;
        if (source_[pos_] == '-') { text += '-'; advance(); }
        while (pos_ < source_.size() && std::isdigit(source_[pos_])) {
            text += source_[pos_];
            advance();
        }
        return make_token(TokenKind::Number, text);
    }

    Token read_identifier() {
        std::string text;
        while (pos_ < source_.size() && (std::isalnum(source_[pos_]) || source_[pos_] == '_' || source_[pos_] == '-')) {
            text += source_[pos_];
            advance();
        }
        return make_token(TokenKind::Identifier, text);
    }
};

} // namespace dombuild
