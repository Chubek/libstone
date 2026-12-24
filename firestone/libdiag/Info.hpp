#pragma once
#include "SourceSpan.hpp"
#include <optional>
#include <utility>

namespace firestone::diag {
// Informational evidence is never a source edit.
struct Info {
    std::string message;
    std::optional<SourceSpan> span;
    bool operator==(const Info& other) const {
        return std::tie(message, span) == std::tie(other.message, other.span);
    }
};
inline Info info(std::string message, std::optional<SourceSpan> span = {}) {
    return {std::move(message), std::move(span)};
}
struct Label {
    SourceSpan span;
    std::string message;
    bool operator==(const Label& other) const {
        return std::tie(span, message) == std::tie(other.span, other.message);
    }
};
} // namespace firestone::diag
