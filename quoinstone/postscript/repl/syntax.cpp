#include "syntax.hpp"

namespace quoinstone::postscript::repl {
namespace {

bool whitespace(char c) {
    return c == '\0' || c == '\t' || c == '\n' || c == '\f' || c == '\r' || c == ' ';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

bool number(std::string_view word) {
    if (word.empty()) return false;
    std::size_t i = word.front() == '-' || word.front() == '+' ? 1 : 0;
    const auto first = i;
    while (i < word.size() && digit(word[i])) ++i;
    if (i > first && i < word.size() && word[i] == '#') {
        const auto radix = ++i;
        while (i < word.size() && (digit(word[i]) ||
               (word[i] >= 'a' && word[i] <= 'z') || (word[i] >= 'A' && word[i] <= 'Z'))) ++i;
        return i > radix && i == word.size();
    }
    auto digits = i - first;
    if (i < word.size() && word[i] == '.') {
        const auto fractional = ++i;
        while (i < word.size() && digit(word[i])) ++i;
        digits += i - fractional;
    }
    if (digits == 0) return false;
    if (i < word.size() && (word[i] == 'e' || word[i] == 'E')) {
        ++i;
        if (i < word.size() && (word[i] == '+' || word[i] == '-')) ++i;
        const auto exponent = i;
        while (i < word.size() && digit(word[i])) ++i;
        if (i == exponent) return false;
    }
    return i == word.size();
}

} // namespace

std::string_view trim(std::string_view source) {
    while (!source.empty() && whitespace(source.front())) source.remove_prefix(1);
    while (!source.empty() && whitespace(source.back())) source.remove_suffix(1);
    return source;
}

bool is_directive(std::string_view source) { return trim(source).starts_with("{!"); }

Analysis analyze(std::string_view source) {
    Analysis result;
    if (is_directive(source)) {
        result.spans.push_back({0, source.size(), Syntax::directive});
        return result;
    }

    struct Open { char type; std::size_t offset; };
    std::vector<Open> stack;
    bool unfinished = false, mismatch = false;
    for (std::size_t i = 0; i < source.size();) {
        const auto begin = i;
        const auto c = source[i++];
        const auto next = i < source.size() ? source[i] : '\0';
        Syntax kind = Syntax::plain;
        if (whitespace(c)) continue;
        if (c == '%') {
            kind = Syntax::comment;
            while (i < source.size() && source[i] != '\n' && source[i] != '\r') ++i;
        } else if (c == '(') {
            kind = Syntax::string;
            std::vector<std::size_t> parens{begin};
            while (i < source.size() && !parens.empty()) {
                const auto at = i++;
                if (source[at] == '\\') {
                    if (i < source.size()) ++i;
                } else if (source[at] == '(') {
                    parens.push_back(at);
                } else if (source[at] == ')') {
                    result.pairs.push_back({parens.back(), at, 1});
                    parens.pop_back();
                }
            }
            unfinished = !parens.empty();
        } else if (c == '<' && next != '<') {
            kind = Syntax::string;
            const std::string_view end = next == '~' ? "~>" : ">";
            const auto close = source.find(end, begin + end.size());
            unfinished = close == std::string_view::npos;
            if (unfinished) i = source.size();
            else {
                result.pairs.push_back({begin, close, end.size()});
                i = close + end.size();
            }
        } else if (c == '{' || c == '[' || c == '<') {
            kind = Syntax::bracket;
            if (c == '<') ++i;
            stack.push_back({c, begin});
        } else if (c == '}' || c == ']' || c == '>' || c == ')') {
            kind = Syntax::bracket;
            if (c == '>' && next == '>') ++i;
            const char expected = c == '}' ? '{' : c == ']' ? '[' : i - begin == 2 ? '<' : '\0';
            if (stack.empty() || stack.back().type != expected) mismatch = true;
            else {
                result.pairs.push_back({stack.back().offset, begin, i - begin});
                stack.pop_back();
            }
        } else {
            if (c == '/' && next == '/') ++i;
            while (i < source.size() && !whitespace(source[i]) &&
                   std::string_view{"()<>[]{}/%"}.find(source[i]) == std::string_view::npos) ++i;
            const auto word = source.substr(begin, i - begin);
            kind = c == '/' ? Syntax::literal : number(word) ? Syntax::number : Syntax::word;
        }
        result.spans.push_back({begin, i, kind});
    }
    result.incomplete = !mismatch && (unfinished || !stack.empty());
    return result;
}

} // namespace quoinstone::postscript::repl
