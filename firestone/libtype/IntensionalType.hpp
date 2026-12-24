#pragma once
#include "Imperative.hpp"
#include <memory>

namespace firestone::type {

// A predicate-defined subset of a structural base type. Value is the caller's
// representation of base values; the caller must ensure that values passed to
// contains() belong to base_type(). The predicate need not be decidable or
// pure, and exceptions from it are propagated.
//
// Identity is the identity of a definition, not the name or the set of values
// accepted by its predicate. Copies share identity; independently constructed
// definitions (including refinements) do not, even if they look alike.
template <typename Value>
class IntensionalType {
public:
    using Predicate = std::function<bool(const Value&)>;

    IntensionalType(std::string name, Type base, Predicate predicate)
        : definition_(make_definition(std::move(name), std::move(base), std::move(predicate))) {}

    // Copy the shared handle even from an rvalue, so every handle stays usable.
    IntensionalType(const IntensionalType&) noexcept = default;
    IntensionalType& operator=(const IntensionalType&) noexcept = default;

    const std::string& name() const { return definition_->name; }
    const Type& base_type() const { return definition_->base; }
    bool contains(const Value& value) const {
        // A predicate may reassign this handle; keep its definition alive during the call.
        auto definition = definition_;
        return definition->predicate(value);
    }

    // The resulting definition retains the original predicate and accepts a
    // value only if both predicates accept it, in that order.
    IntensionalType refine(std::string name, Predicate predicate) const {
        if (!predicate) throw std::invalid_argument("empty refinement predicate");
        auto parent = definition_;
        return IntensionalType(std::move(name), parent->base,
                               [parent, predicate = std::move(predicate)](const Value& value) {
                                   return parent->predicate(value) && predicate(value);
                               });
    }

    friend bool operator==(const IntensionalType& a, const IntensionalType& b) {
        return a.definition_ == b.definition_;
    }
    friend bool operator!=(const IntensionalType& a, const IntensionalType& b) { return !(a == b); }

private:
    struct Definition {
        std::string name;
        Type base;
        Predicate predicate;
    };

    static std::shared_ptr<const Definition> make_definition(std::string name, Type base, Predicate predicate) {
        if (name.empty()) throw std::invalid_argument("empty intensional type name");
        validate(base);
        if (!predicate) throw std::invalid_argument("empty intensional type predicate");
        return std::make_shared<const Definition>(Definition{std::move(name), std::move(base), std::move(predicate)});
    }

    std::shared_ptr<const Definition> definition_;
};

} // namespace firestone::type
