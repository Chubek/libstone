#pragma once
#include "diagnostic.hpp"
#include "source.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
namespace ccamr {
/// Lua 5.4 token inventory. Order is normative in `docs/CONTRACT.md`; new
/// enumerators may only be appended and must be announced to the parser owner.
/// The CCAMR extensions `directive_open` and `arrow` are produced only for the
/// contiguous bytes `{!` and `->`, respectively. The parser consumes
/// `directive_open` plus the following tokens as a `Directive`; `arrow` is an
/// infix operator in both expressions and type annotations.
enum class TokenKind {
    end, name, number, string,
    kw_and, kw_break, kw_do, kw_else, kw_elseif, kw_end, kw_false, kw_for,
    kw_function, kw_goto, kw_if, kw_in, kw_local, kw_nil, kw_not, kw_or,
    kw_repeat, kw_return, kw_then, kw_true, kw_until, kw_while,
    plus, minus, star, slash, dslash, percent, caret, hash, amp, tilde, pipe,
    shl, shr, eq, ne, le, ge, lt, gt, assign,
    lparen, rparen, lbrace, rbrace, lbracket, rbracket,
    semicolon, colon, dcolon, comma, dot, concat, ellipsis,
    directive_open, arrow
};

struct Token {
    TokenKind kind;
    std::string text;
    Span span;
    char string_quote = '\0';  // '[' for a long-bracket string
    std::size_t bracket_level = 0;
};

inline const char* to_string(TokenKind kind) noexcept {
    switch (kind) {
    case TokenKind::end: return "eof";
    case TokenKind::name: return "name";
    case TokenKind::number: return "number";
    case TokenKind::string: return "string";
    case TokenKind::kw_and: return "and";
    case TokenKind::kw_break: return "break";
    case TokenKind::kw_do: return "do";
    case TokenKind::kw_else: return "else";
    case TokenKind::kw_elseif: return "elseif";
    case TokenKind::kw_end: return "end";
    case TokenKind::kw_false: return "false";
    case TokenKind::kw_for: return "for";
    case TokenKind::kw_function: return "function";
    case TokenKind::kw_goto: return "goto";
    case TokenKind::kw_if: return "if";
    case TokenKind::kw_in: return "in";
    case TokenKind::kw_local: return "local";
    case TokenKind::kw_nil: return "nil";
    case TokenKind::kw_not: return "not";
    case TokenKind::kw_or: return "or";
    case TokenKind::kw_repeat: return "repeat";
    case TokenKind::kw_return: return "return";
    case TokenKind::kw_then: return "then";
    case TokenKind::kw_true: return "true";
    case TokenKind::kw_until: return "until";
    case TokenKind::kw_while: return "while";
    case TokenKind::plus: return "+";
    case TokenKind::minus: return "-";
    case TokenKind::star: return "*";
    case TokenKind::slash: return "/";
    case TokenKind::dslash: return "//";
    case TokenKind::percent: return "%";
    case TokenKind::caret: return "^";
    case TokenKind::hash: return "#";
    case TokenKind::amp: return "&";
    case TokenKind::tilde: return "~";
    case TokenKind::pipe: return "|";
    case TokenKind::shl: return "<<";
    case TokenKind::shr: return ">>";
    case TokenKind::eq: return "==";
    case TokenKind::ne: return "~=";
    case TokenKind::le: return "<=";
    case TokenKind::ge: return ">=";
    case TokenKind::lt: return "<";
    case TokenKind::gt: return ">";
    case TokenKind::assign: return "=";
    case TokenKind::lparen: return "(";
    case TokenKind::rparen: return ")";
    case TokenKind::lbrace: return "{";
    case TokenKind::rbrace: return "}";
    case TokenKind::lbracket: return "[";
    case TokenKind::rbracket: return "]";
    case TokenKind::semicolon: return ";";
    case TokenKind::colon: return ":";
    case TokenKind::dcolon: return "::";
    case TokenKind::comma: return ",";
    case TokenKind::dot: return ".";
    case TokenKind::concat: return "..";
    case TokenKind::ellipsis: return "...";
    case TokenKind::directive_open: return "{!";
    case TokenKind::arrow: return "->";
    }
    return "?";
}

/// @implstring Lexical helpers shared by the scanner and later phases. These
/// are byte-oriented on purpose: Lua identifiers in the default C locale are
/// ASCII, and spans are byte spans.
namespace lexer_detail {
inline bool is_alpha(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
inline bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }
inline bool is_xdigit(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
inline bool is_alnum(char c) noexcept { return is_alpha(c) || is_digit(c); }
inline bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}
inline bool is_newline(char c) noexcept { return c == '\n' || c == '\r'; }
inline int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}
inline TokenKind keyword_kind(std::string_view word) noexcept {
    struct Entry { std::string_view spelling; TokenKind kind; };
    static constexpr Entry table[] = {
        {"and", TokenKind::kw_and}, {"break", TokenKind::kw_break}, {"do", TokenKind::kw_do},
        {"else", TokenKind::kw_else}, {"elseif", TokenKind::kw_elseif}, {"end", TokenKind::kw_end},
        {"false", TokenKind::kw_false}, {"for", TokenKind::kw_for}, {"function", TokenKind::kw_function},
        {"goto", TokenKind::kw_goto}, {"if", TokenKind::kw_if}, {"in", TokenKind::kw_in},
        {"local", TokenKind::kw_local}, {"nil", TokenKind::kw_nil}, {"not", TokenKind::kw_not},
        {"or", TokenKind::kw_or}, {"repeat", TokenKind::kw_repeat}, {"return", TokenKind::kw_return},
        {"then", TokenKind::kw_then}, {"true", TokenKind::kw_true}, {"until", TokenKind::kw_until},
        {"while", TokenKind::kw_while},
    };
    for (const Entry& entry : table)
        if (entry.spelling == word) return entry.kind;
    return TokenKind::name;
}
}  // namespace lexer_detail

/// @implstring Decide whether a numeral's raw spelling denotes a Lua *integer*.
/// This mirrors `l_str2int` from Lua 5.4: hexadecimal literals wrap modulo
/// 2^64 (`0xFFFFFFFFFFFFFFFF` is -1), decimal literals that do not fit in
/// `std::int64_t` are rejected here and therefore become floats. The canonical
/// value conversion lives in `number.hpp`; these helpers exist so the lexer
/// boundary is testable without depending on that header.
inline bool lex_numeral_is_integer(std::string_view raw) noexcept {
    std::size_t i = 0;
    bool negative = false;
    if (i < raw.size() && (raw[i] == '+' || raw[i] == '-')) negative = raw[i++] == '-';
    if (raw.size() - i > 2 && raw[i] == '0' && (raw[i + 1] == 'x' || raw[i + 1] == 'X')) {
        i += 2;
        const std::size_t digits = raw.size() - i;
        if (digits == 0) return false;
        std::uint64_t value = 0;
        for (std::size_t k = i; k < raw.size(); ++k) {
            if (!lexer_detail::is_xdigit(raw[k])) return false;
            value = value * 16u + static_cast<std::uint64_t>(lexer_detail::hex_value(raw[k]));
        }
        (void)value;
        (void)negative;
        return true;  // hexadecimal integers wrap; they never become floats
    }
    if (i == raw.size()) return false;
    std::uint64_t value = 0;
    const std::uint64_t max = negative ? static_cast<std::uint64_t>(INT64_MAX) + 1u
                                       : static_cast<std::uint64_t>(INT64_MAX);
    for (std::size_t k = i; k < raw.size(); ++k) {
        if (!lexer_detail::is_digit(raw[k])) return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(raw[k] - '0');
        if (value > (max - digit) / 10u) return false;  // overflow: Lua makes a float
        value = value * 10u + digit;
    }
    return true;
}

/// Value of a numeral accepted by `lex_numeral_is_integer`; hexadecimal
/// spelling wraps modulo 2^64 just like Lua. Precondition: the predicate held.
inline std::int64_t lex_numeral_integer(std::string_view raw) noexcept {
    std::size_t i = 0;
    bool negative = false;
    if (i < raw.size() && (raw[i] == '+' || raw[i] == '-')) negative = raw[i++] == '-';
    std::uint64_t value = 0;
    if (raw.size() - i > 2 && raw[i] == '0' && (raw[i + 1] == 'x' || raw[i + 1] == 'X')) {
        for (std::size_t k = i + 2; k < raw.size(); ++k)
            value = value * 16u + static_cast<std::uint64_t>(lexer_detail::hex_value(raw[k]));
    } else {
        for (std::size_t k = i; k < raw.size(); ++k) value = value * 10u + static_cast<std::uint64_t>(raw[k] - '0');
    }
    if (negative) value = 0u - value;
    return static_cast<std::int64_t>(value);
}

// ---------------------------------------------------------------------------
// Scanner. Kept in a detail namespace so its helpers do not join the public
// ABI; `lex()` below is the whole public surface.
// ---------------------------------------------------------------------------
namespace lexer_detail {

class Lexer {
public:
    Lexer(std::string_view source, Limits limits) : src_(source), lim_(limits) {
        check_source_size(source, limits);
        // `#!` is not valid Lua, so skipping it cannot hide a valid program;
        // a bare leading '#' still lexes as the length operator.
        if (src_.size() >= 2 && src_[0] == '#' && src_[1] == '!') skip_shebang();
    }

    static void check_source_size(std::string_view source, Limits limits) {
        if (source.size() > limits.source_bytes)
            throw Error(Span{}, "source size limit exceeded (" + std::to_string(source.size()) +
                               " bytes > " + std::to_string(limits.source_bytes) + ")",
                        ErrorCategory::limit);
    }

    Token next() {
        skip_space_and_comments();
        if (eof()) return {TokenKind::end, {}, span_here()};
        if (count_ >= lim_.tokens)
            raise(span_here(), "token limit exceeded (" + std::to_string(lim_.tokens) + ")",
                  ErrorCategory::limit);
        ++count_;
        lex_token();
        return std::move(token_);
    }

    std::vector<Token> run() {
        std::vector<Token> out;
        for (;;) {
            out.push_back(next());
            if (out.back().kind == TokenKind::end) return out;
        }
    }

private:
    using Size = std::size_t;
    static constexpr Size kNoLevel = static_cast<Size>(-1);

    // ---- position ---------------------------------------------------------
    bool eof() const noexcept { return offset_ >= src_.size(); }
    char cur() const noexcept { return eof() ? '\0' : src_[offset_]; }
    char ahead(Size n) const noexcept { return offset_ + n < src_.size() ? src_[offset_ + n] : '\0'; }
    Position here() const noexcept { return Position{offset_, line_, column_}; }
    Span span_here() const noexcept { const Position p = here(); return Span{p, p}; }
    Span span_from(Position begin) const noexcept { return Span{begin, here()}; }

    /// Consume one logical character. A CRLF or LFCR pair counts as one line
    /// break and is consumed in one step, matching `inclinenumber` in Lua.
    void advance() {
        if (eof()) return;
        const char c = src_[offset_++];
        if (is_newline(c)) {
            if (!eof() && is_newline(src_[offset_]) && src_[offset_] != c) ++offset_;
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
    }

    [[noreturn]] void raise(Span where, std::string message, ErrorCategory category) const {
        Error error(where, std::move(message), category);
        if (category == ErrorCategory::lexical) error.with_reported_line(line_);
        throw error;
    }
    [[noreturn]] void raise_here(std::string message, ErrorCategory category) const {
        raise(span_here(), std::move(message), category);
    }

    // ---- whitespace and comments -----------------------------------------
    void skip_shebang() {
        advance();
        while (!eof() && !is_newline(cur())) advance();
        if (!eof()) advance();  // the line break belongs to the shebang line
    }

    void skip_space_and_comments() {
        for (;;) {
            if (!eof() && is_space(cur())) { advance(); continue; }
            if (!eof() && cur() == '-' && ahead(1) == '-') { read_comment(); continue; }
            break;
        }
    }

    /// Long-bracket opener at the current offset: 0 for `[[`, N for `[===[`,
    /// or kNoLevel when the bytes are not a long bracket at all. Consumes
    /// nothing, so `--[x` correctly falls back to a short comment.
    Size long_bracket_level_at(Size offset) const noexcept {
        if (offset >= src_.size() || src_[offset] != '[') return kNoLevel;
        Size i = offset + 1, level = 0;
        while (i < src_.size() && src_[i] == '=') { ++i; ++level; }
        if (i < src_.size() && src_[i] == '[') return level;
        return kNoLevel;
    }

    void check_level(Size level, Span where) const {
        if (level > lim_.long_bracket_level)
            raise(where, "long bracket level too deep (" + std::to_string(level) +
                             " > " + std::to_string(lim_.long_bracket_level) + ")",
                  ErrorCategory::limit);
    }

    void read_comment() {
        const Position begin = here();
        const Size start = offset_;
        advance(); advance();  // "--"
        const Size level = long_bracket_level_at(offset_);
        if (level != kNoLevel) {
            check_level(level, span_from(begin));
            read_long_bracket(level, begin, true);
            return;
        }
        while (!eof() && !is_newline(cur())) {
            if (offset_ - start > lim_.comment_bytes)
                raise(span_from(begin), "comment size limit exceeded (" + std::to_string(lim_.comment_bytes) + ")",
                      ErrorCategory::limit);
            advance();
        }
    }

    /// Consume one long bracket (comment when `comment`). Returns the decoded
    /// text for strings and an empty string for comments. `open` is the span
    /// start of the opening bracket for diagnostics.
    std::string read_long_bracket(Size level, Position open, bool comment) {
        const Size start = offset_;
        advance();  // '['
        for (Size i = 0; i < level; ++i) advance();  // '=' run
        advance();  // second '['
        if (!eof() && is_newline(cur())) advance();  // first-newline skip rule
        std::string text;
        for (;;) {
            if (eof())
                raise(span_from(open), std::string("unfinished long ") + (comment ? "comment" : "string") +
                                           " (starting at line " + std::to_string(open.line) + ") near <eof>",
                      ErrorCategory::lexical);
            const char c = cur();
            if (c == ']') {
                bool closes = ahead(level + 1) == ']';
                for (Size i = 1; closes && i <= level; ++i) closes = ahead(i) == '=';
                if (closes) {
                    for (Size i = 0; i < level + 2; ++i) advance();
                    return text;
                }
            }
            if (comment) {
                if (offset_ - start > lim_.comment_bytes)
                    raise(span_from(open), "comment size limit exceeded (" +
                                              std::to_string(lim_.comment_bytes) + ")",
                          ErrorCategory::limit);
            } else if (is_newline(c)) {
                // Lua normalises every line break inside a long string to '\n'.
                if (text.size() >= lim_.string_bytes)
                    raise(span_from(open), "string literal size limit exceeded (" +
                                              std::to_string(lim_.string_bytes) + ")",
                          ErrorCategory::limit);
                text += '\n';
            } else {
                if (text.size() >= lim_.string_bytes)
                    raise(span_from(open), "string literal size limit exceeded (" +
                                              std::to_string(lim_.string_bytes) + ")",
                          ErrorCategory::limit);
                text += c;
            }
            advance();
        }
    }

    // ---- short strings ----------------------------------------------------
    std::string read_short_string() {
        const Position begin = here();
        const char quote = cur();
        advance();
        std::string text;
        for (;;) {
            if (eof()) raise(span_from(begin), "unfinished string near <eof>", ErrorCategory::lexical);
            const char c = cur();
            if (c == quote) { advance(); return text; }
            if (is_newline(c))
                raise(span_from(begin), std::string("unfinished string near '") + quote + text.c_str() +
                                        "'", ErrorCategory::lexical);
            if (c == '\\') {
                read_escape(text, begin);
            } else {
                text += c;
                advance();
            }
            if (text.size() > lim_.string_bytes)
                raise(span_from(begin), "string literal size limit exceeded (" +
                                            std::to_string(lim_.string_bytes) + ")",
                      ErrorCategory::limit);
        }
    }

    /// Lua 5.4 extended UTF-8 encoding (`luaO_utf8esc`): values up to
    /// 0x7FFFFFFF use one to six bytes, not just the four standard ones.
    static void append_utf8(std::string& out, unsigned long x) {
        char buffer[8];
        int n = 1;
        if (x < 0x80) {
            buffer[7] = static_cast<char>(x);
        } else {
            unsigned int max_fit = 0x3f;
            do {
                buffer[8 - (n++)] = static_cast<char>(0x80 | (x & 0x3f));
                x >>= 6;
                max_fit >>= 1;
            } while (x > max_fit);
            buffer[8 - n] = static_cast<char>((~max_fit << 1) | x);
        }
        for (int i = 8 - n; i < 8; ++i) out += buffer[i];
    }

    void read_escape(std::string& out, Position string_begin) {
        const Position escape = here();
        advance();  // '\\'
        if (eof())
            raise(span_from(string_begin), "unfinished string near <eof>", ErrorCategory::lexical);
        const auto escape_error = [&](const char* reason) {
            std::string spelling(1, src_[string_begin.offset]);
            spelling += out;
            spelling += src_.substr(escape.offset, offset_ - escape.offset);
            if (!eof()) spelling += cur();
            raise(span_from(escape), std::string(reason) + " near '" + spelling.c_str() + "'",
                  ErrorCategory::lexical);
        };
        const char c = cur();
        switch (c) {
        case 'a': out += '\a'; advance(); return;
        case 'b': out += '\b'; advance(); return;
        case 'f': out += '\f'; advance(); return;
        case 'n': out += '\n'; advance(); return;
        case 'r': out += '\r'; advance(); return;
        case 't': out += '\t'; advance(); return;
        case 'v': out += '\v'; advance(); return;
        case '\\': case '"': case '\'': out += c; advance(); return;
        case '\n': case '\r': advance(); out += '\n'; return;  // escaped line break
        case 'z':
            advance();
            while (!eof() && is_space(cur())) advance();
            return;
        case 'x': {
            advance();
            int value = 0;
            for (int i = 0; i < 2; ++i) {
                if (!is_xdigit(cur())) escape_error("hexadecimal digit expected");
                value = value * 16 + hex_value(cur());
                advance();
            }
            out += static_cast<char>(value);
            return;
        }
        case 'u': {
            advance();
            if (cur() != '{') escape_error("missing '{'");
            advance();
            if (!is_xdigit(cur())) escape_error("hexadecimal digit expected");
            // Lua bounds the *value* at 0x7FFFFFFF, not the digit count, so
            // any number of leading zeros is accepted (\u{00000048}).
            unsigned long value = 0;
            while (!eof() && is_xdigit(cur())) {
                if (value > 0x7FFFFFFFul / 16u) escape_error("UTF-8 value too large");
                value = value * 16u + static_cast<unsigned long>(hex_value(cur()));
                advance();
            }
            if (cur() != '}') escape_error("missing '}'");
            advance();
            append_utf8(out, value);
            return;
        }
        default:
            if (is_digit(c)) {
                int value = 0;
                int digits = 0;
                while (digits < 3 && is_digit(cur())) {
                    value = value * 10 + (cur() - '0');
                    ++digits;
                    advance();
                }
                if (value > 255) escape_error("decimal escape too large");
                out += static_cast<char>(value);
                return;
            }
            escape_error("invalid escape sequence");
        }
    }

    // ---- numerals ---------------------------------------------------------
    /// Validate a raw numeral spelling with Lua 5.4's grammar: decimal
    /// `ddd[.ddd][e[+-]ddd]` or hexadecimal `0xhhh[.hhh][p[+-]ddd]`, with at
    /// least one mantissa digit and at least one exponent digit when present.
    static bool numeral_valid(std::string_view raw) noexcept {
        Size i = 0;
        const bool hex = raw.size() > 2 && raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X');
        if (hex) i = 2;
        Size digits = 0;
        const auto scan = [&](bool Hex) {
            while (i < raw.size() && (Hex ? is_xdigit(raw[i]) : is_digit(raw[i]))) { ++i; ++digits; }
        };
        scan(hex);
        if (i < raw.size() && raw[i] == '.') { ++i; scan(hex); }
        if (digits == 0) return false;
        if (hex) {
            if (i < raw.size() && (raw[i] == 'p' || raw[i] == 'P')) {
                ++i;
                if (i < raw.size() && (raw[i] == '+' || raw[i] == '-')) ++i;
                Size exponent = 0;
                while (i < raw.size() && is_digit(raw[i])) { ++i; ++exponent; }
                if (exponent == 0) return false;
            }
        } else if (i < raw.size() && (raw[i] == 'e' || raw[i] == 'E')) {
            ++i;
            if (i < raw.size() && (raw[i] == '+' || raw[i] == '-')) ++i;
            Size exponent = 0;
            while (i < raw.size() && is_digit(raw[i])) { ++i; ++exponent; }
            if (exponent == 0) return false;
        }
        return i == raw.size();
    }

    std::string read_numeral() {
        const Position begin = here();
        const Size start = offset_;
        advance();  // first digit, or a dot followed by a digit
        const bool hex = src_[start] == '0' && (cur() == 'x' || cur() == 'X');
        if (hex) advance();
        for (;;) {
            const char c = cur();
            if (c == (hex ? 'p' : 'e') || c == (hex ? 'P' : 'E')) {
                advance();
                if (cur() == '+' || cur() == '-') advance();
            } else if (is_xdigit(c) || c == '.') {
                advance();
            } else {
                break;
            }
        }
        // A numeral touching a letter is consumed and rejected, as in Lua.
        if (!eof() && (is_alnum(cur()) || cur() == '_')) advance();
        std::string raw(src_.substr(start, offset_ - start));
        if (!numeral_valid(raw))
            raise(span_from(begin), "malformed number near '" + raw + "'", ErrorCategory::lexical);
        return raw;
    }

    // ---- tokens -----------------------------------------------------------
    void push(TokenKind kind, std::string text, Position begin) {
        token_ = Token{kind, std::move(text), span_from(begin)};
    }

    void lex_name() {
        const Position begin = here();
        while (!eof() && is_alnum(cur())) advance();
        std::string text(src_.substr(begin.offset, offset_ - begin.offset));
        const TokenKind kind = keyword_kind(text);
        push(kind, std::move(text), begin);
    }

    void lex_operator() {
        const Position begin = here();
        const char c = cur();
        advance();
        const auto finish = [&](TokenKind kind) -> void {
            std::string text(src_.substr(begin.offset, offset_ - begin.offset));
            push(kind, std::move(text), begin);
        };
        switch (c) {
        case '+': finish(TokenKind::plus); return;
        case '-':
            if (cur() == '>') { advance(); finish(TokenKind::arrow); }
            else finish(TokenKind::minus);
            return;
        case '*': finish(TokenKind::star); return;
        case '/': if (cur() == '/') { advance(); finish(TokenKind::dslash); } else finish(TokenKind::slash); return;
        case '%': finish(TokenKind::percent); return;
        case '^': finish(TokenKind::caret); return;
        case '#': finish(TokenKind::hash); return;
        case '&': finish(TokenKind::amp); return;
        case '|': finish(TokenKind::pipe); return;
        case '~': if (cur() == '=') { advance(); finish(TokenKind::ne); } else finish(TokenKind::tilde); return;
        case '=': if (cur() == '=') { advance(); finish(TokenKind::eq); } else finish(TokenKind::assign); return;
        case '<':
            if (cur() == '=') { advance(); finish(TokenKind::le); }
            else if (cur() == '<') { advance(); finish(TokenKind::shl); }
            else finish(TokenKind::lt);
            return;
        case '>':
            if (cur() == '=') { advance(); finish(TokenKind::ge); }
            else if (cur() == '>') { advance(); finish(TokenKind::shr); }
            else finish(TokenKind::gt);
            return;
        case ':': if (cur() == ':') { advance(); finish(TokenKind::dcolon); } else finish(TokenKind::colon); return;
        case '.':
            if (cur() == '.') {
                advance();
                if (cur() == '.') { advance(); finish(TokenKind::ellipsis); }
                else finish(TokenKind::concat);
            } else {
                finish(TokenKind::dot);
            }
            return;
        case '(': finish(TokenKind::lparen); return;
        case ')': finish(TokenKind::rparen); return;
        case '{':
            if (cur() == '!') { advance(); finish(TokenKind::directive_open); }
            else finish(TokenKind::lbrace);
            return;
        case '}': finish(TokenKind::rbrace); return;
        case '[': finish(TokenKind::lbracket); return;
        case ']': finish(TokenKind::rbracket); return;
        case ';': finish(TokenKind::semicolon); return;
        case ',': finish(TokenKind::comma); return;
        default: break;
        }
        std::string printable;
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte >= 0x20 && byte < 0x7f) {
            printable += c;
        } else {
            printable = "<\\" + std::to_string(byte) + ">";
        }
        raise(span_from(begin), byte == 0 ? "unexpected symbol" :
              "unexpected symbol near '" + printable + "'", ErrorCategory::lexical);
    }

    void lex_token() {
        const Position begin = here();
        const char c = cur();
        if (is_alpha(c)) { lex_name(); return; }
        if (is_digit(c) || (c == '.' && is_digit(ahead(1)))) {
            push(TokenKind::number, read_numeral(), begin);
            return;
        }
        if (c == '\'' || c == '"') {
            push(TokenKind::string, read_short_string(), begin);
            token_.string_quote = c;
            return;
        }
        if (c == '[') {
            const Size level = long_bracket_level_at(offset_);
            if (level != kNoLevel) {
                check_level(level, span_here());
                push(TokenKind::string, read_long_bracket(level, begin, false), begin);
                token_.string_quote = '[';
                token_.bracket_level = level;
                return;
            }
            if (ahead(1) == '=') {
                advance();
                while (cur() == '=') advance();
                raise(span_from(begin), "invalid long string delimiter near '" +
                      std::string(src_.substr(begin.offset, offset_ - begin.offset)) + "'",
                      ErrorCategory::lexical);
            }
        }
        lex_operator();
    }

    std::string_view src_;
    Limits lim_;
    Size offset_ = 0, line_ = 1, column_ = 1;
    Size count_ = 0;
    Token token_{};
};

}  // namespace lexer_detail

/// Tokenize one chunk. Whitespace and comments never appear in the stream but
/// their bytes are still covered by adjacent token spans. A final `end` token
/// always terminates the vector; its span is the empty span at end of input.
/// Throws `ccamr::Error` (`ErrorCategory::lexical` or `limit`) on malformed or
/// oversized input. Token `text` is the raw spelling for names, numerals,
/// keywords and operators and the decoded value for `string`.
inline std::vector<Token> lex(std::string_view source, Limits limits = {}) {
    return lexer_detail::Lexer(source, limits).run();
}

/// Additive overload: lex a named file and attach the file name to any
/// diagnostic so callers can render it with `SourceFile::render`.
inline std::vector<Token> lex(const SourceFile& file, Limits limits = {}) {
    try {
        return lexer_detail::Lexer(file.text(), limits).run();
    } catch (const Error& error) {
        Error copy = Error(error.where(), error.what(), error.category(), file.name());
        throw copy;
    }
}
}
