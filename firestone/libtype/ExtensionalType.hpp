#pragma once
#include "Atomic.hpp"
#include <iterator>

namespace firestone::type {

// A finite, explicitly enumerated subset of an atomic carrier. Member names
// are opaque canonical identifiers supplied by the caller, not parsed
// literals: distinct strings denote distinct values within a carrier.
// In particular this does not enumerate, or imply completeness of, the
// underlying atomic type.
struct ExtensionalType {
    Atomic carrier;
    std::set<std::string> members;

    static ExtensionalType finite(Atomic carrier, std::set<std::string> members = {});

    friend bool operator==(const ExtensionalType& a, const ExtensionalType& b) {
        return a.carrier == b.carrier && a.members == b.members;
    }
    friend bool operator!=(const ExtensionalType& a, const ExtensionalType& b) {
        return !(a == b);
    }
};

inline void validate(const ExtensionalType& type) {
    if (!valid_atomic(type.carrier)) throw std::invalid_argument("invalid extensional carrier");
    // The empty string, if present, is the first member in sorted order.
    if (!type.members.empty() && type.members.begin()->empty())
        throw std::invalid_argument("empty extensional member identifier");
}

inline ExtensionalType ExtensionalType::finite(Atomic carrier, std::set<std::string> members) {
    ExtensionalType result{std::move(carrier), std::move(members)};
    validate(result);
    return result;
}

inline bool contains(const ExtensionalType& type, const std::string& member) {
    validate(type);
    return type.members.count(member) != 0;
}

// Set operations require the same carrier, even for empty sets.
inline void require_same_carrier(const ExtensionalType& left, const ExtensionalType& right) {
    validate(left);
    validate(right);
    if (left.carrier != right.carrier) throw std::invalid_argument("extensional carriers differ");
}

inline bool is_subset(const ExtensionalType& left, const ExtensionalType& right) {
    require_same_carrier(left, right);
    return std::includes(right.members.begin(), right.members.end(), left.members.begin(), left.members.end());
}

inline bool extensionally_equal(const ExtensionalType& left, const ExtensionalType& right) {
    validate(left);
    validate(right);
    return left == right;
}

inline ExtensionalType set_union(const ExtensionalType& left, const ExtensionalType& right) {
    require_same_carrier(left, right);
    ExtensionalType result{left.carrier, {}};
    std::set_union(left.members.begin(), left.members.end(), right.members.begin(), right.members.end(),
                   std::inserter(result.members, result.members.end()));
    return result;
}

inline ExtensionalType set_intersection(const ExtensionalType& left, const ExtensionalType& right) {
    require_same_carrier(left, right);
    ExtensionalType result{left.carrier, {}};
    std::set_intersection(left.members.begin(), left.members.end(), right.members.begin(), right.members.end(),
                          std::inserter(result.members, result.members.end()));
    return result;
}

inline ExtensionalType set_difference(const ExtensionalType& left, const ExtensionalType& right) {
    require_same_carrier(left, right);
    ExtensionalType result{left.carrier, {}};
    std::set_difference(left.members.begin(), left.members.end(), right.members.begin(), right.members.end(),
                        std::inserter(result.members, result.members.end()));
    return result;
}

inline ExtensionalType set_symmetric_difference(const ExtensionalType& left, const ExtensionalType& right) {
    require_same_carrier(left, right);
    ExtensionalType result{left.carrier, {}};
    std::set_symmetric_difference(left.members.begin(), left.members.end(), right.members.begin(), right.members.end(),
                                  std::inserter(result.members, result.members.end()));
    return result;
}

} // namespace firestone::type
