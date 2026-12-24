#pragma once
#include "Imperative.hpp"
#include <deque>

namespace firestone::type {

// An append-only collection of structurally distinct types. IDs are local to
// a universe and remain valid as it grows. This is a type registry, not a
// hierarchy of type-theory sorts.
using TypeId = std::size_t;
inline constexpr TypeId invalid_type_id = ir::invalid_id;

class TypeUniverse {
public:
    TypeUniverse() = default;
    TypeUniverse(const TypeUniverse&) = default;
    TypeUniverse(TypeUniverse&& other) { swap_contents(other); }

    // Keep types and aliases in sync if copying the replacement fails.
    TypeUniverse& operator=(TypeUniverse other) noexcept {
        swap_contents(other);
        return *this;
    }

    // Void is admitted at the root, as it is for function results. Nested
    // occurrences are still governed by the structural type validator.
    TypeId intern(const Type& type) {
        if (auto existing = find(type)) return *existing;
        if (types_.size() == invalid_type_id) throw std::overflow_error("type universe is full");
        types_.push_back(type);
        return types_.size() - 1;
    }

    std::optional<TypeId> find(const Type& type) const {
        validate(type, true);
        for (TypeId i = 0; i < types_.size(); ++i)
            if (types_[i] == type) return i;
        return {};
    }

    // References returned by at() survive subsequent calls to intern().
    const Type& at(TypeId id) const { return types_.at(id); }
    bool contains(TypeId id) const noexcept { return id < types_.size(); }
    std::size_t size() const noexcept { return types_.size(); }
    bool empty() const noexcept { return types_.empty(); }

    // Names are aliases, independent of the structural type's own name.
    // Rebinding even to the same ID is rejected to catch duplicate declarations.
    void bind(std::string name, TypeId id) {
        if (name.empty()) throw std::invalid_argument("empty type name");
        if (!contains(id)) throw std::out_of_range("invalid type ID");
        if (!names_.emplace(std::move(name), id).second)
            throw std::invalid_argument("duplicate type name");
    }

    std::optional<TypeId> lookup(const std::string& name) const {
        auto found = names_.find(name);
        if (found == names_.end()) return {};
        return found->second;
    }

private:
    void swap_contents(TypeUniverse& other) noexcept {
        types_.swap(other.types_);
        names_.swap(other.names_);
    }

    std::deque<Type> types_;
    std::map<std::string, TypeId> names_;
};

} // namespace firestone::type
