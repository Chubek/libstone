#pragma once

#include "internal.hpp"
#define EQUINOXNG_DISABLE_DSLUTILS
#include "third_party/equinox-ng/EquinoxNG.hpp"
#undef EQUINOXNG_DISABLE_DSLUTILS

namespace shiba_eqsat {
namespace eq = equinoxng;

constexpr size_t depthLimit = 128;
constexpr size_t graphLimit = 4096;
constexpr size_t termLimit = 4096;
constexpr size_t ruleLimit = 128;
constexpr size_t iterationLimit = 24;
constexpr size_t workLimit = 1000000;

struct Term {
    string kind, text, variable;
    vector<Term> children;
};
struct Rule { Term left, right; };
using Rules = vector<Rule>;

inline Term copyTerm(const sh_eqsat_term& term, std::set<string>& variables,
                     bool left, size_t depth, size_t& remaining) {
    require(depth < depthLimit && remaining, "Eqsat rule exceeds term limit");
    --remaining;
    if (term.variable) {
        require(*term.variable && !term.kind && !term.text && !term.child_count,
                "invalid Eqsat variable");
        if (left) variables.emplace(term.variable);
        else require(variables.contains(term.variable), "unbound Eqsat variable");
        return {{}, {}, term.variable, {}};
    }
    require(term.kind && *term.kind && (term.children || !term.child_count),
            "invalid Eqsat AST pattern");
    require(term.child_count <= remaining, "Eqsat rule exceeds term limit");
    Term result{term.kind, term.text ? term.text : "", {}, {}};
    for (size_t i = 0; i < term.child_count; ++i)
        result.children.push_back(copyTerm(term.children[i], variables, left, depth + 1, remaining));
    return result;
}

inline Rules copyRules(const sh_eqsat_rule* rules, size_t count) {
    require((rules || !count) && count <= ruleLimit, "invalid Eqsat rules or rule limit exceeded");
    Rules result;
    size_t remaining = termLimit;
    for (size_t i = 0; i < count; ++i) {
        std::set<string> variables;
        auto left = copyTerm(rules[i].left, variables, true, 0, remaining);
        require(left.variable.empty(), "Eqsat left side must have an AST node at its root");
        auto right = copyTerm(rules[i].right, variables, false, 0, remaining);
        result.push_back({std::move(left), std::move(right)});
    }
    return result;
}

class Rewrite {
    using Head = std::pair<string_view, string_view>;
    using SymbolTable = std::map<Head, string>;
    struct Input { eq::EClassId id; size_t cost; };
    sh_context& context;
    Tree& ast;
    const size_t nodeLimit;
    size_t inputRemaining;
    eq::EGraph graph;
    SymbolTable symbols;
    std::map<string, Head, std::less<>> heads;

    // Keep extracted terms compact even for large source-backed node text.
    const string& symbol(Head head) {
        auto [it, inserted] = symbols.try_emplace(head);
        if (inserted) {
            it->second = std::to_string(symbols.size());
            heads.emplace(it->second, head);
        }
        return it->second;
    }
    eq::Term pattern(const Term& term) {
        if (!term.variable.empty()) return eq::Term::var(term.variable);
        vector<eq::Term> children;
        for (const auto& child : term.children) children.push_back(pattern(child));
        return eq::Term::op(symbol({term.kind, term.text}), std::move(children));
    }
    Input import(sh_id id, size_t depth) {
        require(depth < depthLimit, "Eqsat AST exceeds depth limit");
        require(inputRemaining, "Eqsat input exceeds node limit");
        --inputRemaining;
        const auto& node = ast.nodes.at(id);
        require(node.children.size() < termLimit, "Eqsat input exceeds expanded term limit");
        vector<eq::EClassId> children;
        size_t cost = 1 + node.children.size();
        for (auto child : node.children) {
            auto input = import(child, depth + 1);
            require(input.cost <= termLimit - cost, "Eqsat input exceeds expanded term limit");
            cost += input.cost;
            children.push_back(input.id);
        }
        return {graph.add_node({eq::Symbol(symbol({node.kind, node.text})), std::move(children)}), cost};
    }
    sh_id publish(const eq::Term& term, sh_id origin, bool originalSite, size_t depth,
                  vector<sh_id>& extensionCopies, size_t& remainingBytes) {
        require(depth < depthLimit, "Eqsat output exceeds depth limit");
        const auto& decoded = term.as_node();
        const auto& [kind, text] = heads.at(decoded.op.name);
        const auto& old = ast.nodes.at(origin);
        const bool sameHead = std::pair<string_view, string_view>{old.kind, old.text} == Head{kind, text};
        const bool aligned = sameHead && old.children.size() == decoded.children.size();
        Ids children;
        for (size_t i = 0; i < decoded.children.size(); ++i)
            children.push_back(publish(decoded.children[i], aligned ? old.children[i] : origin,
                                       originalSite && aligned, depth + 1, extensionCopies, remainingBytes));
        if (originalSite && aligned && children == old.children) return origin;
        require(kind.size() <= remainingBytes && text.size() <= remainingBytes - kind.size(),
                "Eqsat output exceeds AST text limit");
        remainingBytes -= kind.size() + text.size();
        auto id = ast.add({string(kind), string(text), old.begin, old.end, std::move(children)});
        // Preserve a tracked ATX site's checks when publishing its replacement.
        if (auto it = context.extensionNodes.find(origin); originalSite && it != context.extensionNodes.end()) {
            extensionCopies.push_back(id);
            context.extensionNodes.emplace(id, it->second);
        }
        return id;
    }
public:
    explicit Rewrite(sh_context& c)
        : context(c), ast(c.trees[SH_AST]), nodeLimit(std::min(ast.max_nodes, graphLimit)),
          inputRemaining(nodeLimit) {}

    void run(const Rules& rules) {
        if (rules.empty()) return;
        const auto original = ast.root;
        const auto input = import(original, 0);
        vector<eq::RewriteRule> compiled;
        for (const auto& rule : rules)
            compiled.emplace_back("", pattern(rule.left), pattern(rule.right));
        // Use the primitives so limits apply inside rule matching and insertion,
        // as well as during congruence rebuilding and cost extraction.
        size_t matchWork = workLimit;
        size_t operationWork = workLimit;
        graph.set_interrupt([&] {
            if (!operationWork) return true;
            --operationWork;
            return false;
        });
        for (size_t i = 0; i < iterationLimit; ++i) {
            const auto before = graph.num_enodes();
            size_t rewrites = 0;
            for (const auto& rule : compiled)
                rewrites += graph.apply_rule(rule, nodeLimit, &matchWork);
            if (rewrites == 0 && before == graph.num_enodes()) {
                if (!graph.stats().rewrites_applied) return;
                auto result = graph.extract(input.id, eq::AstSizeCost{}, input.cost - 1);
                if (result.cost >= input.cost) return;
                const auto originalSize = ast.nodes.size();
                vector<sh_id> extensionCopies;
                size_t remainingBytes = limit;
                try {
                    ast.root = publish(result.term, original, true, 0, extensionCopies, remainingBytes);
                    context.validate();
                } catch (...) {
                    ast.root = original;
                    ast.nodes.resize(originalSize);
                    for (auto id : extensionCopies) context.extensionNodes.erase(id);
                    throw;
                }
                context.invalidateSemantics();
                return;
            }
            graph.rebuild();
        }
        throw std::runtime_error("Eqsat iteration limit exceeded");
    }
};

inline int run(sh_context* context, void* rules) {
    return context->protect([&] {
        require(context->pipelineCallback && context->pipelineAllowsAstMutation(),
                "Eqsat stage requires a mutable AST");
        context->validate();
        Rewrite(*context).run(*static_cast<const Rules*>(rules));
    });
}
} // namespace shiba_eqsat
