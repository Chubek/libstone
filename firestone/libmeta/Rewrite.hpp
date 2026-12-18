#pragma once

#include "PatternMacros.hpp"
#include "../librewrite/Rewrite.hpp"

namespace firestone::meta {

struct SyntaxRewriteRule {
    std::string name;
    SyntaxPattern lhs;
    SyntaxPattern rhs;
    std::function<bool(const PatternCaptures&)> guard = {};
};

struct SyntaxRewriteResult {
    Syntax syntax;
    rewrite::RewriteStop stop = rewrite::RewriteStop::NormalForm;
    std::size_t iterations = 0;
    std::size_t applications = 0;
    std::vector<std::string> applied_rules;
};

class SyntaxRewriter {
public:
    // The replacement can use literals, constructors, and captures bound by lhs.
    void add_rule(SyntaxRewriteRule rule) {
        std::set<std::string> bound;
        std::set<std::string> used;
        rule.lhs.capture_names(bound);
        rule.rhs.capture_names(used);
        for (const auto& name : used)
            if (!bound.count(name)) throw std::invalid_argument("unbound syntax capture: " + name);
        rules_.push_back(std::move(rule));
    }

    // This is a structural rewrite: quotation nodes and their operands are
    // visited as syntax data, with no evaluation or expansion of quotations.
    // Work on Syntax directly so copies retain expansion provenance.
    SyntaxRewriteResult run(Syntax syntax, std::size_t iteration_limit = 100,
                            std::size_t application_limit = 10000,
                            rewrite::RewriteOrder order = rewrite::RewriteOrder::BottomUp) const {
        validate_syntax(syntax);
        if (order != rewrite::RewriteOrder::BottomUp && order != rewrite::RewriteOrder::TopDown)
            throw std::invalid_argument("invalid syntax rewrite order");
        SyntaxRewriteResult result;
        result.syntax = std::move(syntax);

        const auto apply = [&](Syntax& node) {
            for (const auto& rule : rules_) {
                auto captures = rule.lhs.match_valid(node);
                if (!captures || (rule.guard && !rule.guard(*captures))) continue;
                auto replacement = rule.rhs.substitute(*captures);
                if (replacement == node) continue;
                if (result.applications == application_limit) {
                    result.stop = rewrite::RewriteStop::ApplicationLimit;
                    return false;
                }
                node = std::move(replacement);
                result.applied_rules.push_back(rule.name);
                ++result.applications;
                return true;
            }
            return false;
        };

        const auto visit = [&](const auto& self, Syntax& node) -> bool {
            bool changed = order == rewrite::RewriteOrder::TopDown && apply(node);
            if (result.stop == rewrite::RewriteStop::ApplicationLimit) return changed;
            for (auto& child : node.children) {
                changed = self(self, child) || changed;
                if (result.stop == rewrite::RewriteStop::ApplicationLimit) return changed;
            }
            if (order == rewrite::RewriteOrder::BottomUp) changed = apply(node) || changed;
            return changed;
        };

        while (result.iterations < iteration_limit) {
            const bool changed = visit(visit, result.syntax);
            ++result.iterations;
            if (result.stop == rewrite::RewriteStop::ApplicationLimit || !changed) return result;
        }
        result.stop = rewrite::RewriteStop::IterationLimit;
        return result;
    }

private:
    std::vector<SyntaxRewriteRule> rules_;
};

} // namespace firestone::meta
