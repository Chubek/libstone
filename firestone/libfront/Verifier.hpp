#pragma once
#include "ASTVerifier.hpp"
#include "Elaborator.hpp"
#include "LifetimeAssessor.hpp"
#include "OwnershipAssessor.hpp"

namespace firestone::front {
struct Report {
    Program program;
    TypeEnv types;
    Diagnostics errors;
    bool ok() const { return errors.empty(); }
};
inline Report verify(const Node &root, Limits limits = {}) {
    Report r;
    r.errors = verify_ast(root, core_contract(), limits);
    if (!r.ok())
        return r;
    r.program = bind(root, limits);
    if (!r.program.errors.empty()) {
        r.errors = r.program.errors;
        return r;
    }
    auto inferred = infer(r.program);
    r.types = std::move(inferred.types);
    r.errors = std::move(inferred.errors);
    for (auto &pass : {check_moves, check_borrows}) {
        auto errors = pass(r.program);
        r.errors.insert(r.errors.end(), errors.begin(), errors.end());
    }
    return r;
}
} // namespace firestone::front
