#pragma once
#include <shiba30/sdk.hpp>

namespace shiba30 {

// An axiom is a user-supplied predicate on a node of the selected tree.
// Predicates run in registration order for every reachable node in preorder.
// Predicates must not modify the tree or the axiom registry during a check.
struct axiom {
    string name;
    std::function<bool(sh_id, const node&)> holds;
};

struct axiom_violation {
    string name;
    sh_id id = SH_NONE;
};

class axiomatics {
    std::vector<axiom> rules_;
public:
    axiomatics& add(axiom rule) {
        if (rule.name.empty()) throw error("empty axiom name");
        if (!rule.holds) throw error("empty axiom predicate");
        rules_.push_back(std::move(rule));
        return *this;
    }

    const std::vector<axiom>& rules() const noexcept { return rules_; }

    std::vector<axiom_violation> check(translation t, sh_tree tree = SH_AST) const {
        std::vector<axiom_violation> violations;
        t.walk([&](sh_id id, const node& n, size_t) {
            for (const auto& rule : rules_)
                if (!rule.holds(id, n)) violations.push_back({rule.name, id});
        }, tree);
        return violations;
    }
};

} // namespace shiba30
