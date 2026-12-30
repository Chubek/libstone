#pragma once
#include "../../SDK/Plugin.hpp"
#include <memory>

namespace Henpeck::proofgen {

// Use a registered ChickenML, CCAMR, Xtl or other Henpeck prover as a synthesis
// verifier. Its certificate is still only a proposal to the synthesis checker.
inline Firestone::proof::Tactic extension_verifier(
    std::shared_ptr<const sdk::Registry> registry, std::string name) {
    namespace fp = Firestone::proof;
    fp::require(registry && registry->contains(name, sdk::Role::Prover),
                "ProofGen extension verifier requires a registered prover");
    return [registry = std::move(registry), name = std::move(name)](
               const fp::Theory& theory, const fp::Judgment& goal,
               const fp::Policy& policy, fp::Limits limits) -> std::optional<fp::Certificate> {
        auto reply = registry->prove(name, theory, goal, policy, limits);
        if (reply) return std::move(reply.certificate);
        const auto& diagnostic = reply.check.diagnostic;
        if (diagnostic.status == fp::Status::Unknown) return {};
        throw fp::Error(diagnostic.message, diagnostic.status);
    };
}

}
