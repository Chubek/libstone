#pragma once
#include <shiba30/semantic.hpp>
#include <shiba30/verifier.hpp>
namespace shiba30 {
// Signed int scalar subset. Preserve source IDs on every operation.
inline ssa_function lower(const semantic_model &m, sh_id function) {
    auto &t = m.syntax();
    ssa_function f(build_cfg(t, function));
    ssa_builder vars(f);
    auto require_int = [&](sh_id id) {
        if (m.type_of(id) != c_type{scalar_kind::integer})
            throw error("lowering requires plain int");
    };
    require_int(function);
    auto params = t.child(t.child(function, "declarator"), "parameters");
    if (params == SH_NONE)
        throw error("missing parameter list");
    for (auto p : t.get(params).children) {
        if (m.type_of(p) == c_type{scalar_kind::void_} && t.get(p).text.empty())
            continue;
        require_int(p);
        vars.define(f.cfg.entry, p, f.emit(f.cfg.entry, {"parameter", p}));
    }
    std::set<sh_id> locals;
    for (auto p : t.get(params).children)
        locals.insert(p);
    for (auto b : f.cfg.reachable()) {
        auto id = f.cfg.blocks[b].origin;
        if (id == SH_NONE || t.get(id).kind != "declaration")
            continue;
        auto spec = t.child(id, "specifiers");
        if (spec == SH_NONE)
            throw error("missing declaration specifiers");
        for (auto c : t.get(spec).children) {
            auto &word = t.get(c).text;
            if (word != "signed" && word != "int" && word != "auto" && word != "register")
                throw error("unsupported local specifier: " + word);
        }
        for (auto c : t.get(id).children)
            if (t.get(c).kind == "binding")
                locals.insert(c);
    }
    auto local = [&](sh_id use) {
        auto id = m.symbols().declaration_of(use);
        if (!locals.contains(id))
            throw error("expected local variable or parameter");
        return id;
    };
    for (auto b : f.cfg.reachable()) {
        auto id = f.cfg.blocks[b].origin;
        if (id == SH_NONE)
            continue;
        auto expr = [&](auto &&self, sh_id x, unsigned depth) -> sh_id {
            if (depth > 512)
                throw error("expression depth exceeded");
            auto &n = t.get(x);
            auto &c = n.children;
            auto arg = [&](size_t i) { return self(self, c.at(i), depth + 1); };
            if (n.kind == "group")
                return arg(0);
            require_int(x);
            if (n.kind == "number")
                return f.emit(b, {"literal", x});
            if (n.kind == "identifier")
                return vars.read(b, local(x));
            if (n.kind == "assignment" && n.text == "=" && t.get(c.at(0)).kind == "identifier") {
                auto d = local(c[0]);
                require_int(d);
                auto v = arg(1);
                vars.define(b, d, v);
                return v;
            }
            if (n.kind == "binary" && n.text != "&&" && n.text != "||") {
                auto lhs = arg(0);
                auto rhs = arg(1);
                if (n.text == ",")
                    return rhs;
                return f.emit(b, {n.text, x, {lhs, rhs}});
            }
            if (n.kind == "unary" || n.kind == "postfix") {
                auto v = arg(0);
                if ((n.text == "++" || n.text == "--") && t.get(c[0]).kind == "identifier") {
                    auto r = f.emit(b, {n.text, x, {v}});
                    vars.define(b, local(c[0]), r);
                    return n.kind == "postfix" ? v : r;
                }
                if (n.text == "+" || n.text == "-" || n.text == "!" || n.text == "~")
                    return f.emit(b, {"unary" + n.text, x, {v}});
            }
            throw error("unsupported scalar expression: " + n.kind + " " + n.text);
        };
        auto &n = t.get(id);
        if (n.kind == "declaration") {
            for (auto d : n.children)
                if (t.get(d).kind == "binding") {
                    require_int(d);
                    auto &parts = t.get(d).children;
                    auto value =
                        parts.size() == 1 ? f.emit(b, {"undef", d}) : expr(expr, parts.back(), 0);
                    vars.define(b, d, value);
                }
        } else if (n.kind == "expression-statement" || n.kind == "for-init" || n.kind == "return") {
            if (n.kind == "return" && n.children.empty())
                throw error("missing return value");
            if (!n.children.empty()) {
                auto v = expr(expr, n.children.front(), 0);
                if (n.kind == "return")
                    f.blocks[b].result = v;
            }
        } else {
            auto v = expr(expr, id, 0);
            if (f.cfg.blocks[b].term == terminator::branch)
                f.blocks[b].result = v;
        }
    }
    vars.finish();
    verify(f);
    return f;
}
} // namespace shiba30
