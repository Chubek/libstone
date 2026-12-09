#ifndef TILLY_META_SYNTAX_HPP
#define TILLY_META_SYNTAX_HPP

#include <cstddef>
#include <string_view>

namespace tilly_meta {
/* Same delimiter rules as the Tilly.g token. Only quotes and backticks
 * protect braces. Outside them a backslash protects the next byte. */
inline std::size_t directive_end(std::string_view source, std::size_t start) {
    char quote = 0;
    for (std::size_t i = start + 2; i < source.size(); ++i) {
        char c = source[i];
        if (c == '\\') ++i;
        else if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"' || c == '`') quote = c;
        else if (c == '}') return i + 1;
    }
    return std::string_view::npos;
}
}
#endif
