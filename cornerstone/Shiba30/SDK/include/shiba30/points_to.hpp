#pragma once
#include <set>
#include <shiba30/sdk.hpp>
namespace shiba30 {
// Flow-insensitive inclusion constraints for caller-supplied pointer/object IDs.
class points_to {
    std::map<sh_id, std::set<sh_id>> targets, copies;
    std::set<sh_id> unknown, unresolved;
    bool solved = false;

  public:
    void address(sh_id ptr, sh_id object) {
        solved = false;
        targets[ptr].insert(object);
    }
    void escape(sh_id ptr) {
        solved = false;
        unknown.insert(ptr);
    }
    void copy(sh_id dst, sh_id src) {
        solved = false;
        copies[src].insert(dst);
    }
    void solve() {
        std::set<sh_id> todo = unknown;
        for (auto &[id, _] : targets)
            todo.insert(id);
        while (!todo.empty()) {
            auto p = *todo.begin();
            todo.erase(todo.begin());
            for (auto q : copies[p]) {
                if (p == q)
                    continue;
                auto &dst = targets[q];
                auto size = dst.size();
                dst.insert(targets[p].begin(), targets[p].end());
                bool changed = unknown.contains(p) && unknown.insert(q).second;
                if (changed || size != dst.size())
                    todo.insert(q);
            }
        }
        unresolved = unknown;
        for (auto &[p, _] : copies)
            if (targets[p].empty())
                todo.insert(p);
        while (!todo.empty()) {
            auto p = *todo.begin();
            todo.erase(todo.begin());
            if (!unresolved.insert(p).second)
                continue;
            for (auto q : copies[p])
                todo.insert(q);
        }
        solved = true;
    }
    bool incomplete(sh_id p) const {
        return !solved || unresolved.contains(p) || !targets.contains(p) || targets.at(p).empty();
    }
    const std::set<sh_id> &objects(sh_id p) const {
        static const std::set<sh_id> empty;
        auto i = targets.find(p);
        return i == targets.end() ? empty : i->second;
    }
};
} // namespace shiba30
