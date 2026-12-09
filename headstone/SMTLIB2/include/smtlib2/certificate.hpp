#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace smtlib2 {

/// @implstring A bounded, self-contained propositional refutation format.
/// Clauses are disjunctions of nonzero signed variable IDs. A certificate is
/// a preorder binary decision tree: 0 is a conflicting leaf, a positive ID
/// branches false then true. A leaf is valid only if an input clause is false
/// under its path. The checker below is independent of the SAT search and
/// checks the *caller-supplied* CNF, not a CNF embedded in the certificate.
/// This certifies the supplied CNF only; callers must separately establish
/// that any translation from source terms preserves satisfiability. Empty
/// clauses are allowed; tautologies and duplicate literals are harmless.
/// solver.hpp's certificate_ex is an additive, more efficient generator whose
/// every emitted refutation is re-checked by this independent checker before
/// being exposed (improved D7 availability); a missing, exhausted, truncated,
/// or failing certificate is never returned as a proof.
struct UnsatCertificate {
    std::vector<int> preorder;
};

// Transport the exact CNF checked with a refutation. This is not a proof of
// its source translation; a relying consumer must trust or replay that step.
struct CnfRefutation {
    std::size_t variables = 0;
    std::vector<std::vector<int>> clauses;
    UnsatCertificate certificate;
};

// Exhausted checker budget and malformed or false proofs all return false.
// This iterative checker handles hostile IDs, malformed trees and deep paths.
inline bool check_unsat_certificate(std::size_t variables,
                                    const std::vector<std::vector<int>>& clauses,
                                    const UnsatCertificate& certificate,
                                    std::size_t max_work = 10000000) {
    if (variables > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        variables > max_work) return false;
    auto spend = [&]() { if (!max_work) return false; --max_work; return true; };
    auto var = [](int lit) -> std::size_t {
        return lit < 0 ? static_cast<std::size_t>(-static_cast<std::int64_t>(lit))
                       : static_cast<std::size_t>(lit);
    };
    for (const auto& clause : clauses) {
        if (!spend()) return false;
        for (int lit : clause)
            if (!spend() || !lit || var(lit) > variables) return false;
    }
    std::vector<signed char> values(variables + 1, 0);
    struct Frame { std::size_t variable; bool second; };
    std::vector<Frame> stack;
    std::size_t pos = 0;
    for (;;) {
        if (!spend() || pos == certificate.preorder.size()) return false;
        const int node = certificate.preorder[pos++];
        if (node < 0 || static_cast<std::size_t>(node) > variables) return false;
        if (node) {
            if (values[static_cast<std::size_t>(node)] != 0) return false;
            values[static_cast<std::size_t>(node)] = -1;
            stack.push_back({static_cast<std::size_t>(node), false});
            continue;
        }
        bool conflict = false;
        for (const auto& clause : clauses) {
            if (!spend()) return false;
            bool false_clause = true;
            for (int lit : clause) {
                if (!spend()) return false;
                const auto value = values[var(lit)];
                if (!value || (lit > 0 ? value > 0 : value < 0)) {
                    false_clause = false;
                    break;
                }
            }
            if (false_clause) { conflict = true; break; }
        }
        if (!conflict) return false;
        while (!stack.empty() && stack.back().second) {
            if (!spend()) return false;
            values[stack.back().variable] = 0;
            stack.pop_back();
        }
        if (stack.empty()) return pos == certificate.preorder.size();
        stack.back().second = true;
        values[stack.back().variable] = 1;
    }
}

inline bool check_unsat_certificate(const CnfRefutation& proof,
                                    std::size_t max_work = 10000000) {
    return check_unsat_certificate(proof.variables, proof.clauses, proof.certificate, max_work);
}

} // namespace smtlib2
