#pragma once
/// @file type_term.hpp
/// @implstring Owned type annotation syntax. A name holds its spelling and
/// has no children; an infix term has two children in source order. Every term
/// retains a source span. Name resolution belongs to consumers of the tree.
#include "lexer.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace ccamr {

struct TypeTerm {
    enum class Kind { name, union_, intersection, arrow };

    Kind kind = Kind::name;
    std::string name;
    std::vector<TypeTerm> children;
    Span span;
};

/// True for a spelling that the parser accepts as a single type name.
inline bool is_type_name(std::string_view spelling) noexcept {
    if (spelling.empty() || !lexer_detail::is_alpha(spelling.front())) return false;
    for (char c : spelling)
        if (!lexer_detail::is_alnum(c)) return false;
    return lexer_detail::keyword_kind(spelling) == TokenKind::name;
}

}  // namespace ccamr
