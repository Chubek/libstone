#include "regexppc.h"
#include <cctype>
#include <stdexcept>

namespace regexppc {
spec::spec() : definitions(chomsky3_regex_extensions_new(), chomsky3_regex_extensions_free) {
    if (!definitions) throw std::bad_alloc();
}

std::string trim(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
void skip_space(const std::string& s, std::size_t& p) {
    for (;;) {
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
        if (s.compare(p, 2, "//") == 0) {
            auto end = s.find('\n', p); p = end == std::string::npos ? s.size() : end;
        } else if (s.compare(p, 2, "/*") == 0) {
            auto end = s.find("*/", p + 2);
            if (end == std::string::npos) throw std::runtime_error("unterminated comment");
            p = end + 2;
        } else return;
    }
}
std::string action(const std::string& s, std::size_t& p) {
    skip_space(s, p);
    if (p >= s.size() || s[p] != '{') throw std::runtime_error("expected braced action");
    std::size_t start = ++p;
    int depth = 1;
    while (p < s.size()) {
        if (s[p] == '"' || s[p] == '\'') {
            char quote = s[p++]; bool closed = false;
            while (p < s.size()) {
                char c = s[p++];
                if (c == '\\' && p < s.size()) ++p;
                else if (c == quote) { closed = true; break; }
            }
            if (!closed) throw std::runtime_error("unterminated action string");
        } else if (s.compare(p, 2, "//") == 0 || s.compare(p, 2, "/*") == 0) {
            skip_space(s, p);
        } else {
            char c = s[p++];
            if (c == '{') ++depth;
            if (c == '}' && --depth == 0) return s.substr(start, p - start - 1);
        }
    }
    throw std::runtime_error("unterminated action");
}
static bool identifier_start(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static std::string to_ere(const std::string& s, bool re2c) {
    if (s.find('\0') != std::string::npos) throw std::runtime_error("NUL in regex; use \\x00");
    if (re2c && trim(s) == "*") return "[\\x00-\\xff]";
    std::string out;
    for (std::size_t p = 0; p < s.size();) {
        char c = s[p];
        if (c == '[') {
            auto start = p++;
            if (p < s.size() && s[p] == '^') ++p;
            if (p < s.size() && s[p] == ']') ++p;
            while (p < s.size() && s[p] != ']') {
                if (s[p++] == '\\' && p < s.size()) ++p;
            }
            if (p == s.size()) throw std::runtime_error("unterminated character class");
            out += s.substr(start, ++p - start);
        } else if (c == '"' || (re2c && c == '\'')) {
            char quote = s[p++]; bool closed = false;
            out += '(';
            while (p < s.size()) {
                char ch = s[p++];
                if (ch == quote) { closed = true; break; }
                if (ch == '\\') {
                    if (p == s.size()) throw std::runtime_error("incomplete escape");
                    out += ch; out += s[p++];
                } else {
                    if (std::string(".[](){}*+?|^$\\").find(ch) != std::string::npos) out += '\\';
                    out += ch;
                }
            }
            if (!closed) throw std::runtime_error("unterminated regex string");
            out += ')';
        } else if (c == '\\') {
            out += s[p++];
            if (p == s.size()) throw std::runtime_error("incomplete escape");
            char escaped = s[p++];
            out += escaped;
            if (escaped == 'x') {
                for (int digits = 0; digits < 2 && p < s.size() &&
                     std::isxdigit(static_cast<unsigned char>(s[p])); ++digits)
                    out += s[p++];
            }
        } else if (re2c && identifier_start(c)) {
            auto start = p++;
            while (p < s.size() && (identifier_start(s[p]) || (s[p] >= '0' && s[p] <= '9'))) ++p;
            out += '{' + s.substr(start, p - start) + '}';
        } else {
            ++p;
            if (!re2c || !std::isspace(static_cast<unsigned char>(c))) out += c;
        }
    }
    return out;
}

void define_regex(spec& cfg, const std::string& name, const std::string& fragment, bool re2c) {
    if (name.find('\0') != std::string::npos) throw std::runtime_error("NUL in regex definition name");
    auto ere = to_ere(fragment, re2c);
    auto error = chomsky3_regex_extensions_define(cfg.definitions.get(), name.c_str(), ere.c_str());
    if (error != CHOMSKY3_OK)
        throw std::runtime_error("regex definition " + name + ": " + chomsky3_error_string(error));
}

std::string normalize(const std::string& s, const spec& cfg, bool re2c) {
    auto ere = to_ere(s, re2c);
    chomsky3_error_t error;
    std::unique_ptr<char, decltype(&chomsky3_regex_extensions_free_pattern)> expanded(
        chomsky3_regex_extensions_expand(cfg.definitions.get(), ere.c_str(), &error),
        chomsky3_regex_extensions_free_pattern);
    if (!expanded)
        throw std::runtime_error(std::string(chomsky3_error_string(error)) + " in rule: " + s);
    return expanded.get();
}
}
