#ifndef QUOTEX_SOURCE_COMMANDS_H
#define QUOTEX_SOURCE_COMMANDS_H

#include <cctype>
#include <string_view>

namespace quotex::source {

inline void skip_comment(std::string_view text, std::size_t& pos) {
    const auto end = text.find('\n', pos);
    pos = end == text.npos ? text.size() : end + 1;
}

inline void skip_space(std::string_view text, std::size_t& pos) {
    while (pos < text.size()) {
        if (text[pos] == '%') skip_comment(text, pos);
        else if (std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
        else break;
    }
}

inline bool next_control_word(std::string_view text, std::size_t& pos,
                              std::string_view& word) {
    while (pos < text.size()) {
        const char ch = text[pos++];
        if (ch == '%') skip_comment(text, pos);
        if (ch != '\\' || pos == text.size()) continue;
        const auto start = pos;
        while (pos < text.size() &&
               std::isalpha(static_cast<unsigned char>(text[pos]))) ++pos;
        if (pos != start) {
            word = text.substr(start, pos - start);
            return true;
        }
        ++pos; // A control symbol, such as \% or \\.
    }
    return false;
}

inline bool group(std::string_view text, std::size_t& pos, char open, char close,
                  std::string_view& body) {
    if (pos == text.size() || text[pos] != open) return false;
    const auto start = pos + 1;
    std::size_t depth = 1;
    for (auto scan = start; scan < text.size(); ++scan) {
        if (text[scan] == open) ++depth;
        if (text[scan] == close && --depth == 0) {
            body = text.substr(start, scan - start);
            pos = scan + 1;
            return true;
        }
    }
    return false;
}

} // namespace quotex::source

#endif
