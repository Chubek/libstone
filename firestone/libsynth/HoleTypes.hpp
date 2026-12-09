#ifndef FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP
#define FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP

// A small typed production registry. The object language, node matching,
// child extraction, construction and type relation all belong to the caller.

#include "common.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace libstone::firestone::synth::grammar {

using HoleId = std::size_t;

template<class Candidate, class Type>
struct Production {
    using Split = std::function<std::optional<std::vector<Candidate>>(const Candidate&)>;
    using Build = std::function<Candidate(std::span<const Candidate>)>;

    std::vector<HoleId> operands;
    Split split;
    Build build;
};

template<class Candidate, class Type, class TypeOf, class TypeEqual>
class Grammar {
    struct Hole {
        Type type;
        std::vector<Production<Candidate, Type>> productions;
    };

    std::vector<Hole> holes_;
    TypeOf type_of_;
    TypeEqual type_equal_;
    std::size_t max_holes_;

    void check(HoleId id) const {
        if (id >= holes_.size()) throw std::out_of_range("invalid grammar hole");
    }

public:
    Grammar(TypeOf type_of, TypeEqual type_equal, std::size_t max_holes)
        : type_of_(std::move(type_of)), type_equal_(std::move(type_equal)),
          max_holes_(max_holes) {
        if (max_holes_ == 0) throw std::invalid_argument("grammar needs at least one hole");
    }

    HoleId add_hole(Type type) {
        if (holes_.size() >= max_holes_) throw std::length_error("too many grammar holes");
        holes_.push_back(Hole{std::move(type), {}});
        return holes_.size() - 1;
    }

    const Type& hole_type(HoleId id) const {
        check(id);
        return holes_[id].type;
    }

    template<class Split, class Build>
    void add_production(HoleId id, std::vector<HoleId> operands,
                        Split split, Build build) {
        check(id);
        for (const auto operand : operands) check(operand);
        typename Production<Candidate, Type>::Split stored_split(std::move(split));
        typename Production<Candidate, Type>::Build stored_build(std::move(build));
        if (!stored_split || !stored_build)
            throw std::invalid_argument("production needs split and build callbacks");
        holes_[id].productions.push_back(
            Production<Candidate, Type>{std::move(operands), std::move(stored_split),
                                        std::move(stored_build)});
    }

    const std::vector<Production<Candidate, Type>>& productions(HoleId id) const {
        check(id);
        return holes_[id].productions;
    }

    std::size_t hole_count() const noexcept { return holes_.size(); }

    bool matches_type(const Candidate& candidate, HoleId id) const {
        check(id);
        return static_cast<bool>(type_equal_(type_of_(candidate), holes_[id].type));
    }
};

namespace detail {
template<class Candidate, class Type, class TypeOf, class TypeEqual>
bool derive_node(const Grammar<Candidate, Type, TypeOf, TypeEqual>& grammar,
                 HoleId hole, const Candidate& candidate,
                 std::size_t depth, std::size_t max_depth) {
    if (depth > max_depth || hole >= grammar.hole_count() ||
        !grammar.matches_type(candidate, hole)) return false;
    for (const auto& rule : grammar.productions(hole)) {
        const auto children = rule.split(candidate);
        if (!children || children->size() != rule.operands.size()) continue;
        if (!children->empty() && depth == max_depth) continue;
        bool matched = true;
        for (std::size_t i = 0; i < children->size(); ++i)
            matched = matched && derive_node(grammar, rule.operands[i], (*children)[i],
                                            depth + 1, max_depth);
        if (matched) return true;
    }
    return false;
}
} // namespace detail

// Accepted means grammar membership under the caller's splitters and type
// relation. It is neither semantic equivalence nor a claim about all programs.
template<class Candidate, class Type, class TypeOf, class TypeEqual>
Check<std::monostate> derives(const Grammar<Candidate, Type, TypeOf, TypeEqual>& grammar,
                              HoleId root, const Candidate& term,
                              std::size_t max_depth) {
    if (root >= grammar.hole_count())
        return make_check<std::monostate>(Verification::Refuted, std::nullopt, {},
                                          Evidence::None, "invalid root hole");
    if (!grammar.matches_type(term, root))
        return make_check<std::monostate>(Verification::Refuted, std::nullopt, {},
                                          Evidence::None, "root type mismatch");
    if (!detail::derive_node(grammar, root, term, 0, max_depth))
        return make_check<std::monostate>(Verification::Refuted, std::nullopt, {},
                                          Evidence::None, "no derivation within depth");
    return make_check<std::monostate>(Verification::Accepted,
                                      std::optional<std::monostate>{std::monostate{}}, {},
                                      Evidence::Bounded, "bounded grammar membership");
}

} // namespace libstone::firestone::synth::grammar
#endif // FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP
