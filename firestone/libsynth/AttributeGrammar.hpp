#ifndef FIRESTONE_LIBSYNTH_ATTRIBUTE_GRAMMAR_HPP
#define FIRESTONE_LIBSYNTH_ATTRIBUTE_GRAMMAR_HPP
#include "Common.hpp"
#include <array>
#include <functional>
#include <type_traits>

namespace libstone::firestone::synth {

// L-attributed equations over expression occurrences: a child receives its
// parent's inherited attribute and synthesized attributes of left siblings.
// Reused Term pointers are evaluated separately for each inherited context.
template<class Inherited, class Synthesized>
struct AttributeGrammar {
    using Left = std::span<const Synthesized>;
    std::function<Inherited(const Expr&, const Inherited&, std::size_t, Left)> inherit;
    std::function<Synthesized(const Expr&, const Inherited&, Left)> synthesize;
};

template<class Inherited, class Synthesized>
Synthesized evaluate_attributes(const AttributeGrammar<Inherited, Synthesized>& rules,
                                const Term& root, const Inherited& initial) {
    if (!root || !rules.inherit || !rules.synthesize)
        throw std::invalid_argument("attribute grammar requires a root and both equations");
    auto visit = [&](auto&& recurse, const Term& t, const Inherited& inherited) -> Synthesized {
        // A Boolean attribute needs real bool storage for the callback spans.
        constexpr bool boolean = std::is_same_v<Synthesized, bool>;
        std::conditional_t<boolean, std::array<bool, Expr::max_arity>,
                           std::vector<Synthesized>> children{};
        if constexpr (!boolean) children.reserve(t->args().size());
        for (std::size_t i = 0; i < t->args().size(); ++i) {
            auto ctx = rules.inherit(*t, inherited, i, {children.data(), i});
            if constexpr (boolean) children[i] = recurse(recurse, t->args()[i], ctx);
            else children.push_back(recurse(recurse, t->args()[i], ctx));
        }
        return rules.synthesize(*t, inherited, {children.data(), t->args().size()});
    };
    return visit(visit, root, initial);
}

struct StructuralAttributes {
    std::size_t nodes = 1;
    std::size_t longest_path = 1;
    std::size_t max_input_extent = 0; // 0 for no references; saturated for SIZE_MAX.
    std::size_t max_absolute_depth = 0;
};
inline StructuralAttributes structural_attributes(const Term& root) {
    AttributeGrammar<std::size_t, StructuralAttributes> rules{
        [](const Expr&, const std::size_t& depth, std::size_t, auto) { return depth + 1; },
        [](const Expr& e, const std::size_t& depth, auto children) {
            StructuralAttributes a;
            a.max_absolute_depth = depth;
            if (e.op() == Op::Input) {
                const auto i = e.input_index();
                a.max_input_extent = i == std::numeric_limits<std::size_t>::max() ? i : i + 1;
            }
            for (const auto& c : children) {
                a.nodes += c.nodes;
                a.longest_path = std::max(a.longest_path, 1 + c.longest_path);
                a.max_input_extent = std::max(a.max_input_extent, c.max_input_extent);
                a.max_absolute_depth = std::max(a.max_absolute_depth, c.max_absolute_depth);
            }
            return a;
        }};
    return evaluate_attributes(rules, root, std::size_t{0});
}

} // namespace libstone::firestone::synth
#endif
