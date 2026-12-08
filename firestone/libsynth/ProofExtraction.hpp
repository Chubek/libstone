#ifndef FIRESTONE_LIBSYNTH_PROOF_EXTRACTION_HPP
#define FIRESTONE_LIBSYNTH_PROOF_EXTRACTION_HPP
#include "HoleTypes.hpp"
#include <map>

namespace libstone::firestone::synth {

struct DerivationProof {
    HoleId hole;
    std::size_t production;
    std::vector<std::shared_ptr<const DerivationProof>> premises;
};
using Proof = std::shared_ptr<const DerivationProof>;

inline Proof extract_derivation(const Grammar& g, HoleId root, const Term& t) {
    (void)g.hole(root);
    if (!t || !well_typed(t, g.signature())) return {};
    std::unordered_map<const Expr*, std::map<HoleId, Proof>> memo;
    auto visit = [&](auto&& recurse, HoleId h, const Term& term) -> Proof {
        auto& table = memo[term.get()];
        if (auto it = table.find(h); it != table.end()) return it->second;
        auto& hole = g.hole(h);
        if (hole.sort == term->sort()) {
            for (std::size_t i = 0; i < hole.rules.size(); ++i) {
                const auto& rule = hole.rules[i];
                if (!detail::production_matches(rule, term)) continue;
                DerivationProof p{h, i, {}};
                for (std::size_t j = 0; j < rule.operands.size(); ++j) {
                    auto child = recurse(recurse, rule.operands[j], term->args()[j]);
                    if (!child) break;
                    p.premises.push_back(std::move(child));
                }
                if (p.premises.size() == rule.operands.size())
                    return table.emplace(h, std::make_shared<const DerivationProof>(std::move(p))).first->second;
            }
        }
        table.emplace(h, nullptr);
        return {};
    };
    return visit(visit, root, t);
}

// Replay untrusted proof indices using the actual supplied grammar and term.
// This proves grammar membership, not semantic equivalence or totality.
inline bool check_derivation(const Grammar& g, HoleId root, const Term& t, const Proof& p) {
    if (root >= g.holes().size() || !well_typed(t, g.signature())) return false;
    auto check = [&](auto&& recurse, HoleId h, const Term& term, const Proof& proof) -> bool {
        if (!proof || proof->hole != h || term->sort() != g.hole(h).sort) return false;
        const auto& rules = g.hole(h).rules;
        if (proof->production >= rules.size()) return false;
        const auto& r = rules[proof->production];
        if (!detail::production_matches(r, term) || proof->premises.size() != r.operands.size())
            return false;
        for (std::size_t i = 0; i < r.operands.size(); ++i)
            if (!recurse(recurse, r.operands[i], term->args()[i], proof->premises[i])) return false;
        return true;
    };
    return check(check, root, t, p);
}
} // namespace libstone::firestone::synth
#endif
