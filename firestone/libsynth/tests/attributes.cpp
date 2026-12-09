#include "AttributeGrammar.hpp"

#include <cstddef>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::attributes;

namespace {
struct Node {
    int value;
    std::vector<Node> children;
};
} // namespace

int main() {
    const Node root{1, {Node{2, {}}, Node{3, {}}}};
    auto children = [](const Node& node) { return node.children; };
    auto inherit = [](const Node&, int parent, std::size_t,
                      std::span<const int> left) {
        return parent + (left.empty() ? 0 : left.back());
    };
    auto synthesize = [](const Node& node, int inherited,
                         std::span<const int> descendants) {
        int result = inherited + node.value;
        for (const auto value : descendants) result += value;
        return result;
    };

    const auto evaluated = evaluate<Node, int, int>(root, 0, children, inherit,
                                                     synthesize,
                                                     Budget::bounded(20, 20, 8, 20, 0));
    if (evaluated.status != SearchStatus::Found || !evaluated.candidate ||
        *evaluated.candidate != 6) return 1;

    const auto limited = evaluate<Node, int, int>(root, 0, children, inherit,
                                                   synthesize,
                                                   Budget::bounded(0, 0, 0, 0, 0));
    return limited.status == SearchStatus::Limit ? 0 : 2;
}
