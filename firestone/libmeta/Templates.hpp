#pragma once

#include "Common.hpp"

#include <unordered_map>

namespace firestone::meta {

struct TemplateBindings {
    std::unordered_map<std::string, Syntax> scalars;
    std::unordered_map<std::string, SyntaxList> sequences;
};

// An unquote around an unmarked identifier inserts a scalar binding. A splice
// around an unmarked identifier inserts a sequence into a form's child list.
// Quote nodes are opaque, including at the root. Bound syntax is copied
// verbatim, and literal identifiers and form heads keep their scopes.
class SyntaxTemplate {
public:
    explicit SyntaxTemplate(Syntax body) : body_(std::move(body)) {
        validate_syntax(body_);
        collect_holes(body_, false);
    }

    // Missing, ambiguous, or wrong-kind bindings throw std::invalid_argument.
    // Extra names are ignored.
    Syntax instantiate(const TemplateBindings& bindings) const {
        for (const auto& hole : holes_) {
            const auto scalar = bindings.scalars.find(hole.first);
            const auto sequence = bindings.sequences.find(hole.first);
            if (hole.second == SyntaxKind::unquote) {
                if (scalar == bindings.scalars.end() || sequence != bindings.sequences.end())
                    throw std::invalid_argument("expected scalar template binding: " + hole.first);
                validate_syntax(scalar->second);
            } else {
                if (sequence == bindings.sequences.end() || scalar != bindings.scalars.end())
                    throw std::invalid_argument("expected sequence template binding: " + hole.first);
                for (const auto& item : sequence->second) validate_syntax(item);
            }
        }
        return substitute(body_, bindings);
    }

private:
    friend class ParametricMacro;
    friend class VariadicMacro;

    Syntax body_;
    std::unordered_map<std::string, SyntaxKind> holes_;

    void collect_holes(const Syntax& node, bool in_form) {
        if (node.kind == SyntaxKind::form) {
            for (const auto& child : node.children) collect_holes(child, true);
        } else if (node.kind == SyntaxKind::unquote || node.kind == SyntaxKind::splice) {
            if (node.kind == SyntaxKind::splice && !in_form)
                throw std::invalid_argument("template splice must be a form child");
            const auto& operand = node.children.front();
            if (operand.kind != SyntaxKind::identifier || operand.scope != 0)
                throw std::invalid_argument("template hole needs an unmarked identifier");
            const auto hole = holes_.emplace(operand.text, node.kind).first;
            if (hole->second != node.kind)
                throw std::invalid_argument("template hole used as both scalar and sequence: " + operand.text);
        }
    }

    void validate_parameters(const std::vector<std::string>& parameters,
                             const std::string* rest = nullptr) const {
        std::unordered_map<std::string, SyntaxKind> declared;
        for (const auto& name : parameters) {
            if (name.empty() || !declared.emplace(name, SyntaxKind::unquote).second)
                throw std::invalid_argument("empty or duplicate scalar macro parameter: " + name);
        }
        if (rest && (rest->empty() || !declared.emplace(*rest, SyntaxKind::splice).second))
            throw std::invalid_argument("empty or duplicate variadic macro parameter: " + *rest);
        for (const auto& hole : holes_) {
            const auto parameter = declared.find(hole.first);
            if (parameter == declared.end() || parameter->second != hole.second)
                throw std::invalid_argument("template hole has no matching macro parameter: " + hole.first);
        }
    }

    static Syntax substitute(const Syntax& node, const TemplateBindings& bindings) {
        if (node.kind == SyntaxKind::unquote)
            return bindings.scalars.at(node.children.front().text);
        if (node.kind != SyntaxKind::form) return node;

        SyntaxList children;
        for (const auto& child : node.children) {
            if (child.kind == SyntaxKind::splice) {
                const auto& sequence = bindings.sequences.at(child.children.front().text);
                children.insert(children.end(), sequence.begin(), sequence.end());
            } else {
                children.push_back(substitute(child, bindings));
            }
        }
        // Preserve the form's origin when the template itself was built from
        // an invocation subtree. Its children may still be substituted.
        Syntax result = node;
        result.children = std::move(children);
        return result;
    }
};

} // namespace firestone::meta
