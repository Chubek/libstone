#pragma once

#include "Common.hpp"

#include <map>
#include <set>

namespace firestone::meta {

using PatternCaptures = std::map<std::string, Syntax>;

struct PatternClause;

class SyntaxPattern {
public:
    static SyntaxPattern literal(Syntax syntax) {
        validate_syntax(syntax);
        return from_literal(std::move(syntax));
    }

    // Capture names are used verbatim as keys in PatternCaptures.
    static SyntaxPattern capture(std::string name) {
        if (name.empty()) throw std::invalid_argument("empty syntax capture name");
        SyntaxPattern pattern;
        pattern.capture_ = std::move(name);
        return pattern;
    }

    static SyntaxPattern form(std::string head, std::vector<SyntaxPattern> children = {},
                              std::size_t scope = 0) {
        SyntaxPattern pattern;
        pattern.node_ = Syntax::form(std::move(head), {}, scope);
        pattern.children_ = std::move(children);
        return pattern;
    }

    static SyntaxPattern quotation(SyntaxKind kind, SyntaxPattern operand) {
        if (kind != SyntaxKind::quote && kind != SyntaxKind::unquote && kind != SyntaxKind::splice)
            throw std::invalid_argument("expected a quotation syntax kind");
        SyntaxPattern pattern;
        pattern.node_.kind = kind;
        pattern.children_.push_back(std::move(operand));
        return pattern;
    }

    friend std::optional<PatternCaptures> match(const SyntaxPattern& pattern, const Syntax& syntax);

private:
    SyntaxPattern() = default;

    static SyntaxPattern from_literal(Syntax syntax) {
        SyntaxPattern pattern;
        auto children = std::move(syntax.children);
        syntax.children.clear();
        pattern.node_ = std::move(syntax);
        pattern.children_.reserve(children.size());
        for (auto& child : children)
            pattern.children_.push_back(from_literal(std::move(child)));
        return pattern;
    }

    bool match_into(const Syntax& syntax, std::map<std::string, const Syntax*>& captures) const {
        if (!capture_.empty()) {
            const auto [entry, inserted] = captures.try_emplace(capture_, &syntax);
            return inserted || *entry->second == syntax;
        }
        if (node_.kind != syntax.kind || node_.text != syntax.text || node_.scope != syntax.scope
            || children_.size() != syntax.children.size())
            return false;
        for (std::size_t i = 0; i < children_.size(); ++i)
            if (!children_[i].match_into(syntax.children[i], captures)) return false;
        return true;
    }

    std::optional<PatternCaptures> match_valid(const Syntax& syntax) const {
        std::map<std::string, const Syntax*> found;
        if (!match_into(syntax, found)) return std::nullopt;
        PatternCaptures captures;
        // Copy the original nodes so forwarding a capture retains its provenance.
        for (const auto& [name, node] : found) captures.emplace(name, *node);
        return captures;
    }

    void capture_names(std::set<std::string>& names) const {
        if (!capture_.empty()) names.insert(capture_);
        for (const auto& child : children_) child.capture_names(names);
    }

    Syntax substitute(const PatternCaptures& captures) const {
        if (!capture_.empty()) return captures.at(capture_);
        Syntax syntax = node_;
        syntax.children.reserve(children_.size());
        for (const auto& child : children_) syntax.children.push_back(child.substitute(captures));
        return syntax;
    }

    std::string capture_;
    Syntax node_;
    std::vector<SyntaxPattern> children_;

    friend Macro make_pattern_macro(std::vector<PatternClause> clauses);
    friend class SyntaxRewriter;
};

inline std::optional<PatternCaptures> match(const SyntaxPattern& pattern, const Syntax& syntax) {
    validate_syntax(syntax);
    return pattern.match_valid(syntax);
}

struct PatternClause {
    SyntaxPattern pattern;
    std::function<std::optional<Syntax>(const PatternCaptures&, ExpansionContext&)> expand;
    std::function<bool(const PatternCaptures&, const ExpansionContext&)> guard = {};
};

// A rejected guard or declined expansion lets the next clause try the invocation.
inline Macro make_pattern_macro(std::vector<PatternClause> clauses) {
    for (const auto& clause : clauses)
        if (!clause.expand) throw std::invalid_argument("syntax pattern clause has no expansion");

    return [clauses = std::move(clauses)](const Syntax& syntax, ExpansionContext& context)
               -> std::optional<Syntax> {
        validate_syntax(syntax);
        for (const auto& clause : clauses) {
            auto captures = clause.pattern.match_valid(syntax);
            if (!captures || (clause.guard && !clause.guard(*captures, context))) continue;
            auto result = clause.expand(*captures, context);
            if (result) {
                validate_syntax(*result);
                return result;
            }
        }
        return std::nullopt;
    };
}

} // namespace firestone::meta
