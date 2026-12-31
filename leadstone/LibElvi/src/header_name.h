#ifndef DOMHTTP_HEADER_NAME_H
#define DOMHTTP_HEADER_NAME_H

#include <cstddef>
#include <string_view>

namespace domhttp::detail {

inline char fold_header_char(char character) {
    if (character >= 'A' && character <= 'Z') {
        return static_cast<char>(character - 'A' + 'a');
    }
    return character;
}

inline bool header_name_equal(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (fold_header_char(lhs[i]) != fold_header_char(rhs[i])) return false;
    }
    return true;
}

} // namespace domhttp::detail

#endif
