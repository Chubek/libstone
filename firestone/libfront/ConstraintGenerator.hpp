#pragma once
#include "ConstraintSolver.hpp"
#include "TypeEnvBuilder.hpp"

namespace firestone::front {
struct Inference {
    TypeEnv types;
    std::vector<Constraint> constraints;
    Diagnostics errors;
};
// Requires a structurally verified core tree. The function slot denotes its result type.
inline Inference generate(const Program &p) {
    Inference out{type_env(p), {}, p.errors};
    auto &t = out.types;
    // A branch that transfers control contributes no value to the join.
    std::vector<bool> exits(p.nodes.size());
    for (Id i = p.nodes.size(); i > 0; --i) {
        auto &n = p[i - 1];
        auto &c = n.children;
        if (n.kind == "return") {
            exits[i - 1] = true;
        } else if (n.kind == "if") {
            exits[i - 1] = exits[c[0]] || (c.size() == 3 && exits[c[1]] && exits[c[2]]);
        } else if (n.kind != "fn") {
            // Operands and initializers are evaluated too; a nested block may
            // return before the enclosing expression produces a value.
            for (Id child : c)
                if (exits[child])
                    exits[i - 1] = true;
        }
    }
    for (Id id = 0; id < p.nodes.size(); ++id) {
        auto &n = p[id];
        auto &k = n.kind;
        auto &c = n.children;
        auto eq = [&](Type a, Type b) { out.constraints.push_back({std::move(a), std::move(b), n.span}); };
        auto is = [&](Type a) { eq(t[id], a); };
        auto arg = [&](Id i) { return t.at(c.at(i)); };
        auto ann = n.tags.find("type");
        if (ann != n.tags.end()) {
            auto ty = annotation(ann->second);
            if (!ty)
                out.errors.push_back({n.span, "invalid type annotation: " + ann->second});
            else
                is(*ty);
        }
        if (k == "int")
            is({"Int"});
        else if (k == "string")
            is({"String"});
        else if (k == "bool")
            is({"Bool"});
        else if (k == "add" || k == "sub" || k == "mul") {
            is({"Int"});
            if (!exits[c[0]])
                eq(arg(0), t[id]);
            if (!exits[c[1]])
                eq(arg(1), t[id]);
        } else if (k == "eq") {
            is({"Bool"});
            if (!exits[c[0]] && !exits[c[1]])
                eq(arg(0), arg(1));
        } else if (k == "not") {
            is({"Bool"});
            if (!exits[c[0]])
                eq(arg(0), t[id]);
        } else if (k == "let" || k == "move") {
            if (!exits[c[0]])
                is(arg(0));
        } else if (k == "borrow")
            is({"Ref", {arg(0)}});
        else if (k == "box")
            is({"Box", {arg(0)}});
        else if (k == "load") {
            if (!exits[c[0]])
                eq(arg(0), {"Box", {t[id]}});
        } else if (k == "if") {
            if (!exits[c[0]])
                eq(arg(0), {"Bool"});
            if (c.size() == 3 && !exits[c[0]]) {
                if (!exits[c[1]])
                    is(arg(1));
                if (!exits[c[2]])
                    is(arg(2));
            } else if (c.size() == 2)
                is({"Unit"});
        } else if (k == "name" || k == "assign" || k == "call") {
            if (n.target == none)
                continue;
            if (k == "assign") {
                if (!exits[c[0]])
                    eq(t[n.target], arg(0));
                is({"Unit"});
            } else
                is(t[n.target]);
            if (k == "call") {
                auto &params = p[n.target].children;
                if (params.size() != c.size() + 1)
                    out.errors.push_back({n.span, "wrong arity: " + n.text});
                else
                    for (Id i = 0; i < c.size(); ++i)
                        if (!exits[c[i]])
                            eq(arg(i), t[params[i]]);
            }
        } else if (k == "return") {
            if (n.owner != none && !exits[c[0]])
                eq(t[n.owner], arg(0));
            is({"Unit"});
        } else if (k == "fn") {
            if (!exits[c.back()])
                is(t[c.back()]);
        } else if (k == "block" || k == "seq") {
            if (c.empty() || p[c.back()].kind == "fn" || p[c.back()].kind == "let")
                is({"Unit"});
            else
                is(t[c.back()]);
        } else if (k != "param")
            is({"Unit"});
    }
    return out;
}
} // namespace firestone::front
