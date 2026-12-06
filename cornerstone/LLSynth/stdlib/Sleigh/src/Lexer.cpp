// Tokenizer for preprocessed SLEIGH source.
//
// The vocabulary mirrors the combined BaseLexer / DisplayLexer / SemanticLexer
// grammars from Ghidra.  The lexer is context free: it emits every operator it
// knows about, including the ones that are only meaningful inside display or
// p-code fragments (`f+`, `s>>`, `...`, `_`).  Parsers decide what is legal.
#include "SleighInternal.hpp"

#include <cctype>
#include <string>
#include <unordered_set>
#include <vector>

namespace sleigh {
namespace {

const std::unordered_set<std::string> &keywordSet() {
    static const std::unordered_set<std::string> keywords = {
        "alignment", "attach",   "big",       "bitrange", "build",
        "call",      "context",  "crossbuild", "dec",     "default",
        "define",    "endian",   "export",    "goto",     "hex",
        "little",    "local",    "macro",     "names",    "noflow",
        "offset",    "pcodeop",  "return",    "signed",   "size",
        "space",     "token",    "type",      "unimpl",   "values",
        "variables", "wordsize", "with",      "is",       "if"};
    return keywords;
}

const std::vector<std::string> &operatorList() {
    static const std::vector<std::string> operators = [] {
        std::vector<std::string> list = {
            // Longest spellings first so a single left-to-right scan can stop
            // at the first prefix match.
            "...", "f==", "f!=", "f<=", "f>=", "f<", "f>", "f+", "f-",
            "f*",  "f/",  "s>>", "s<=", "s>=", "s<", "s>", "s/", "s%",
            "$or", "$and", "$xor", "==", "!=", "<=", ">=", "||", "^^",
            "&&",  "<<",  ">>",  "{",  "}",  "[",  "]",  "(",  ")",  "_",
            ":",   ",",   "!",   "~",  ";",  "=",  "<",  ">",  "|",  "^",
            "&",   "+",   "-",   "*",  "/",  "%",  "@",  "?",  "$"};
        return list;
    }();
    return operators;
}

bool isIdentifierStart(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_' || c == '.';
}

bool isIdentifierContinue(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_' || c == '.';
}

size_t matchIdentifier(const std::string &source, size_t index) {
    if (index >= source.size() || !isIdentifierStart(source[index])) {
        return 0;
    }
    size_t end = index + 1;
    while (end < source.size() && isIdentifierContinue(source[end])) {
        ++end;
    }
    return end - index;
}

size_t matchOperator(const std::string &source, size_t index) {
    for (const std::string &op : operatorList()) {
        if (source.compare(index, op.size(), op) == 0) {
            return op.size();
        }
    }
    return 0;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

void appendUtf8(std::string &out, unsigned long codePoint) {
    if (codePoint <= 0x7F) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

std::string describe(const std::string &file, int line, int column) {
    std::string text;
    if (!file.empty()) {
        text += file;
        text += ':';
    }
    text += std::to_string(line);
    text += ':';
    text += std::to_string(column);
    return text;
}

} // namespace

const char *tokenKindName(TokenKind kind) {
    switch (kind) {
    case TokenKind::Identifier:
        return "identifier";
    case TokenKind::Integer:
        return "integer";
    case TokenKind::String:
        return "string";
    case TokenKind::Operator:
        return "operator";
    case TokenKind::Keyword:
        return "keyword";
    case TokenKind::Preprocessor:
        return "preprocessor";
    case TokenKind::Comment:
        return "comment";
    case TokenKind::End:
        return "end";
    }
    return "unknown";
}

bool isKeyword(const std::string &text) {
    return keywordSet().count(text) != 0;
}

bool isOperator(const std::string &text) {
    for (const std::string &op : operatorList()) {
        if (op == text) {
            return true;
        }
    }
    return false;
}

bool lex(const std::string &source, const std::string &filename,
         std::vector<Token> &out, std::string &error) {
    out.clear();
    error.clear();

    const size_t size = source.size();
    size_t index = 0;
    int line = 1;
    int column = 1;

    auto currentLocation = [&]() {
        Location location;
        location.file = filename;
        location.line = line;
        location.column = column;
        return location;
    };

    // Consume one byte while keeping the 1-based line/column counter current.
    // A CRLF pair counts as one line break, matching the preprocessor.
    auto advance = [&]() {
        char c = source[index++];
        if (c == '\n') {
            ++line;
            column = 1;
        } else if (c == '\r') {
            if (index < size && source[index] == '\n') {
                // The LF advance will bump the line counter.
                ++column;
            } else {
                ++line;
                column = 1;
            }
        } else {
            ++column;
        }
    };

    auto fail = [&](const Location &location, const std::string &message) {
        out.clear();
        error = message + " at " +
                describe(filename, location.line, location.column);
        return false;
    };

    auto emit = [&](TokenKind kind, const std::string &text,
                    const std::string &raw, const Location &location) {
        Token token;
        token.kind = kind;
        token.text = text;
        token.raw = raw;
        token.location = location;
        out.push_back(std::move(token));
    };

    while (index < size) {
        char c = source[index];

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' ||
            c == '\v') {
            advance();
            continue;
        }

        // Ghidra treats '#' as a line comment everywhere except inside a
        // string literal or a display print piece.  Display '#' characters are
        // quoted, so a plain scan is sufficient here.
        if (c == '#') {
            while (index < size && source[index] != '\n' &&
                   source[index] != '\r') {
                advance();
            }
            continue;
        }

        // `//` is not SLEIGH syntax, but accepting it costs nothing and helps
        // when the companion is pointed at hand-written sources.
        if (c == '/' && index + 1 < size && source[index + 1] == '/') {
            while (index < size && source[index] != '\n' &&
                   source[index] != '\r') {
                advance();
            }
            continue;
        }

        Location location = currentLocation();

        // Ghidra's preprocessor emits position records delimited by 0x08.
        // They are informational; keep them as tokens but never let their
        // payload leak into the following text.
        if (c == '\x08') {
            size_t begin = index;
            advance();
            std::string inner;
            while (index < size) {
                char d = source[index];
                if (d == '\x08') {
                    advance();
                    break;
                }
                if (d == '\n' || d == '\r') {
                    break;
                }
                inner.push_back(d);
                advance();
            }
            emit(TokenKind::Preprocessor, inner,
                 source.substr(begin, index - begin), location);
            continue;
        }

        if (c == '"') {
            size_t begin = index;
            advance(); // opening quote
            std::string value;
            bool terminated = false;
            while (index < size) {
                char d = source[index];
                if (d == '"') {
                    advance();
                    terminated = true;
                    break;
                }
                if (d == '\n' || d == '\r') {
                    break;
                }
                if (d != '\\') {
                    value.push_back(d);
                    advance();
                    continue;
                }

                advance(); // backslash
                if (index >= size) {
                    break;
                }
                char escape = source[index];
                switch (escape) {
                case 'b':
                    value.push_back('\b');
                    advance();
                    continue;
                case 't':
                    value.push_back('\t');
                    advance();
                    continue;
                case 'n':
                    value.push_back('\n');
                    advance();
                    continue;
                case 'f':
                    value.push_back('\f');
                    advance();
                    continue;
                case 'r':
                    value.push_back('\r');
                    advance();
                    continue;
                case '"':
                    value.push_back('"');
                    advance();
                    continue;
                case '\'':
                    value.push_back('\'');
                    advance();
                    continue;
                case '\\':
                    value.push_back('\\');
                    advance();
                    continue;
                case 'u': {
                    advance();
                    unsigned long codePoint = 0;
                    int digits = 0;
                    while (digits < 4 && index < size &&
                           hexValue(source[index]) >= 0) {
                        codePoint = codePoint * 16 +
                                    static_cast<unsigned long>(
                                        hexValue(source[index]));
                        advance();
                        ++digits;
                    }
                    if (digits == 4) {
                        appendUtf8(value, codePoint);
                    } else {
                        value += "\\u";
                    }
                    continue;
                }
                default:
                    break;
                }

                if (escape >= '0' && escape <= '7') {
                    unsigned long codePoint = 0;
                    int digits = 0;
                    while (digits < 3 && index < size &&
                           source[index] >= '0' && source[index] <= '7') {
                        codePoint = codePoint * 8 +
                                    static_cast<unsigned long>(
                                        source[index] - '0');
                        advance();
                        ++digits;
                    }
                    value.push_back(static_cast<char>(codePoint & 0xFF));
                    continue;
                }

                // Unknown escape: keep the escaped character itself.
                value.push_back(escape);
                advance();
            }

            if (!terminated) {
                return fail(location, "unterminated string literal");
            }
            emit(TokenKind::String, value,
                 source.substr(begin, index - begin), location);
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
            size_t begin = index;

            if (c == '0' && index + 1 < size &&
                (source[index + 1] == 'x' || source[index + 1] == 'X')) {
                size_t probe = index + 2;
                while (probe < size && hexValue(source[probe]) >= 0) {
                    ++probe;
                }
                if (probe > index + 2) {
                    while (index < probe) {
                        advance();
                    }
                    std::string spelling = source.substr(begin, index - begin);
                    emit(TokenKind::Integer, spelling, spelling, location);
                    continue;
                }
            }

            if (c == '0' && index + 1 < size &&
                (source[index + 1] == 'b' || source[index + 1] == 'B')) {
                size_t probe = index + 2;
                while (probe < size &&
                       (source[probe] == '0' || source[probe] == '1')) {
                    ++probe;
                }
                if (probe > index + 2) {
                    while (index < probe) {
                        advance();
                    }
                    std::string spelling = source.substr(begin, index - begin);
                    emit(TokenKind::Integer, spelling, spelling, location);
                    continue;
                }
            }

            size_t probe = index;
            while (probe < size &&
                   std::isdigit(static_cast<unsigned char>(source[probe])) != 0) {
                ++probe;
            }
            while (index < probe) {
                advance();
            }
            std::string spelling = source.substr(begin, index - begin);
            emit(TokenKind::Integer, spelling, spelling, location);
            continue;
        }

        // Identifiers and operators overlap (`_`, `...`, `f==`, `s>>`).  Use
        // the longest match, and prefer the operator when the lengths tie so
        // that a lone `_` becomes the wildcard token.
        size_t operatorLength = matchOperator(source, index);
        size_t identifierLength = matchIdentifier(source, index);

        if (operatorLength == 0 && identifierLength == 0) {
            std::string printable;
            printable.push_back(c);
            return fail(location, "unexpected character '" + printable + "'");
        }

        if (operatorLength >= identifierLength) {
            size_t begin = index;
            while (index < begin + operatorLength) {
                advance();
            }
            std::string spelling = source.substr(begin, operatorLength);
            emit(TokenKind::Operator, spelling, spelling, location);
            continue;
        }

        size_t begin = index;
        while (index < begin + identifierLength) {
            advance();
        }
        std::string spelling = source.substr(begin, identifierLength);
        if (isKeyword(spelling)) {
            emit(TokenKind::Keyword, spelling, spelling, location);
        } else {
            emit(TokenKind::Identifier, spelling, spelling, location);
        }
    }

    Token end;
    end.kind = TokenKind::End;
    end.location = currentLocation();
    out.push_back(std::move(end));
    return true;
}

} // namespace sleigh
