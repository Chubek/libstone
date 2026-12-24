#pragma once
#include <shiba30/types.hpp>
namespace shiba30 {
class symbol_table {
    std::vector<std::map<string, sh_id>> levels{1};
    std::map<sh_id, sh_id> bindings;
    std::map<sh_id, std::vector<sh_id>> uses;

  public:
    void enter() { levels.emplace_back(); }
    void leave() {
        if (levels.size() == 1)
            throw error("cannot leave file scope");
        levels.pop_back();
    }
    void define(const string &name, sh_id id) {
        levels.back()[name] = id;
        bindings[id] = id;
    }
    sh_id lookup(const string &name) const {
        for (auto it = levels.rbegin(); it != levels.rend(); ++it)
            if (auto p = it->find(name); p != it->end())
                return p->second;
        return SH_NONE;
    }
    sh_id reference(const string &name, sh_id id) {
        auto def = lookup(name);
        if (def != SH_NONE) {
            bindings[id] = def;
            uses[def].push_back(id);
        }
        return def;
    }
    sh_id declaration_of(sh_id id) const {
        auto i = bindings.find(id);
        return i == bindings.end() ? SH_NONE : i->second;
    }
    std::vector<sh_id> references_to(sh_id id) const {
        auto i = uses.find(id);
        return i == uses.end() ? std::vector<sh_id>{} : i->second;
    }
};
} // namespace shiba30
