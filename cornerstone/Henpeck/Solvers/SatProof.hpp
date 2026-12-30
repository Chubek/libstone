#pragma once
#include "Sat.hpp"

namespace henpeck::solvers::sat {

// Keep the exact encodings reconstructed by the existing LibProof rules.
inline std::optional<fp::CNF> generate_rup(const fp::Judgment& judgment, fp::Budget& budget) {
    const auto encoding = fp::encode_refutation(judgment, budget);
    return refute(encoding.clauses, encoding.variables.size(), budget);
}

inline std::optional<fp::CNF> generate_bitblast(const fp::Judgment& judgment, fp::Budget& budget) {
    const auto encoding = fp::BitBlaster(budget).encode(judgment);
    return refute(encoding.clauses, encoding.variables, budget);
}

inline fp::Tactic bv_decide() {
    return [](const fp::Theory& theory, const fp::Judgment& judgment, const fp::Policy& policy,
              fp::Limits limits) -> std::optional<fp::Certificate> {
        fp::Budget budget(limits);
        theory.validate(judgment, budget);
        auto proof = sat::generate_bitblast(judgment, budget);
        if (!proof) return {};
        auto certificate = fp::certificate(theory, {{fp::Rule::BitBlastRUP, {},
            fp::certificate_terms(judgment), {}, std::move(*proof)}}, 0, judgment, limits);
        if (!fp::Kernel().check(theory, certificate, policy, limits)) return {};
        return certificate;
    };
}
} // namespace henpeck::solvers::sat
