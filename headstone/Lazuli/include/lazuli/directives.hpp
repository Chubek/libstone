#ifndef LAZULI_DIRECTIVES_HPP
#define LAZULI_DIRECTIVES_HPP
#include "ast.hpp"
#include <functional>
#include <map>
#include <optional>

namespace lazuli {
struct Directive {
    std::string name, target;
    std::optional<std::string> value;
    std::vector<std::string> params;
    Span span;
};

class Registry;
struct DirectiveContext {
    Registry& registry;
    std::string_view source_name;
};
using DirectiveHandler = std::function<void(const Directive&, DirectiveContext&)>;

namespace directive_detail {
inline bool name_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
inline bool name_continue(char c) {
    return name_start(c) || (c >= '0' && c <= '9') || c == '-';
}
}

class DirectiveRegistry {
    std::map<std::string, DirectiveHandler, std::less<>> handlers_;
public:
    void add(std::string name, DirectiveHandler handler) {
        if (name.empty() || !directive_detail::name_start(name.front()) || !handler)
            throw std::invalid_argument("invalid directive handler");
        for (char c : name) {
            if (!directive_detail::name_continue(c)) throw std::invalid_argument("invalid directive name");
        }
        if (!handlers_.emplace(std::move(name), std::move(handler)).second)
            throw std::invalid_argument("invalid or duplicate directive handler");
    }

    const DirectiveHandler* find(std::string_view name) const {
        auto found = handlers_.find(name);
        return found == handlers_.end() ? nullptr : &found->second;
    }
};

namespace frontend_detail {
class DirectiveParser {
    std::string_view comment_;
    std::size_t offset_, pos_ = 1;

    char peek() const { return pos_ < comment_.size() ? comment_[pos_] : '\0'; }
    void space() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\r') ++pos_;
    }
    bool take(char c) {
        space();
        if (peek() != c) return false;
        ++pos_;
        return true;
    }
    [[noreturn]] void fail(const char* message) const {
        throw ParseError({offset_ + pos_, offset_ + pos_ + (pos_ < comment_.size())}, message);
    }
    void expect(char c, const char* message) {
        if (!take(c)) fail(message);
    }
    std::string name() {
        space();
        if (!directive_detail::name_start(peek())) fail("expected a directive name");
        auto start = pos_++;
        while (directive_detail::name_continue(peek())) ++pos_;
        return std::string(comment_.substr(start, pos_ - start));
    }
    bool quoted() const { return peek() == '"' || peek() == '\''; }
    std::string value() {
        if (!quoted()) fail("expected a quoted directive value");
        char quote = comment_[pos_++];
        std::string result;
        while (pos_ < comment_.size()) {
            char c = comment_[pos_++];
            if (c == quote) return result;
            if (c == '\\') {
                switch (peek()) {
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case '\\': case '"': case '\'': c = peek(); break;
                default: fail("invalid directive value escape");
                }
                ++pos_;
            }
            result += c;
        }
        fail("unterminated directive value");
    }
    void params(Directive& directive) {
        if (take(')')) return;
        for (;;) {
            directive.params.push_back(name());
            if (!take(',')) break;
            space();
            if (quoted()) {
                directive.value = value();
                break;
            }
        }
        expect(')', "expected ')' after directive parameters");
    }

public:
    DirectiveParser(std::string_view comment, std::size_t offset) : comment_(comment), offset_(offset) {}

    std::optional<Directive> parse() {
        if (!comment_.starts_with('#')) return std::nullopt;
        space();
        if (!comment_.substr(pos_).starts_with("{!")) return std::nullopt;
        auto start = pos_;
        pos_ += 2;
        Directive directive;
        directive.name = name();
        if (take('#')) directive.target = name();
        if (take(':')) {
            if (take('(')) params(directive);
            else directive.value = value();
        }
        expect('}', "expected '}' after source directive");
        directive.span = {offset_ + start, offset_ + pos_};
        space();
        if (pos_ != comment_.size()) fail("unexpected text after source directive");
        return directive;
    }
};
}
}
#endif
