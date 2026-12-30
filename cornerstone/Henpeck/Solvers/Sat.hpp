#pragma once
#include <libproof/LibProof.hpp>
#include <smtlib2/solver.hpp>
#include <type_traits>

namespace henpeck::solvers::sat {
namespace fp = Firestone::proof;

enum class Verdict { Satisfiable, Unsatisfiable, ResourceLimit, Invalid };
using Statistics = smtlib2::CnfCdclStatistics;
struct Result {
    Verdict verdict = Verdict::Invalid;
    // Index zero is unused. Every declared variable has a 1/-1 assignment.
    std::vector<std::int8_t> model;
    fp::CNF additions;
    Statistics stats;
    std::string diagnostic;
};

inline void check_payload(const fp::CNF& formula, fp::Budget& budget) {
    fp::bounded(formula.size() <= budget.limits().nodes, "SAT clause count limit");
    auto literals_left = budget.limits().bytes / sizeof(fp::Literal);
    for (const auto& row : formula) {
        budget.tick();
        fp::bounded(row.size() <= literals_left, "SAT certificate literal limit");
        literals_left -= row.size();
    }
}

namespace detail {
inline void check_formula(const fp::CNF& formula, std::size_t variables, fp::Budget& budget) {
    check_payload(formula, budget);
    for (const auto& row : formula) {
        budget.tick(row.size());
        for (auto lit : row) fp::require(fp::variable(lit) <= variables, "SAT variable out of range");
    }
}
} // namespace detail

inline bool verify_model_with_budget(const fp::CNF& formula, std::size_t variables,
                                     const std::vector<std::int8_t>& model, fp::Budget& budget) {
    fp::bounded(variables <= budget.limits().nodes, "SAT dimensions");
    check_payload(formula, budget);
    if (model.empty() || model.size() - 1 != variables || model[0] != 0) return false;
    for (std::size_t v = 1; v < model.size(); ++v) {
        budget.tick();
        if (model[v] != 1 && model[v] != -1) return false;
    }
    bool valid = true;
    for (const auto& row : formula) {
        budget.tick(row.size());
        bool satisfied = false;
        for (auto lit : row) {
            const auto v = fp::variable(lit);
            fp::require(v <= variables, "SAT variable out of range");
            if (model[v] == (lit > 0 ? 1 : -1)) satisfied = true;
        }
        if (!satisfied) valid = false;
    }
    return valid;
}

inline bool verify_model(const fp::CNF& formula, std::size_t variables,
                         const std::vector<std::int8_t>& model, fp::Limits limits = {}) {
    try { fp::Budget budget(limits); return verify_model_with_budget(formula, variables, model, budget); }
    catch (const fp::Error&) { return false; }
}

inline bool verify_refutation_with_budget(const fp::CNF& formula, std::size_t variables,
                                          const fp::CNF& additions, fp::Budget& budget) {
    fp::bounded(variables <= budget.limits().nodes, "SAT dimensions");
    check_payload(additions, budget);
    // Validate every original literal even if replay can stop at an early
    // conflict. The checker receives the original input, never a backend CNF.
    detail::check_formula(formula, variables, budget);
    return fp::verify_rup_encoding(formula, variables, additions, budget);
}

inline bool verify_refutation(const fp::CNF& formula, std::size_t variables,
                              const fp::CNF& additions, fp::Limits limits = {}) {
    try { fp::Budget budget(limits); return verify_refutation_with_budget(formula, variables, additions, budget); }
    catch (const fp::Error&) { return false; }
}

namespace detail {
inline void check_dimensions(const fp::CNF& formula, std::size_t variables, const fp::Limits& limits) {
    // Account for per-variable watch lists, marks, assignments, trail, levels
    // and reasons before asking SMTLIB2 to allocate its search state.
    constexpr auto bytes_per_variable = 2 * sizeof(std::vector<std::size_t>) +
        4 * sizeof(std::size_t) + 2 * sizeof(int) + 2 * sizeof(char);
    fp::bounded(variables <= limits.nodes && formula.size() <= limits.nodes &&
                variables < static_cast<std::size_t>(std::numeric_limits<fp::Literal>::max()) &&
                variables < static_cast<std::size_t>(std::numeric_limits<int>::max()) &&
                variables <= limits.bytes / bytes_per_variable, "SAT dimensions");
}

// LibProof uses int32_t and SMTLIB2 uses int. This is a no-op on the
// usual ABI, and converts clause vectors only when their element types differ.
inline const smtlib2::CnfClauses& backend_input(const smtlib2::CnfClauses& rows) { return rows; }

template<class Rows>
smtlib2::CnfClauses backend_input(const Rows& rows) {
    static_assert(std::numeric_limits<int>::digits >= std::numeric_limits<fp::Literal>::digits,
                  "SMTLIB2 must represent LibProof literals");
    smtlib2::CnfClauses converted;
    converted.reserve(rows.size());
    for (const auto& row : rows) converted.emplace_back(row.begin(), row.end());
    return converted;
}

template<class To, class From>
To take_rows(From&& rows) {
    if constexpr (std::is_same_v<To, From>) {
        return std::move(rows);
    } else {
        To converted;
        converted.reserve(rows.size());
        for (const auto& row : rows) converted.emplace_back(row.begin(), row.end());
        return converted;
    }
}

inline Result run(const fp::CNF& formula, std::size_t variables, fp::Budget& budget) {
    Result result;
    const auto start = budget.used();
    try {
        const auto& limits = budget.limits();
        check_dimensions(formula, variables, limits);
        auto backend = smtlib2::solve_cnf_cdcl(backend_input(formula), variables,
            {limits.steps - budget.used(), limits.nodes, limits.nodes,
             limits.bytes / sizeof(fp::Literal), limits.depth});
        result.stats = backend.stats;
        budget.tick(backend.stats.steps);
        switch (backend.status) {
        case smtlib2::CnfCdclStatus::sat:
            result.model.assign(backend.model.begin(), backend.model.end());
            fp::require(verify_model_with_budget(formula, variables, result.model, budget),
                        "independent SAT replay rejected model");
            result.verdict = Verdict::Satisfiable;
            break;
        case smtlib2::CnfCdclStatus::unsat:
            result.additions = take_rows<fp::CNF>(std::move(backend.additions));
            fp::require(verify_refutation_with_budget(formula, variables, result.additions, budget),
                        "independent SAT replay rejected refutation");
            result.verdict = Verdict::Unsatisfiable;
            break;
        case smtlib2::CnfCdclStatus::resource_limit:
            throw fp::Error("SMTLIB2 SAT search limit", fp::Status::ResourceLimit);
        case smtlib2::CnfCdclStatus::invalid:
            throw fp::Error("SMTLIB2 rejected SAT input or search result");
        }
    } catch (const fp::Error& e) {
        result.verdict = e.status() == fp::Status::ResourceLimit ? Verdict::ResourceLimit : Verdict::Invalid;
        result.diagnostic = e.what();
    } catch (const std::bad_alloc&) {
        result.verdict = Verdict::ResourceLimit;
        result.diagnostic = "SAT allocation failed";
    }
    if (result.verdict != Verdict::Satisfiable) result.model.clear();
    if (result.verdict != Verdict::Unsatisfiable) result.additions.clear();
    result.stats.steps = budget.used() - start;
    return result;
}

inline std::optional<fp::CNF> refutation(Result result) {
    if (result.verdict == Verdict::Unsatisfiable) return std::move(result.additions);
    if (result.verdict == Verdict::Satisfiable) return {};
    throw fp::Error(result.diagnostic,
                    result.verdict == Verdict::ResourceLimit ? fp::Status::ResourceLimit : fp::Status::Error);
}
} // namespace detail

inline Result solve(const fp::CNF& formula, std::size_t variables, fp::Limits limits = {}) {
    fp::Budget budget(limits);
    return detail::run(formula, variables, budget);
}

inline std::optional<fp::CNF> refute(const fp::CNF& formula, std::size_t variables, fp::Budget& budget) {
    return detail::refutation(detail::run(formula, variables, budget));
}

class Solver {
    fp::Budget budget_;
    std::size_t variables_;
    fp::CNF original_;
    bool used_ = false;

    void validate(const fp::CNF& formula) {
        detail::check_dimensions(formula, variables_, budget_.limits());
        detail::check_formula(formula, variables_, budget_);
    }

public:
    Solver(const fp::CNF& formula, std::size_t variables, fp::Limits limits = {})
        : budget_(limits), variables_(variables) {
        validate(formula);
        original_ = formula;
    }
    Solver(fp::CNF&& formula, std::size_t variables, fp::Limits limits = {})
        : budget_(limits), variables_(variables) {
        validate(formula);
        original_ = std::move(formula);
    }

    Result solve() {
        fp::require(!used_, "SAT session already consumed");
        used_ = true;
        auto result = detail::run(original_, variables_, budget_);
        result.stats.steps = budget_.used();
        return result;
    }
};
} // namespace henpeck::solvers::sat
