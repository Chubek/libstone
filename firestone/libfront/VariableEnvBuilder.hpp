#pragma once
#include "Common.hpp"

namespace firestone::front {
class VariableEnv {
    std::vector<std::map<std::string, Id>> scopes{1};

public:
    void push() { scopes.emplace_back(); }
    void pop() {
        if (scopes.size() == 1)
            throw std::logic_error("cannot pop root");
        scopes.pop_back();
    }
    bool declare(const std::string &name, Id id) { return scopes.back().emplace(name, id).second; }
    Id lookup(const std::string &name) const {
        for (auto i = scopes.rbegin(); i != scopes.rend(); ++i) {
            auto it = i->find(name);
            if (it != i->end())
                return it->second;
        }
        return none;
    }
};
} // namespace firestone::front
