#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace firestone::meta {

using Stage = std::size_t;

enum class SyntaxKind { identifier, atom, form, quote, unquote, splice };

namespace detail {
struct SyntaxOrigin;
class Nested;
} // namespace detail

struct Syntax;
using SyntaxList = std::vector<Syntax>;

// Identifiers and form heads carry lexical identity. Atoms are opaque literals,
// which may be empty. Quotation nodes contain exactly one operand.
struct Syntax {
    SyntaxKind kind = SyntaxKind::atom;
    std::string text;
    SyntaxList children;
    std::size_t scope = 0;

    Syntax() = default;
    Syntax(SyntaxKind kind, std::string text, SyntaxList children, std::size_t scope = 0)
        : kind(kind), text(std::move(text)), children(std::move(children)), scope(scope) {}

    static Syntax identifier(std::string name, std::size_t scope = 0) {
        if (name.empty()) throw std::invalid_argument("empty syntax identifier");
        return {SyntaxKind::identifier, std::move(name), {}, scope};
    }

    static Syntax atom(std::string value) {
        return {SyntaxKind::atom, std::move(value), {}, 0};
    }

    static Syntax form(std::string head, SyntaxList children = {}, std::size_t scope = 0) {
        if (head.empty()) throw std::invalid_argument("empty syntax form head");
        return {SyntaxKind::form, std::move(head), std::move(children), scope};
    }

    friend bool operator==(const Syntax& lhs, const Syntax& rhs) {
        return lhs.kind == rhs.kind && lhs.text == rhs.text && lhs.scope == rhs.scope
            && lhs.children == rhs.children;
    }

    friend bool operator!=(const Syntax& lhs, const Syntax& rhs) {
        return !(lhs == rhs);
    }

private:
    friend class detail::Nested;

    // Copies made by a macro carry provenance, but it does not affect equality.
    // The expansion manager clears it from the final tree.
    std::shared_ptr<const detail::SyntaxOrigin> expansion_origin;
};

inline void validate_syntax(const Syntax& syntax) {
    std::vector<const Syntax*> pending{&syntax};
    while (!pending.empty()) {
        const auto* node = pending.back();
        pending.pop_back();
        switch (node->kind) {
        case SyntaxKind::identifier:
            if (node->text.empty() || !node->children.empty())
                throw std::invalid_argument("invalid syntax identifier");
            break;
        case SyntaxKind::atom:
            if (node->scope != 0 || !node->children.empty())
                throw std::invalid_argument("invalid syntax atom");
            break;
        case SyntaxKind::form:
            if (node->text.empty()) throw std::invalid_argument("empty syntax form head");
            break;
        case SyntaxKind::quote:
        case SyntaxKind::unquote:
        case SyntaxKind::splice:
            if (!node->text.empty() || node->scope != 0 || node->children.size() != 1)
                throw std::invalid_argument("invalid syntax quotation node");
            break;
        default:
            throw std::invalid_argument("unknown syntax kind");
        }
        for (const auto& child : node->children) pending.push_back(&child);
    }
}

struct ExpansionContext {
    Stage stage = 0;

    // Zero denotes an unmarked name. Use this allocator for new nonzero marks.
    std::size_t fresh_scope() {
        static std::atomic<std::size_t> last{0};
        auto current = last.load(std::memory_order_relaxed);
        do {
            if (current == std::numeric_limits<std::size_t>::max())
                throw std::overflow_error("syntax scope IDs exhausted");
        } while (!last.compare_exchange_weak(current, current + 1,
                                             std::memory_order_relaxed));
        return current + 1;
    }
};

// A declined invocation remains available for other processing.
using Macro = std::function<std::optional<Syntax>(const Syntax&, ExpansionContext&)>;

} // namespace firestone::meta
