#pragma once
#include <shiba30/sdk.hpp>
#include <set>

namespace shiba30 {

// Compare the syntax reachable from two IDs. Source positions and node IDs
// are intentionally ignored; kind, text, child order and arity are not.
// CST comparison includes token spelling and trivia. Repeated node pairs
// are compared once; this compares neither node identity nor tree validity.
// Invalid node IDs throw as in translation::get.
inline bool syntactically_equal(translation left, sh_id a, translation right, sh_id b,
                                sh_tree tree = SH_AST) {
    std::vector<std::pair<sh_id, sh_id>> pending{{a, b}};
    std::set<std::pair<sh_id, sh_id>> seen{{a, b}};
    while (!pending.empty()) {
        auto [x, y] = pending.back();
        pending.pop_back();
        auto lhs = left.get(x, tree);
        auto rhs = right.get(y, tree);
        if (lhs.kind != rhs.kind || lhs.text != rhs.text ||
            lhs.children.size() != rhs.children.size()) return false;
        for (size_t i = lhs.children.size(); i > 0; --i) {
            auto pair = std::pair{lhs.children[i - 1], rhs.children[i - 1]};
            if (seen.insert(pair).second) pending.push_back(pair);
        }
    }
    return true;
}

} // namespace shiba30
