#pragma once
#include <shiba30/dominance.hpp>
#include <shiba30/ssa.hpp>
namespace shiba30 {
inline void verify(const ssa_function &f) {
    auto &g = f.cfg;
    auto count = g.blocks.size();
    if (g.entry >= count || count != f.blocks.size())
        throw error("invalid entry or block count");
    for (auto &b : g.blocks) {
        size_t arity = b.term == terminator::branch ? 2 : b.term == terminator::jump ? 1 : 0;
        if (b.successors.size() != arity)
            throw error("bad terminator arity");
        for (auto s : b.successors)
            if (s >= count)
                throw error("bad successor");
    }
    for (auto &block : g.blocks)
        for (auto dst : block.successors)
            if (dst == g.entry)
                throw error("entry has predecessors");
    auto live = g.reachable();
    for (sh_id b = 0; b < count; ++b)
        if (!live.contains(b) &&
            (!f.blocks[b].instructions.empty() || f.blocks[b].result != SH_NONE))
            throw error("values in unreachable block");
    dominance dom(g.entry, g.edges(), "cfg");
    std::map<sh_id, std::set<sh_id>> pred;
    std::map<sh_id, sh_id> owner;
    for (auto b : live) {
        for (auto s : g.blocks[b].successors)
            pred[s].insert(b);
        bool normal = false;
        for (auto v : f.blocks[b].instructions) {
            if (v >= f.values.size() || !owner.emplace(v, b).second)
                throw error("invalid or duplicate definition");
            if (f.values[v].op == "phi") {
                if (normal)
                    throw error("late phi");
            } else
                normal = true;
        }
    }
    if (owner.size() != f.values.size())
        throw error("unowned value");
    std::set<sh_id> seen;
    auto check = [&](sh_id v, sh_id use, bool edge_use = false) {
        if (!owner.contains(v) || !dom.dominates(owner.at(v), use) ||
            (!edge_use && owner.at(v) == use && !seen.contains(v)))
            throw error("definition does not dominate use");
    };
    for (auto b : live) {
        for (auto id : f.blocks[b].instructions) {
            auto &i = f.values[id];
            if (i.op.empty() || !i.type.known())
                throw error("invalid instruction");
            if (i.op == "phi") {
                if (i.incoming.empty() || !i.operands.empty() ||
                    i.incoming.size() != pred[b].size())
                    throw error("bad phi arity");
                for (auto [p, v] : i.incoming) {
                    if (!pred[b].contains(p))
                        throw error("invalid incoming block");
                    check(v, p, true);
                    if (f.values[v].type != i.type)
                        throw error("phi type mismatch");
                }
            } else {
                if (!i.incoming.empty())
                    throw error("unexpected incoming values");
                for (auto v : i.operands)
                    check(v, b);
            }
            seen.insert(id);
        }
        auto result = f.blocks[b].result;
        if ((g.blocks[b].term == terminator::branch || g.blocks[b].term == terminator::return_) &&
            result == SH_NONE)
            throw error("missing condition or return value");
        if (result != SH_NONE)
            check(result, b);
    }
}
} // namespace shiba30
