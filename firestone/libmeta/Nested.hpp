#pragma once

#include "Common.hpp"
#include "HideSet.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace firestone::meta::detail {

struct SyntaxOrigin {
    struct Tree {};

    std::shared_ptr<const Tree> tree;
    std::size_t begin;
    std::size_t end;
    SyntaxKind kind;
    std::string text;
    std::size_t scope;
    HideSet hidden;
};

// Tree-local preorder intervals identify strict descendants of a call. Every
// replacement gets a new tree identity, even when it forwards an argument.
// Thus provenance survives ordinary Syntax copies but cannot be inferred from
// structural equality or from cached syntax belonging to an earlier tree.
class Nested {
public:
    static void original(Syntax& syntax) {
        Nested().annotate(syntax, nullptr, {});
    }

    static void replacement(Syntax& syntax, const Syntax& invocation) {
        const auto& source = *invocation.expansion_origin;
        Nested().annotate(syntax, &source, source.hidden.with(invocation.text));
    }

    static const HideSet& hidden(const Syntax& syntax) {
        return syntax.expansion_origin->hidden;
    }

    static void clear(Syntax& syntax) {
        syntax.expansion_origin.reset();
        for (auto& child : syntax.children) clear(child);
    }

private:
    void annotate(Syntax& syntax, const SyntaxOrigin* source, const HideSet& generated) {
        const auto begin = next_++;
        const auto& origin = syntax.expansion_origin;
        const bool forwarded = source && origin && origin->tree == source->tree
            && source->begin < origin->begin && origin->begin < source->end
            && syntax.kind == origin->kind && syntax.text == origin->text
            && syntax.scope == origin->scope;
        const HideSet hidden = forwarded ? origin->hidden : generated;
        for (auto& child : syntax.children) annotate(child, source, generated);
        syntax.expansion_origin = std::make_shared<SyntaxOrigin>(SyntaxOrigin{
            tree_, begin, next_, syntax.kind, syntax.text, syntax.scope, hidden
        });
    }

    std::shared_ptr<const SyntaxOrigin::Tree> tree_ = std::make_shared<SyntaxOrigin::Tree>();
    std::size_t next_ = 0;
};

} // namespace firestone::meta::detail
