#pragma once

#include "token_machine.hpp"

namespace quoinstone::document {

// Both the preprocessor and expression parser must skip the same literal bytes.
inline std::size_t string_literal_end(std::string_view source, std::size_t open) {
    for (std::size_t at = open + 1; at < source.size(); ++at) {
        if (source[at] == ')') return at + 1;
        if (source[at] == '\\' && at + 1 < source.size() &&
            (source[at + 1] == ')' || source[at + 1] == '(' || source[at + 1] == '\\')) ++at;
    }
    throw SourceError(open, "unterminated string literal");
}

inline std::size_t expression_group_end(std::string_view source, std::size_t open, bool literals = true) {
    std::size_t depth = 1;
    for (auto at = open + 1; at < source.size();) {
        const char c = source[at++];
        if (c == '\\' && at < source.size()) {
            if (literals && source.substr(at).starts_with("qtext")) {
                const auto group = source.find_first_not_of(" \t\r\n", at + 5);
                if (group != source.npos && source[group] == '{') {
                    at = expression_group_end(source, group, false);
                    continue;
                }
            }
            ++at;
        } else if (c == '(' && literals) {
            at = string_literal_end(source, at - 1);
        } else if (c == '{') {
            if (++depth > 128) throw SourceError(at, "expression group nesting limit");
        } else if (c == '}' && --depth == 0) {
            return at;
        }
    }
    throw SourceError(open, "unterminated expression group");
}

}
