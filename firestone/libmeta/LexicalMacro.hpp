#pragma once

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace firestone::meta {

// Replace exact, contiguous token matches from left to right. Matches do not
// overlap, and replacement tokens are never searched in the same pass.
class LexicalMacro {
public:
    using Tokens = std::vector<std::string>;

    // An empty replacement deletes each match; an empty pattern is invalid.
    LexicalMacro(Tokens pattern, Tokens replacement)
        : pattern_(std::move(pattern)), replacement_(std::move(replacement)) {
        if (pattern_.empty()) {
            throw std::invalid_argument("LexicalMacro requires a nonempty pattern");
        }
    }

    [[nodiscard]] Tokens operator()(const Tokens& tokens) const {
        // A moved-from macro may have no pattern left to apply.
        if (pattern_.empty()) {
            return tokens;
        }
        Tokens result;
        auto next = tokens.cbegin();
        const auto end = tokens.cend();
        const auto pattern_length = std::distance(pattern_.cbegin(), pattern_.cend());
        while (next != end) {
            const auto match = std::search(next, end, pattern_.cbegin(), pattern_.cend());
            result.insert(result.end(), next, match);
            if (match == end) {
                break;
            }
            result.insert(result.end(), replacement_.cbegin(), replacement_.cend());
            next = std::next(match, pattern_length);
        }
        return result;
    }

private:
    Tokens pattern_;
    Tokens replacement_;
};

} // namespace firestone::meta
