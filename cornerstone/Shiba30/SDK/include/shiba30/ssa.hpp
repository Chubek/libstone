#pragma once
#include <shiba30/cfg.hpp>
#include <shiba30/types.hpp>
namespace shiba30 {
struct ssa_instruction {
    string op;
    sh_id origin;
    std::vector<sh_id> operands{};
    std::map<sh_id, sh_id> incoming{};
    c_type type{scalar_kind::integer};
};
struct ssa_block {
    std::vector<sh_id> instructions;
    sh_id result = SH_NONE;
};
struct ssa_function {
    control_flow_graph cfg;
    std::vector<ssa_block> blocks;
    std::vector<ssa_instruction> values;
    explicit ssa_function(control_flow_graph graph)
        : cfg(std::move(graph)), blocks(cfg.blocks.size()) {}
    sh_id emit(sh_id block, ssa_instruction ins) {
        auto &seq = blocks.at(block).instructions;
        auto id = sh_id(values.size());
        if (ins.op == "phi")
            seq.insert(seq.begin(), id);
        else
            seq.push_back(id);
        values.push_back(std::move(ins));
        return id;
    }
};
// Resolve variables after all blocks have recorded their last local definition.
// A provisional phi breaks cycles at loop headers.
class ssa_builder {
    ssa_function &f;
    std::map<sh_id, std::set<sh_id>> predecessors;
    using key = std::pair<sh_id, sh_id>;
    std::map<key, sh_id> definitions, entries;
    std::vector<std::pair<key, sh_id>> pending;

  public:
    explicit ssa_builder(ssa_function &fn) : f(fn) {
        for (auto b : f.cfg.reachable())
            for (auto s : f.cfg.blocks[b].successors)
                predecessors[s].insert(b);
    }
    void define(sh_id block, sh_id var, sh_id value) { definitions[{block, var}] = value; }
    sh_id read(sh_id block, sh_id var) {
        auto it = definitions.find({block, var});
        if (it != definitions.end())
            return it->second;
        return entry(block, var);
    }
    sh_id entry(sh_id b, sh_id v) {
        key k{b, v};
        if (auto i = entries.find(k); i != entries.end())
            return i->second;
        if (predecessors[b].empty())
            throw error("variable has no reaching definition");
        auto id = f.emit(b, {"phi", v});
        entries[k] = id;
        pending.push_back({k, id});
        return id;
    }
    void finish() {
        while (!pending.empty()) {
            auto [k, id] = pending.back();
            pending.pop_back();
            for (auto pred : predecessors[k.first]) {
                auto value = read(pred, k.second);
                f.values[id].incoming[pred] = value;
            }
        }
    }
};
} // namespace shiba30
