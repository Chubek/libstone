#pragma once

#include "EBNF.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace firestone::lr {

// The same value type consumed by liblr's CFG parsers and produced by readEBNF.
using ContextFreeGrammar = Grammar;

enum class GrammarNodeKind { grammar, rule, production, terminal, reference };

struct GrammarNode {
    GrammarNodeKind kind;
    Symbol symbol; // Start symbol, rule LHS, or RHS symbol, depending on kind.
    std::optional<std::size_t> production; // Present only on production nodes.
};

namespace detail {

template<class Tree, class Visitor>
void visitTreePreorder(const Tree& root, Visitor& visitor) {
    std::vector<const Tree*> pending{&root};
    while (!pending.empty()) {
        const auto* current = pending.back();
        pending.pop_back();
        std::invoke(visitor, *current);
        for (auto child = current->children.rbegin(); child != current->children.rend(); ++child)
            pending.push_back(&*child);
    }
}

} // namespace detail

// A snapshot of the grammar's structure. Symbol and production IDs refer to
// the source grammar. RHS references are leaves, even for recursive rules.
struct GrammarTree {
    GrammarNode node;
    std::vector<GrammarTree> children;

    // Preorder, with one visit for every occurrence.
    template<class Visitor>
    void visit(Visitor&& visitor) const {
        detail::visitTreePreorder(*this, visitor);
    }
};

namespace detail {

// Assemble a grammar snapshot bottom-up, preserving production and RHS order.
template<class NodeId, class BuildNode>
NodeId buildGrammarSyntax(const Grammar& grammar, BuildNode build) {
    grammar.validate();
    std::vector<std::vector<std::size_t>> rules(grammar.symbols().size());
    for (std::size_t id = 0; id < grammar.productions().size(); ++id)
        rules[grammar.productions()[id].lhs].push_back(id);

    std::vector<NodeId> definitions;
    for (Symbol rule = 0; rule < rules.size(); ++rule) {
        if (rules[rule].empty()) continue;
        std::vector<NodeId> alternatives;
        alternatives.reserve(rules[rule].size());
        for (const auto id : rules[rule]) {
            const auto& rhs = grammar.productions()[id].rhs;
            std::vector<NodeId> children;
            children.reserve(rhs.size());
            for (const auto symbol : rhs) {
                const auto kind = grammar.symbols()[symbol].terminal
                    ? GrammarNodeKind::terminal : GrammarNodeKind::reference;
                children.push_back(build({kind, symbol, std::nullopt}, {}));
            }
            alternatives.push_back(build({GrammarNodeKind::production, rule, id}, std::move(children)));
        }
        definitions.push_back(build({GrammarNodeKind::rule, rule, std::nullopt}, std::move(alternatives)));
    }
    return build({GrammarNodeKind::grammar, grammar.start(), std::nullopt}, std::move(definitions));
}

} // namespace detail

inline GrammarTree grammarTree(const ContextFreeGrammar& grammar) {
    return detail::buildGrammarSyntax<GrammarTree>(grammar,
        [](GrammarNode node, std::vector<GrammarTree> children) {
            return GrammarTree{node, std::move(children)};
        });
}

// Same structure as GrammarTree, but with shared RHS symbol leaves. Children
// are ordered IDs and can repeat. Production nodes are never merged, so
// duplicate alternatives retain distinct IDs.
class GrammarDAG {
public:
    using NodeId = std::size_t;
    struct Node {
        GrammarNode node;
        std::vector<NodeId> children;
    };

    explicit GrammarDAG(const ContextFreeGrammar& grammar) {
        std::vector<std::optional<NodeId>> references(grammar.symbols().size());
        root_ = detail::buildGrammarSyntax<NodeId>(grammar,
            [&](GrammarNode node, std::vector<NodeId> children) {
                if (node.kind == GrammarNodeKind::terminal || node.kind == GrammarNodeKind::reference) {
                    auto& id = references[node.symbol];
                    if (!id) id = append(node, {});
                    return *id;
                }
                return append(node, std::move(children));
            });
    }

    NodeId root() const noexcept { return root_; }
    const std::vector<Node>& nodes() const noexcept { return nodes_; }
    const Node& node(NodeId id) const { return nodes_.at(id); }

    // Preorder from the root, visiting shared nodes once. Traverse a node's
    // children to observe every edge, including repeated RHS occurrences.
    template<class Visitor>
    void visit(Visitor&& visitor) const {
        if (nodes_.empty()) return;
        std::vector<bool> visited(nodes_.size());
        std::vector<NodeId> pending{root_};
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            if (visited[id]) continue;
            visited[id] = true;
            const auto& current = nodes_[id];
            std::invoke(visitor, id, current);
            pending.insert(pending.end(), current.children.rbegin(), current.children.rend());
        }
    }

private:
    NodeId append(GrammarNode node, std::vector<NodeId> children) {
        nodes_.push_back({node, std::move(children)});
        return nodes_.size() - 1;
    }

    std::vector<Node> nodes_;
    NodeId root_;
};

inline GrammarDAG grammarDAG(const ContextFreeGrammar& grammar) {
    return GrammarDAG(grammar);
}

// Preorder traversal of a derivation returned by an existing liblr parser.
template<class Visitor>
void visitParseTree(const ParseNode& root, Visitor&& visitor) {
    detail::visitTreePreorder(root, visitor);
}

} // namespace firestone::lr
