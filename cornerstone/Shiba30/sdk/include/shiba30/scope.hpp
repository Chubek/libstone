#pragma once

#include <shiba30/sdk.hpp>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace shiba30 {

// An explicit lexical scope tree. Names and values are supplied by the
// client: this does not attempt to infer C namespaces or declaration rules.
// Binding pointers survive adding scopes and declaring other names. They
// become invalid when the owning tree or binding is destroyed or replaced.
template<class T>
class scope_tree {
public:
    using id_type = size_t;
    struct binding {
        id_type scope;
        const T* value;
    };

private:
    struct scope {
        std::optional<id_type> parent;
        std::map<string, T, std::less<>> names;

        const T* find(string_view name) const {
            auto it = names.find(name);
            return it == names.end() ? nullptr : std::addressof(it->second);
        }
    };
    scope root_;
    std::deque<scope> scopes_;

    const scope& scope_at(id_type id) const {
        if (id >= size()) throw error("invalid scope ID");
        return id == root() ? root_ : scopes_[id - 1];
    }

    scope& scope_at(id_type id) {
        return const_cast<scope&>(std::as_const(*this).scope_at(id));
    }

public:
    scope_tree() = default;
    // Container copy operations may be declared even for noncopyable values.
    scope_tree(const scope_tree&) requires std::is_copy_constructible_v<T> = default;
    scope_tree& operator=(const scope_tree&) requires std::is_copy_constructible_v<T> = default;
    scope_tree(scope_tree&&) = default;
    scope_tree& operator=(scope_tree&&) = default;

    static constexpr id_type root() noexcept { return 0; }
    size_t size() const noexcept { return scopes_.size() + 1; }

    id_type add(id_type parent) {
        scope_at(parent);
        scopes_.push_back({parent, {}});
        return scopes_.size();
    }
    std::optional<id_type> parent(id_type id) const {
        return scope_at(id).parent;
    }
    // Returns false without replacing an existing binding in this scope.
    bool declare(id_type id, string name, T value) {
        return scope_at(id).names.try_emplace(std::move(name), std::move(value)).second;
    }
    const T* local(id_type id, string_view name) const {
        return scope_at(id).find(name);
    }
    std::optional<binding> lookup(id_type id, string_view name) const {
        for (;;) {
            const auto& current = scope_at(id);
            if (auto value = current.find(name)) return binding{id, value};
            if (!current.parent) return std::nullopt;
            id = *current.parent;
        }
    }
};

} // namespace shiba30
