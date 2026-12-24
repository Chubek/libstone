#pragma once
#include "FixIt.hpp"

namespace firestone::diag {
// Advice alone or several mutually exclusive concrete alternatives. They
// must not be concatenated and applied together by a consumer.
struct Suggestion {
    std::string explanation;
    std::vector<FixIt> alternatives;
    bool operator==(const Suggestion& other) const {
        return std::tie(explanation, alternatives) == std::tie(other.explanation, other.alternatives);
    }
};
inline Suggestion suggest(std::string explanation, std::vector<FixIt> alternatives = {}) {
    if (explanation.empty()) throw std::invalid_argument("suggestion requires explanation");
    return {std::move(explanation), std::move(alternatives)};
}
} // namespace firestone::diag
