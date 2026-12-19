#pragma once
#include "VariableEnvBuilder.hpp"

namespace firestone::front {
// Owning flat representation. IDs are stable preorder positions within this snapshot.
struct Entry {
    std::string kind, text;
    Span span;
    Tags tags;
    Id parent = none, owner = none, target = none;
    std::vector<Id> children{};
    Id end = none; // exclusive subtree boundary
};
struct Program {
    std::vector<Entry> nodes;
    Diagnostics errors;
    const Entry &operator[](Id id) const { return nodes.at(id); }
};
inline Program bind(const Node &root, Limits limits = {}) {
    Program p;
    detail::Budget b{limits};
    auto index = [&](auto &self, const Node &n, Id parent, Id owner, Id depth) -> Id {
        b.visit(depth);
        Id id = p.nodes.size();
        p.nodes.push_back({n.kind, n.text, n.span, n.tags, parent, owner});
        for (auto &child : n.children) {
            Id c = self(self, child, id, n.kind == "fn" ? id : owner, depth + 1);
            p.nodes[id].children.push_back(c);
        }
        p.nodes[id].end = p.nodes.size();
        return id;
    };
    index(index, root, none, none, 0);
    VariableEnv env;
    auto fail = [&](Id id, std::string msg) { p.errors.push_back({p[id].span, msg + p[id].text}); };
    auto declare = [&](Id id) {
        if (!env.declare(p[id].text, id))
            fail(id, "duplicate declaration: ");
    };
    // Sequences do not introduce a scope, so their declarations participate
    // in the same hoisting pass as the surrounding block or module.
    auto hoist = [&](auto &self, Id id) -> void {
        for (Id c : p[id].children) {
            if (p[c].kind == "fn")
                declare(c);
            else if (p[c].kind == "seq")
                self(self, c);
        }
    };
    auto walk = [&](auto &self, Id id) -> void {
        auto &n = p.nodes[id];
        auto &k = n.kind;
        bool scope = k == "block" || k == "module" || k == "fn";
        if (scope)
            env.push();
        if (n.parent != none && (k == "let" || k == "fn" || k == "return" || k == "import")) {
            auto &parent = p[n.parent].kind;
            if (parent != "block" && parent != "module" && parent != "seq")
                fail(id, "misplaced " + k + ": ");
        }
        if (k == "seq" && n.parent != none && p[n.parent].kind != "seq" && p[n.parent].kind != "block" &&
            p[n.parent].kind != "module")
            fail(id, "misplaced sequence");
        if ((k == "borrow" || k == "move") &&
            (n.children.size() != 1 || p[n.children.front()].kind != "name"))
            fail(id, k + " requires a name");
        if (k == "return" && n.owner == none)
            fail(id, "return outside function");
        if (k == "param" && (n.parent == none || p[n.parent].kind != "fn"))
            fail(id, "misplaced parameter: ");
        if (k == "name" || k == "call" || k == "assign") {
            n.target = env.lookup(n.text);
            if (n.target == none)
                fail(id, "unknown name: ");
            else if ((p[n.target].kind == "fn") != (k == "call"))
                fail(id, "wrong declaration kind: ");
        }
        if (k == "block" || k == "module" || (k == "seq" && n.parent == none))
            hoist(hoist, id);
        for (Id c : n.children)
            self(self, c);
        if (k == "let" || k == "param")
            declare(id);
        if (scope)
            env.pop();
    };
    if (root.kind == "fn")
        declare(0);
    walk(walk, 0);
    return p;
}
} // namespace firestone::front
