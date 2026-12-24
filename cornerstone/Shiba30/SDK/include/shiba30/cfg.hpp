#pragma once
#include <set>
#include <shiba30/declarations.hpp>
namespace shiba30 {
enum class terminator { jump, branch, return_, exit };
struct basic_block {
    sh_id origin;
    terminator term;
    std::vector<sh_id> successors;
};
struct control_flow_graph {
    sh_id entry = SH_NONE;
    std::vector<basic_block> blocks;
    std::set<sh_id> reachable() const {
        std::set<sh_id> seen;
        std::vector<sh_id> todo{entry};
        while (!todo.empty()) {
            auto b = todo.back();
            todo.pop_back();
            if (seen.insert(b).second) {
                auto &v = blocks.at(b).successors;
                todo.insert(todo.end(), v.begin(), v.end());
            }
        }
        return seen;
    }
    std::vector<edge> edges() const {
        std::vector<edge> out;
        for (sh_id i = 0; i < blocks.size(); ++i)
            for (auto to : blocks[i].successors)
                out.push_back({i, to, "cfg"});
        return out;
    }
};
inline control_flow_graph build_cfg(const syntax_snapshot &t, sh_id function) {
    if (t.get(function).kind != "function")
        throw error("expected function definition");
    control_flow_graph g;
    auto add = [&](sh_id origin, terminator term, std::vector<sh_id> targets) {
        g.blocks.push_back({origin, term, std::move(targets)});
        return sh_id(g.blocks.size() - 1);
    };
    auto jump = [&](sh_id origin, sh_id dest) {
        if (dest == SH_NONE)
            throw error("jump outside loop");
        return add(origin, terminator::jump, {dest});
    };
    auto build = [&](auto &&self, sh_id id, sh_id next, sh_id brk, sh_id cont,
                     unsigned depth) -> sh_id {
        if (depth > 1024)
            throw error("CFG depth exceeded");
        auto &n = t.get(id);
        auto &c = n.children;
        auto &k = n.kind;
        auto sub = [&](sh_id s, sh_id dest) { return self(self, s, dest, brk, cont, depth + 1); };
        if (k == "compound") {
            for (auto it = c.rbegin(); it != c.rend(); ++it)
                next = sub(*it, next);
            return next;
        }
        if (k == "return")
            return add(id, terminator::return_, {});
        if (k == "if") {
            auto yes = sub(c.at(1), next);
            auto no = c.size() == 3 ? sub(c[2], next) : next;
            return add(c.at(0), terminator::branch, {yes, no});
        }
        if (k == "break")
            return jump(SH_NONE, brk);
        if (k == "continue")
            return jump(SH_NONE, cont);
        if (k == "while" || k == "do" || k == "for") {
            bool isfor = k == "for";
            auto cond = c.at(k == "while" ? 0 : 1);
            if (isfor) {
                auto &expr = t.get(cond).children;
                cond = expr.empty() ? SH_NONE : expr.front();
            }
            auto head = add(cond, cond == SH_NONE ? terminator::jump : terminator::branch, {});
            auto step = isfor && c.size() == 4 ? jump(c.at(2), head) : head;
            auto body = self(self, k == "do" ? c.at(0) : c.back(), step, next, step, depth + 1);
            g.blocks[head].successors.push_back(body);
            if (cond != SH_NONE)
                g.blocks[head].successors.push_back(next);
            return isfor ? jump(c.at(0), head) : k == "do" ? body : head;
        }
        if (k == "declaration" || k == "expression-statement")
            return jump(id, next);
        throw error("unsupported CFG statement: " + k);
    };
    auto end = add(SH_NONE, terminator::exit, {});
    auto body = build(build, t.get(function).children.back(), end, SH_NONE, SH_NONE, 0);
    g.entry = jump(SH_NONE, body);
    return g;
}
} // namespace shiba30
