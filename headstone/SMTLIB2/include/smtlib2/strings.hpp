#pragma once
// Standalone bounded string-theory fragment. The only non-standard dependency
// is "arithmetic.hpp" (which provides Integer) plus the C++17 standard library.
// This header deliberately does NOT include session.hpp, solver.hpp, or any
// other solver header: it is an opt-in, self-contained decision procedure.
#include "arithmetic.hpp"
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Everything in this header lives in the unique namespace smtlib2::strings so
// it cannot collide with the other standalone theory solvers (which are owned
// by different workers). The result enum is owned here, not borrowed from
// solver.hpp / CheckResult.
namespace smtlib2 {
namespace strings {

/// @implstring Bounded word-equation / length fragment over a finite alphabet.
/// THIS IS NOT QF_S AND NOT A FULL STRING-THEORY SOLVER. It decides one
/// precisely delimited problem: given a finite ordered alphabet S (distinct
/// bytes), n string variables, a conjunction of atoms, and a semantic bound L
/// ("max_total_length"), does there exist an assignment of each variable to a
/// string in S* whose TOTAL length (sum of all variable lengths) is <= L that
/// satisfies every atom? The bounded domain D_L = {assignments with total
/// length <= L} is finite, so the problem is decidable by exhaustive
/// enumeration. We make no claim about assignments of total length > L and do
/// not decide the unbounded theory. This is a BOUNDED fragment, NOT full QF_S:
/// regular expressions (str.to_re / str.in_re), str.replace / str.replace_all,
/// str.contains, str.indexof, str.substr, char/int conversions, unbounded word
/// equations, unbounded length reasoning, quantifiers, disjunctions (only a
/// CONJUNCTION of atoms is admitted), and theory combinations are all UNSUPPORTED.
///
/// Atoms (a conjunction only; there is no Boolean structure):
///   * word (dis)equation: concatenation of "terms" on the left equals (or,
///     when disequality is set, does not equal) the concatenation on the right.
///     A term is either a variable (index into 0..n-1) or a literal string
///     whose bytes all lie in S. Empty concatenations denote the empty word.
///   * length constraint: len(variable) REL k for REL in {=, <=, >=, !=} and
///     k a non-negative size_t, evaluated against the concrete string length.
///
/// Decision procedure: enumerate every assignment in D_L in one fixed canonical
/// order (recursively: for variable 0..n-1, choose its length 0..remaining and
/// then each length-`len` string over S in lexicographic order). Each candidate
/// is charged against an explicit work budget.
///   * SAT: a candidate satisfying all atoms, but ONLY returned after the
///     independent model checker re-validates the byte alphabet, the total
///     length bound, and re-evaluates EVERY atom against the returned model.
///   * UNSAT: returned ONLY when the FULL space D_L was enumerated to
///     completion within the work budget with no satisfying candidate. The
///     result carries an exhaustive-enumeration certificate: for every
///     assignment, in canonical order, the index of one atom it violates. The
///     independent certificate checker recomputes the space cardinality with a
///     separate dynamic-programming recurrence (independent of the enumerator),
///     re-enumerates the whole space, and re-evaluates each cited violated atom.
///     Missing, extra, misordered, or non-violated entries are rejected.
///   * UNKNOWN (never sat/unsat): when the work budget is exhausted before the
///     enumeration completes (an INCOMPLETE search), when max_total_length
///     exceeds the hard enumeration cap, when a construct is outside the
///     fragment (invalid/unsupported problem), or when our own result fails its
///     independent checker. `StringsUnknownReason` records why. An incomplete
///     or exhausted search is NEVER reported as UNSAT.
///
/// Unknown is kept distinct from input errors by the reason field: malformed
/// structural inputs (empty/duplicate alphabet, out-of-range variable index,
/// literal byte outside the alphabet, too many variables) yield reason
/// invalid_problem; a caller that saw an unsupported operation (regex, replace,
/// contains, ...) sets StringProblem::has_unsupported_construct and gets reason
/// unsupported_construct. Neither is ever a sat/unsat decision.
///
/// Hard bounds (honest, checkable limits, not claims of completeness):
///   * max_total_length <= kStringsMaxTotalLength (48), else bound_exceeded;
///   * num_variables <= kStringsMaxVariables (64), else invalid_problem (this
///     also bounds enumerator recursion depth so the stack cannot overflow);
///   * the finite domain |D_L| and the per-candidate work are bounded by the
///     caller's max_work budget; oversized spaces return unknown, never a
///     fabricated result.
/// All functions are inline, all state is per-call (no global mutable state),
/// and results are deterministic. Concrete string values here are mathematical
/// words over bytes; they do not model architectural undefined behavior,
/// unspecified values, or IR poison.

// Result of a bounded string decision. `unknown` is the safe default and is
// always accompanied by a reason; it is never a fabricated sat/unsat.
enum class StringsStatus { sat, unsat, unknown };

// Why a query was inconclusive. This keeps `unknown` distinct from errors and
// from a genuine (complete) search that happened to find no model.
enum class StringsUnknownReason {
    none,                 // status is sat or unsat
    incomplete_search,    // work budget exhausted before D_L was fully searched
    bound_exceeded,       // max_total_length exceeds the hard enumeration cap
    invalid_problem,      // malformed/out-of-fragment structure
    unsupported_construct,// a construct outside the decided fragment
    verification_failed   // our own sat/unsat failed its independent checker
};

// A term in a concatenation: a variable or a literal.
struct StringTerm {
    bool is_variable = false;
    std::size_t variable = 0; // valid iff is_variable, must be < num_variables
    std::string literal;      // valid iff !is_variable, bytes must lie in alphabet
};

// A word (dis)equation: concat(left) == concat(right), or != when disequality.
struct WordConstraint {
    std::vector<StringTerm> left;
    std::vector<StringTerm> right;
    bool disequality = false;
};

enum class LengthRelation { eq, le, ge, ne };

// len(variable) REL value.
struct LengthConstraint {
    std::size_t variable = 0; // must be < num_variables
    LengthRelation relation = LengthRelation::eq;
    std::size_t value = 0;
};

enum class StringAtomKind { word, length };

struct StringAtom {
    StringAtomKind kind = StringAtomKind::word;
    WordConstraint word;      // valid iff kind == word
    LengthConstraint length;  // valid iff kind == length
};

struct StringProblem {
    std::string alphabet;             // finite, ordered, distinct bytes; non-empty
    std::size_t num_variables = 0;    // number of string variables
    std::size_t max_total_length = 0; // semantic bound L on sum of lengths
    std::vector<StringAtom> atoms;    // conjunction
    // Set by a caller whose original assertion contained an operation outside
    // this fragment (regex, replace, contains, ...). When true, solve returns
    // unknown / unsupported_construct and both checkers refuse the problem.
    bool has_unsupported_construct = false;
};

// A satisfying model: one concrete string per variable.
using StringsModel = std::vector<std::string>;

// Exhaustive-enumeration certificate. violated[k] is the index of an atom that
// the k-th assignment (in canonical order) does not satisfy.
struct StringsCertificate {
    std::vector<std::size_t> violated;
};

struct StringsResult {
    StringsStatus status = StringsStatus::unknown;
    StringsUnknownReason reason = StringsUnknownReason::none;
    StringsModel model;             // populated iff status == sat
    StringsCertificate certificate; // populated iff status == unsat
};

// Hard cap on max_total_length. Above it we refuse to enumerate and return
// unknown (bound_exceeded) instead of risking an incomplete search reported as
// unsat. 48 is generous for a bounded fragment and keeps m^L tractable.
inline constexpr std::size_t kStringsMaxTotalLength = 48;

// Hard cap on the number of string variables. The enumerator recurses once per
// variable, so this both bounds recursion depth (no stack overflow) and keeps
// the assignment vector small. Over the cap the problem is invalid_problem.
inline constexpr std::size_t kStringsMaxVariables = 64;

namespace strings_detail {

enum class EnumResult { completed, stopped, exhausted };

// Charge one unit of work. Returns false iff the budget is already exhausted.
inline bool spend(std::size_t& work) {
    if (!work) return false;
    --work;
    return true;
}

// Structural validation. Malformed / out-of-fragment problems are not decided.
inline bool valid(const StringProblem& p, std::size_t& work) {
    if (p.has_unsupported_construct) return false; // out-of-fragment operation
    if (p.alphabet.empty()) return false;
    if (p.num_variables > kStringsMaxVariables) return false; // bounds recursion
    for (std::size_t i = 0; i < p.alphabet.size(); ++i) {
        if (!spend(work)) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (p.alphabet[i] == p.alphabet[j]) return false; // distinct bytes
    }
    for (const auto& atom : p.atoms) {
        if (!spend(work)) return false;
        if (atom.kind == StringAtomKind::word) {
            const std::vector<StringTerm>* sides[2] = {&atom.word.left, &atom.word.right};
            for (const auto* side : sides) {
                for (const auto& term : *side) {
                    if (!spend(work)) return false;
                    if (term.is_variable) {
                        if (term.variable >= p.num_variables) return false;
                    } else {
                        for (char c : term.literal) {
                            if (!spend(work)) return false;
                            if (p.alphabet.find(c) == std::string::npos) return false;
                        }
                    }
                }
            }
        } else if (atom.kind == StringAtomKind::length) {
            if (atom.length.variable >= p.num_variables) return false;
            switch (atom.length.relation) {
            case LengthRelation::eq: case LengthRelation::le:
            case LengthRelation::ge: case LengthRelation::ne: break;
            default: return false;
            }
        } else {
            return false; // unknown atom kind
        }
    }
    return true;
}

// Build the concrete concatenation of one side of a word equation.
inline bool build_side(const std::vector<StringTerm>& side, const StringsModel& model,
                       std::size_t& work, std::string& out) {
    out.clear();
    for (const auto& term : side) {
        if (!spend(work)) return false;
        if (term.is_variable) {
            const std::string& s = model[term.variable];
            for (char c : s) {
                if (!spend(work)) return false;
                out.push_back(c);
            }
        } else {
            for (char c : term.literal) {
                if (!spend(work)) return false;
                out.push_back(c);
            }
        }
    }
    return true;
}

// Evaluate one atom against a concrete model. Returns false only on work-budget
// exhaustion (value is then meaningless); otherwise sets `value` to the truth
// of the atom. This is the shared pure evaluator used by both the solver and
// the independent checkers.
inline bool evaluate_atom(const StringAtom& atom, const StringsModel& model,
                          std::size_t& work, bool& value) {
    if (!spend(work)) return false;
    if (atom.kind == StringAtomKind::word) {
        std::string lhs, rhs;
        if (!build_side(atom.word.left, model, work, lhs)) return false;
        if (!build_side(atom.word.right, model, work, rhs)) return false;
        const bool eq = (lhs == rhs);
        value = atom.word.disequality ? !eq : eq;
        return true;
    }
    const std::size_t len = model[atom.length.variable].size();
    switch (atom.length.relation) {
    case LengthRelation::eq: value = (len == atom.length.value); return true;
    case LengthRelation::le: value = (len <= atom.length.value); return true;
    case LengthRelation::ge: value = (len >= atom.length.value); return true;
    case LengthRelation::ne: value = (len != atom.length.value); return true;
    }
    return false;
}

// Recursive canonical enumerator. Charges one work unit per full assignment
// (leaf). `visit` returns false to stop early (e.g. SAT found). `completed`
// means the entire space was enumerated; `exhausted` means the work budget ran
// out mid-search. The visit and evaluator share the same work counter.
template<class Visit>
inline EnumResult enumerate_rec(const StringProblem& p, std::size_t i,
                                std::size_t remaining, StringsModel& assignment,
                                std::size_t& work, Visit& visit) {
    if (i == p.num_variables) {
        if (!spend(work)) return EnumResult::exhausted;
        if (!visit(assignment)) return EnumResult::stopped;
        return EnumResult::completed;
    }
    const std::size_t m = p.alphabet.size();
    for (std::size_t len = 0; len <= remaining; ++len) {
        std::vector<std::size_t> idx(len, 0); // indices into the alphabet
        for (;;) {
            std::string s;
            s.reserve(len);
            for (std::size_t k = 0; k < len; ++k) s.push_back(p.alphabet[idx[k]]);
            assignment[i] = std::move(s);
            const EnumResult r =
                enumerate_rec(p, i + 1, remaining - len, assignment, work, visit);
            if (r == EnumResult::stopped || r == EnumResult::exhausted) return r;
            // Advance the string odometer (idx[0] most significant).
            bool advanced = false;
            for (std::size_t q = len; q > 0; --q) {
                const std::size_t j = q - 1;
                if (idx[j] + 1 < m) { ++idx[j]; advanced = true; break; }
                idx[j] = 0;
            }
            if (!advanced) break; // all length-`len` strings produced
        }
    }
    return EnumResult::completed;
}

template<class Visit>
inline EnumResult enumerate(const StringProblem& p, std::size_t& work, Visit visit) {
    StringsModel assignment(p.num_variables);
    return enumerate_rec(p, 0, p.max_total_length, assignment, work, visit);
}

// Saturation arithmetic for the independent space-size recurrence.
inline std::size_t sat_mul(std::size_t a, std::size_t b, std::size_t cap) {
    if (a == 0 || b == 0) return 0;
    if (a > cap / b) return cap;
    const std::size_t r = a * b;
    return r > cap ? cap : r;
}
inline std::size_t sat_add(std::size_t a, std::size_t b, std::size_t cap) {
    // b <= cap is guaranteed by callers (all terms are sat_mul outputs).
    if (a > cap - b) return cap;
    return a + b;
}

// Independent cardinality of D_L, computed by a dynamic-programming recurrence
// that is structurally distinct from the recursive odometer used to enumerate:
//   f_v(r) = number of ways to assign v variables with total length <= r
//   f_0(r) = 1;  f_{v+1}(r) = sum_{len=0..r} m^len * f_v(r - len)
// Returns f_n(L), saturated at `cap`. Used by the certificate checker to prove
// completeness without trusting the enumerator's own completion signal.
inline std::size_t space_size(std::size_t n, std::size_t m, std::size_t L,
                              std::size_t cap) {
    std::vector<std::size_t> pow_m(L + 1, 1);
    for (std::size_t len = 1; len <= L; ++len)
        pow_m[len] = sat_mul(pow_m[len - 1], m, cap);
    std::vector<std::size_t> f(L + 1, 1); // v = 0: one (empty) assignment
    for (std::size_t v = 0; v < n; ++v) {
        std::vector<std::size_t> g(L + 1, 0);
        for (std::size_t r = 0; r <= L; ++r) {
            std::size_t s = 0;
            for (std::size_t len = 0; len <= r; ++len)
                s = sat_add(s, sat_mul(pow_m[len], f[r - len], cap), cap);
            g[r] = s;
        }
        f = std::move(g);
    }
    return f[L];
}

} // namespace strings_detail

// Independent model checker. Re-validates that the model has exactly n strings,
// all bytes lie in the alphabet, the total length is within the semantic bound,
// and re-evaluates EVERY atom. It never calls solve_strings and never trusts a
// solver claim. Returns false on any failure or work-budget exhaustion.
inline bool check_strings_model(const StringProblem& p, const StringsModel& model,
                                std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    if (!strings_detail::valid(p, work)) return false;
    if (p.max_total_length > kStringsMaxTotalLength) return false;
    if (model.size() != p.num_variables) return false;
    std::size_t total = 0;
    for (const auto& s : model) {
        for (char c : s) {
            if (!strings_detail::spend(work)) return false;
            if (p.alphabet.find(c) == std::string::npos) return false;
        }
        if (s.size() > p.max_total_length ||
            total > p.max_total_length - s.size()) return false;
        total += s.size();
    }
    for (const auto& atom : p.atoms) {
        bool value = false;
        if (!strings_detail::evaluate_atom(atom, model, work, value)) return false;
        if (!value) return false;
    }
    return true;
}

// Independent certificate checker. Recomputes |D_L| via the DP recurrence,
// requires the certificate to have exactly that many entries, re-enumerates the
// whole space, and for each assignment verifies that the cited atom index is
// valid and that that atom is genuinely violated. Completeness is established
// independently of the enumerator's own "done" signal. Never calls
// solve_strings; returns false on any discrepancy or work-budget exhaustion.
inline bool check_strings_certificate(const StringProblem& p,
                                      const StringsCertificate& cert,
                                      std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    if (!strings_detail::valid(p, work)) return false;
    if (p.max_total_length > kStringsMaxTotalLength) return false;
    const std::size_t N = strings_detail::space_size(
        p.num_variables, p.alphabet.size(), p.max_total_length, max_work);
    if (N >= max_work) return false;            // too large to verify completely
    if (cert.violated.size() != N) return false; // independent completeness check
    std::size_t index = 0;
    bool ok = true;
    const strings_detail::EnumResult er = strings_detail::enumerate(
        p, work, [&](const StringsModel& a) -> bool {
            if (index >= cert.violated.size()) { ok = false; return false; }
            const std::size_t bad = cert.violated[index++];
            if (bad >= p.atoms.size()) { ok = false; return false; }
            bool value = false;
            if (!strings_detail::evaluate_atom(p.atoms[bad], a, work, value)) {
                ok = false; return false;
            }
            if (value) { ok = false; return false; } // cited atom must NOT hold
            return true;
        });
    if (er == strings_detail::EnumResult::exhausted) return false;
    if (er == strings_detail::EnumResult::stopped) return ok;
    return ok && index == cert.violated.size();
}

// Decide the bounded problem. sat/unsat are returned ONLY after passing the
// corresponding independent checker with a fresh work budget; every other path
// returns unknown with an explicit reason. An incomplete/enumeration-exhausted
// search is NEVER reported as unsat.
inline StringsResult solve_strings(const StringProblem& p,
                                   std::size_t max_work = 1000000) {
    StringsResult result;
    std::size_t work = max_work;
    if (p.has_unsupported_construct) {
        result.reason = StringsUnknownReason::unsupported_construct;
        return result;
    }
    if (!strings_detail::valid(p, work)) {
        result.reason = StringsUnknownReason::invalid_problem;
        return result;
    }
    if (p.max_total_length > kStringsMaxTotalLength) {
        result.reason = StringsUnknownReason::bound_exceeded;
        return result;
    }

    StringsModel model;
    StringsCertificate cert;
    bool sat_found = false;
    bool budget_failed = false;
    const strings_detail::EnumResult er = strings_detail::enumerate(
        p, work, [&](const StringsModel& a) -> bool {
            std::size_t first_bad = p.atoms.size();
            for (std::size_t i = 0; i < p.atoms.size(); ++i) {
                bool value = false;
                if (!strings_detail::evaluate_atom(p.atoms[i], a, work, value)) {
                    budget_failed = true;
                    return false;
                }
                if (!value) { first_bad = i; break; }
            }
            if (first_bad == p.atoms.size()) { // every atom satisfied
                sat_found = true;
                model = a;
                return false; // stop early
            }
            cert.violated.push_back(first_bad);
            return true; // keep enumerating to build the full certificate
        });

    if (budget_failed || er == strings_detail::EnumResult::exhausted) {
        result.reason = StringsUnknownReason::incomplete_search;
        return result;
    }
    if (sat_found) {
        if (!check_strings_model(p, model, max_work)) {
            result.reason = StringsUnknownReason::verification_failed;
            return result;
        }
        result.status = StringsStatus::sat;
        result.model = std::move(model);
        return result;
    }
    // er == completed: the FULL space D_L was searched with no model.
    if (!check_strings_certificate(p, cert, max_work)) {
        result.reason = StringsUnknownReason::verification_failed;
        return result;
    }
    result.status = StringsStatus::unsat;
    result.certificate = std::move(cert);
    return result;
}

} // namespace strings
} // namespace smtlib2
