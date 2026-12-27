#pragma once

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace shiba30 {

// Owned lexical bindings. Lookups start in the innermost scope. Pointers
// returned by find survive scope pushes and other insertions. They are
// invalidated when their binding or scope is removed or replaced.
template<class T>
class environment {
    using scope_type = std::map<std::string, T, std::less<>>;
    scope_type global_;
    std::list<scope_type> scopes_;

    scope_type& current_scope() noexcept {
        return scopes_.empty() ? global_ : scopes_.back();
    }

public:
    std::size_t depth() const noexcept { return scopes_.size() + 1; }
    void push_scope() { scopes_.emplace_back(); }
    void pop_scope() {
        if (scopes_.empty()) throw std::logic_error("cannot pop global scope");
        scopes_.pop_back();
    }
    // Returns false for a duplicate in this scope; outer bindings may be shadowed.
    bool define(std::string name, T value) {
        return current_scope().try_emplace(std::move(name), std::move(value)).second;
    }
    T* find(std::string_view name) {
        return const_cast<T*>(std::as_const(*this).find(name));
    }
    const T* find(std::string_view name) const {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto binding = it->find(name);
            if (binding != it->end()) return std::addressof(binding->second);
        }
        auto binding = global_.find(name);
        return binding == global_.end() ? nullptr : std::addressof(binding->second);
    }
    bool erase(std::string_view name) {
        auto& scope = current_scope();
        auto it = scope.find(name);
        if (it == scope.end()) return false;
        scope.erase(it);
        return true;
    }
};

} // namespace shiba30
