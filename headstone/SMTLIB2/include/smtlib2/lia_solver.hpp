#pragma once
#include "arithmetic.hpp"
#include "solver.hpp"
#include <cstddef>
#include <vector>

namespace smtlib2 {

/// @implstring Standalone exact, finite-box integer linear arithmetic. A
/// problem is a conjunction of affine constraints over integer variables,
/// with explicit inclusive bounds that are part of the problem semantics.
/// Coefficients and bounds are arbitrary-precision Integers; no real or host
/// floating-point operations are used. The solver is complete for this box
/// when its structural budget suffices, not for unbounded QF_LIA. The Session
/// adapter in ints.hpp extracts a box and passes it to this API. Nonlinear
/// arithmetic, disjunction, reals, quantifiers, and theory combinations are
/// unsupported.
/// An UNSAT certificate enumerates every assignment by listing, in canonical
/// lexicographic order, the index of a constraint it violates. The independent
/// checker reconstructs assignments from the caller's problem, validates each
/// witness and rejects missing, extra, malformed or budget-exhausted proofs.
/// SAT models are independently checked against all bounds and constraints.
/// These mathematical values do not model architectural undefined behavior,
/// unspecified values, or compiler-IR poison; those are distinct concepts.
struct LiaBound { Integer lower, upper; };
enum class LiaRelation { le, eq, ge, ne };
struct LiaConstraint {
    std::vector<Integer> coefficients;
    Integer constant; // sum(coefficients[i] * x[i]) + constant relation 0
    LiaRelation relation = LiaRelation::le;
};
struct LiaProblem {
    std::vector<LiaBound> bounds;
    std::vector<LiaConstraint> constraints;
};
struct LiaCertificate { std::vector<std::size_t> violated; };
struct LiaResult {
    CheckResult status = CheckResult::unknown;
    std::vector<Integer> model;
    LiaCertificate certificate;
};

namespace lia_detail {
// Work is charged for structural checks, each coefficient evaluation, each
// coordinate advance and each certificate element. Integer bit complexity and
// allocations are not bounded; callers should also bound input byte sizes.
inline bool spend(std::size_t& work) { if (!work) return false; --work; return true; }
inline bool valid(const LiaProblem& p, std::size_t& work) {
    for (const auto& bound : p.bounds) {
        if (!spend(work) || bound.upper < bound.lower) return false;
    }
    for (const auto& c : p.constraints) {
        if (!spend(work) || c.coefficients.size() != p.bounds.size()) return false;
        if (c.relation != LiaRelation::le && c.relation != LiaRelation::eq &&
            c.relation != LiaRelation::ge && c.relation != LiaRelation::ne) return false;
    }
    return true;
}
inline bool holds(const LiaConstraint& c, const std::vector<Integer>& model,
                  std::size_t& work, bool& result) {
    Integer value = c.constant;
    for (std::size_t i = 0; i < model.size(); ++i) {
        if (!spend(work)) return false;
        value += c.coefficients[i] * model[i];
    }
    if (!spend(work)) return false;
    switch (c.relation) {
    case LiaRelation::le: result = value <= 0; return true;
    case LiaRelation::eq: result = value == 0; return true;
    case LiaRelation::ge: result = value >= 0; return true;
    case LiaRelation::ne: result = value != 0; return true;
    }
    return false;
}
inline std::vector<Integer> first(const LiaProblem& p) {
    std::vector<Integer> values;
    values.reserve(p.bounds.size());
    for (const auto& bound : p.bounds) values.push_back(bound.lower);
    return values;
}
// Returns 1 on advancement, 0 at the final assignment, -1 on exhaustion.
inline int next(const LiaProblem& p, std::vector<Integer>& values, std::size_t& work) {
    for (std::size_t i = values.size(); i > 0; --i) {
        if (!spend(work)) return -1;
        const auto j = i - 1;
        if (values[j] < p.bounds[j].upper) {
            values[j] += 1;
            return 1;
        }
        values[j] = p.bounds[j].lower;
    }
    return 0;
}
inline bool model_valid(const LiaProblem& p, const std::vector<Integer>& model,
                        std::size_t& work) {
    if (model.size() != p.bounds.size()) return false;
    for (std::size_t i = 0; i < model.size(); ++i)
        if (!spend(work) || model[i] < p.bounds[i].lower || p.bounds[i].upper < model[i])
            return false;
    for (const auto& c : p.constraints) {
        bool value = false;
        if (!holds(c, model, work, value) || !value) return false;
    }
    return true;
}
} // namespace lia_detail

inline bool check_lia_model(const LiaProblem& p, const std::vector<Integer>& model,
                            std::size_t max_work = 1000000) {
    return lia_detail::valid(p, max_work) && lia_detail::model_valid(p, model, max_work);
}

inline bool check_lia_certificate(const LiaProblem& p, const LiaCertificate& proof,
                                  std::size_t max_work = 1000000) {
    if (!lia_detail::valid(p, max_work)) return false;
    auto model = lia_detail::first(p);
    std::size_t position = 0;
    for (;;) {
        if (!lia_detail::spend(max_work) || position == proof.violated.size()) return false;
        const auto index = proof.violated[position++];
        if (index >= p.constraints.size()) return false;
        bool satisfied = true;
        if (!lia_detail::holds(p.constraints[index], model, max_work, satisfied) || satisfied)
            return false;
        const int advance = lia_detail::next(p, model, max_work);
        if (advance < 0) return false;
        if (!advance) return position == proof.violated.size();
    }
}

inline LiaResult solve_lia(const LiaProblem& p, std::size_t max_work = 1000000) {
    LiaResult result;
    if (!lia_detail::valid(p, max_work)) return result;
    auto model = lia_detail::first(p);
    for (;;) {
        if (!lia_detail::spend(max_work)) return {};
        std::size_t violated = p.constraints.size();
        for (std::size_t i = 0; i < p.constraints.size(); ++i) {
            bool satisfied = false;
            if (!lia_detail::holds(p.constraints[i], model, max_work, satisfied)) return {};
            if (!satisfied) { violated = i; break; }
        }
        if (violated == p.constraints.size()) {
            if (!lia_detail::model_valid(p, model, max_work)) return {};
            result.status = CheckResult::sat;
            result.model = std::move(model);
            return result;
        }
        result.certificate.violated.push_back(violated);
        const int advance = lia_detail::next(p, model, max_work);
        if (advance < 0) return {};
        if (!advance) { result.status = CheckResult::unsat; return result; }
    }
}

} // namespace smtlib2
