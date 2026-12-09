#ifndef FIRESTONE_LIBSYNTH_ATTRIBUTE_GRAMMAR_HPP
#define FIRESTONE_LIBSYNTH_ATTRIBUTE_GRAMMAR_HPP

// Bounded inherited/synthesized attribute evaluation. Tree shape, equations,
// cycle behavior and attribute meaning are caller-owned.

#include "common.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::attributes {

template<class Node, class Inherited, class Synthesized,
         class Children, class Inherit, class Synthesize>
Outcome<Synthesized> evaluate(const Node& root, const Inherited& root_context,
                              Children children, Inherit inherit,
                              Synthesize synthesize, Budget budget) {
    auto meter = make_meter(budget);

    auto visit = [&](auto&& self, const Node& node,
                     const Inherited& inherited) -> Outcome<Synthesized> {
        if (!meter.consume(Tick::Step, 1))
            return make_empty_outcome<Synthesized>(meter, Evidence::None,
                                                   "attribute node budget reached");
        const auto child_nodes = children(node);
        if (!meter.consume(Tick::Work, child_nodes.size()))
            return make_empty_outcome<Synthesized>(meter, Evidence::None,
                                                   "attribute work budget reached");
        std::vector<Inherited> child_inherited;
        std::vector<Synthesized> child_synthesized;
        child_inherited.reserve(child_nodes.size());
        child_synthesized.reserve(child_nodes.size());
        for (std::size_t i = 0; i < child_nodes.size(); ++i) {
            const std::span<const Inherited> left(child_inherited.data(),
                                                  child_inherited.size());
            child_inherited.push_back(inherit(child_nodes[i], inherited, i, left));
            auto child = self(self, child_nodes[i], child_inherited.back());
            if (!child.candidate) return child;
            child_synthesized.push_back(std::move(*child.candidate));
        }
        Synthesized result = synthesize(
            node, inherited,
            std::span<const Synthesized>(child_synthesized.data(), child_synthesized.size()));
        return make_outcome(meter, std::optional<Synthesized>{std::move(result)},
                            Evidence::Bounded, "attributes evaluated");
    };

    return visit(visit, root, root_context);
}

} // namespace libstone::firestone::synth::attributes
#endif // FIRESTONE_LIBSYNTH_ATTRIBUTE_GRAMMAR_HPP
