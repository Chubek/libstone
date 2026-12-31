#pragma once

#include "ast_contract.hpp"

#include <charconv>
#include <cmath>

namespace mlvm::ilkern::detail::frontend_contract {

class Lexer {
public:
    Lexer(std::string_view input, std::string_view grammar, bool trivia)
        : input_(input), grammar_(grammar), trivia_(trivia) {}

    Value scan()
    {
        while (position_ < input_.size()) {
            mark();
            const auto ch = peek();
            if (ch == '\n') {
                advance();
                if (trivia_)
                    token("NEWLINE");
            } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\f' || ch == '\v') {
                while (peek() != '\0' && std::string_view(" \t\r\f\v").find(peek()) != input_.npos)
                    advance();
                if (trivia_)
                    token("WHITESPACE");
            } else if (starts("//") || starts("/*")) {
                comment();
            } else if (ch == '"' || ch == '\'') {
                quoted(ch);
            } else if (digit(ch) || (ch == '.' && digit(peek(1)))) {
                number();
            } else if (letter(ch)) {
                do {
                    advance();
                } while (letter(peek()) || digit(peek()));
                const auto word = input_.substr(start_, position_ - start_);
                token(keyword(word) ? "KEYWORD" : "IDENT");
            } else if (!punctuation()) {
                error("L001", "unexpected character");
                advance();
                token("ILLEGAL");
            }
        }
        mark();
        token("EOF");
        auto value = object();
        put(value.get(), "tokens", std::move(tokens_));
        put(value.get(), "diagnostics", std::move(diagnostics_));
        return value;
    }

private:
    const std::string_view input_;
    const std::string_view grammar_;
    const bool trivia_;
    Value tokens_ = array();
    Value diagnostics_ = array();
    size_t position_ = 0, line_ = 1, column_ = 1;
    size_t start_ = 0, start_line_ = 1, start_column_ = 1;

    static bool digit(char ch) { return ch >= '0' && ch <= '9'; }
    static bool letter(char ch)
    {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
    }

    char peek(size_t offset = 0) const
    {
        return offset < input_.size() - position_ ? input_[position_ + offset] : '\0';
    }

    bool starts(std::string_view value) const { return input_.substr(position_).starts_with(value); }

    void advance(size_t count = 1)
    {
        for (size_t i = 0; i < count; ++i) {
            if (input_[position_++] == '\n') {
                ++line_;
                column_ = 1;
            } else {
                ++column_;
            }
        }
    }

    void mark()
    {
        start_ = position_;
        start_line_ = line_;
        start_column_ = column_;
    }

    void token(std::string_view type, Value value = {})
    {
        auto entry = object();
        put(entry.get(), "kind", string(type));
        put(entry.get(), "text", string(input_.substr(start_, position_ - start_)));
        put(entry.get(), "value", value ? std::move(value) : clone(nullptr));
        put(entry.get(), "pos", integer(start_));
        put(entry.get(), "line", integer(start_line_));
        put(entry.get(), "col", integer(start_column_));
        put(entry.get(), "end_line", integer(line_));
        put(entry.get(), "end_col", integer(column_));
        push(tokens_.get(), std::move(entry));
    }

    void error(std::string_view code, std::string_view message)
    {
        auto entry = object();
        put(entry.get(), "code", string(code));
        put(entry.get(), "message", string(message));
        put(entry.get(), "pos", integer(start_));
        put(entry.get(), "line", integer(start_line_));
        put(entry.get(), "col", integer(start_column_));
        push(diagnostics_.get(), std::move(entry));
    }

    void comment()
    {
        const bool block = starts("/*");
        advance(2);
        if (block) {
            size_t depth = 1;
            while (peek() && depth) {
                if (starts("/*")) {
                    ++depth;
                    advance(2);
                } else if (starts("*/")) {
                    --depth;
                    advance(2);
                } else {
                    advance();
                }
            }
            if (depth)
                error("L002", "unterminated block comment");
        } else {
            while (peek() && peek() != '\n')
                advance();
        }
        if (trivia_)
            token("COMMENT");
    }

    void quoted(char quote)
    {
        const bool triple = quote == '"' && starts("\"\"\"");
        advance(triple ? 3 : 1);
        std::string cooked;
        bool representable = true;
        while (peek() && (triple || peek() != '\n')) {
            if (triple ? starts("\"\"\"") : peek() == quote) {
                advance(triple ? 3 : 1);
                if (quote == '\'' && cooked.size() != 1) {
                    error("L005", "expected one byte in character literal");
                    representable = false;
                }
                token(quote == '"' ? "STRING" : "CHAR", representable ? string(cooked) : Value{});
                return;
            }
            char ch = peek();
            if (ch == '\\' && peek(1) && (triple || peek(1) != '\n')) {
                advance();
                ch = peek();
                switch (ch) {
                case 'n': ch = '\n'; break;
                case 'r': ch = '\r'; break;
                case 't': ch = '\t'; break;
                case '0':
                    error("L012", "NUL escape cannot be represented in an MLVM string");
                    representable = false;
                    break;
                }
            }
            cooked += ch;
            advance();
        }
        error(triple ? "L003" : quote == '"' ? "L004" : "L006", "unterminated literal");
        token(quote == '"' ? "STRING" : "CHAR");
    }

    void number()
    {
        int base = 10;
        if (peek() == '0') {
            switch (peek(1)) {
            case 'x': case 'X': base = 16; break;
            case 'b': case 'B': base = 2; break;
            case 'o': case 'O': base = 8; break;
            }
        }
        if (base != 10)
            advance(2);
        const auto digits = position_;
        while (digit(peek()) ? peek() - '0' < base :
               base == 16 && ((peek() >= 'a' && peek() <= 'f') || (peek() >= 'A' && peek() <= 'F')))
            advance();
        bool floating = false;
        if (base == 10 && peek() == '.' && digit(peek(1))) {
            floating = true;
            advance();
            while (digit(peek()))
                advance();
        }
        if (base == 10 && (peek() == 'e' || peek() == 'E')) {
            const auto exponent_start = peek(1) == '+' || peek(1) == '-' ? 2 : 1;
            if (digit(peek(exponent_start))) {
                floating = true;
                advance(exponent_start);
                while (digit(peek()))
                    advance();
            }
        }
        const auto literal = input_.substr(digits, position_ - digits);
        const auto end = literal.data() + literal.size();
        if (floating) {
            double value = 0;
            const auto parsed = std::from_chars(literal.data(), end, value);
            if (parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value)) {
                token("FLOAT", owned(mlvm_k_number(value)));
                return;
            }
        } else {
            long long value = 0;
            const auto parsed = std::from_chars(literal.data(), end, value, base);
            if (parsed.ec == std::errc{} && parsed.ptr == end) {
                token("INT", integer(value));
                return;
            }
        }
        error("L010", "invalid or out-of-range numeric literal");
        token(floating ? "FLOAT" : "INT");
    }

    bool keyword(std::string_view word) const
    {
        constexpr std::string_view c[] = {
            "if", "else", "while", "for", "return", "break", "continue", "fn", "let", "var",
            "const", "struct", "switch", "case", "default", "true", "false", "null"
        };
        constexpr std::string_view python[] = {
            "def", "class", "if", "elif", "else", "while", "for", "return", "yield", "lambda",
            "import", "from", "as", "try", "except", "finally", "raise", "with", "in", "is",
            "not", "and", "or", "pass", "break", "continue", "global", "nonlocal", "assert",
            "del", "True", "False", "None"
        };
        if (grammar_ == "python_like")
            return std::ranges::find(python, word) != std::end(python);
        return grammar_ != "default" && std::ranges::find(c, word) != std::end(c);
    }

    bool punctuation()
    {
        constexpr std::string_view c[] = {
            "..=", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "->", "=>",
            "+=", "-=", "*=", "/=", "%=", "**", "::", ".."
        };
        constexpr std::string_view python[] = {
            "**=", "//=", "<=", ">=", "==", "!=", "->", "**", "//", "+=", "-=", "*=", "/=", "%=", ":=", "@"
        };
        const std::string_view *first = grammar_ == "python_like" ? std::begin(python) : std::begin(c);
        const std::string_view *last = grammar_ == "python_like" ? std::end(python) : std::end(c);
        for (const auto *op = first; op != last; ++op) {
            if (starts(*op)) {
                advance(op->size());
                token("OP");
                return true;
            }
        }
        constexpr std::string_view characters = "(){}[],;:";
        constexpr std::string_view kinds[] = {
            "LPAREN", "RPAREN", "LBRACE", "RBRACE", "LBRACKET", "RBRACKET", "COMMA", "SEMI", "COLON"
        };
        const auto index = characters.find(peek());
        const bool ordinary = std::string_view("+-*/%=<>!&|^~?.@$#").find(peek()) != input_.npos;
        if (index == characters.npos && !ordinary)
            return false;
        advance();
        token(ordinary ? "PUNCT" : kinds[index]);
        return true;
    }
};

inline Value lex(Node source, Node payload)
{
    const auto input = field(source, payload, "source");
    if (!kind(input, MLVM_K_STRING))
        throw std::invalid_argument("tokenize_source requires a source string");
    const auto grammar_arg = field(source, payload, "grammar");
    auto grammar = text(grammar_arg, "domil");
    if (grammar == "c" || grammar == "clike" || grammar == "c-like")
        grammar = "c_like";
    if (grammar == "python" || grammar == "pylike" || grammar == "python-like")
        grammar = "python_like";
    if ((grammar_arg && !kind(grammar_arg, MLVM_K_STRING)) ||
        (grammar != "default" && grammar != "c_like" && grammar != "domil" && grammar != "python_like"))
        throw std::invalid_argument("unknown lexical grammar");
    const auto keep_trivia = flag(field(source, payload, "keep_trivia"), "keep_trivia");
    return Lexer(text(input), grammar, keep_trivia).scan();
}

} // namespace mlvm::ilkern::detail::frontend_contract
