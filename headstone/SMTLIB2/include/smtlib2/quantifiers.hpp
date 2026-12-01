#pragma once
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Chubak Bidpaa <chubakbidpaa@riseup.net>
//
// Standalone, opt-in quantified fragment. This header is NOT included by
// smtlib2.hpp / theory.hpp and is NOT wired into Session. It depends ONLY on
// "arithmetic.hpp" (for Integer) and the C++17 standard library. It is
// header-only (all free functions are inline, no global mutable state) and
// deterministic. Public names live in the unique namespace smtlib2::quant and
// the result enum quant::Status is owned here (CheckResult is NOT used).
#include "arithmetic.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace smtlib2 {
namespace quant {

/// @implstring Bounded, SOUND ground instantiation for one small quantified
/// fragment. This is a standalone facility: it defines its own Status enum in
/// the unique namespace smtlib2::quant, touches no Session/solver state, holds
/// no global mutable state, and does NOT claim SMT-LIB 2.6 conformance. Every
/// free function is inline (ODR-safe) and results are deterministic.
///
/// DECIDED FRAGMENT (the only inputs that can produce sat / unsat):
///   A Problem is a conjunction of Assertions over ONE explicit, finite, fully
///   enumerated `domain` of distinct Integer values. Each Assertion is either
///     - GROUND (no bound variables), or
///     - UNIVERSAL (Quantifier::forall) with bound variables `vars`, each
///       ranging over EXACTLY `domain`, wrapping a quantifier-free CNF `body`.
///   The CNF atoms are only:
///     - `eq`: structural equality of two Terms, and
///     - `pred`: a free (uninterpreted) predicate applied to Terms.
///   A Term is a bound variable or a domain constant (an Integer). After a
///   bound variable is instantiated it becomes a domain constant, so every
///   ground equality is decided by exact Integer equality, and every ground
///   predicate application P(d0,...) is an independent Boolean atom. A Model
///   assigns a Bool to each such ground predicate atom (a finite Herbrand
///   interpretation; an unlisted atom defaults to false).
///   Over a FINITE domain, forall x. phi(x) == AND_{d in domain} phi[d/x].
///   This conjunction of FINITELY many ground instances is the formula itself.
///
/// PROCEDURE:
///   1. Structural validation (malformed problems throw std::invalid_argument,
///      an ERROR distinct from `unknown`).
///   2. Existential / mixed-quantifier problems leave the decided fragment and
///      return `unknown`. Nested or alternating quantifiers are inexpressible.
///   3. COMPLETE instantiation: within_budget prechecks that ALL domain tuples
///      fit in max_instances; instantiate then generates EVERY tuple of the
///      finite domain (charged against max_work). Only after this succeeds is
///      the instantiation COMPLETE (Result.instantiation_complete == true).
///   4. Ground instances reduce to a propositional CNF over the finite set of
///      distinct ground predicate atoms (structural equalities decided
///      outright). An exhaustive odometer enumerates all 2^m assignments to
///      those atoms, charged against max_work.
///
/// SOUNDNESS BOUNDARY (bounded instantiation -- READ CAREFULLY):
///   * `sat` is returned ONLY with a Model that check_model() INDEPENDENTLY
///     verifies satisfies EVERY ground instance over the FULL domain (it
///     re-instantiates all universal assertions from the source Problem and
///     evaluates each ground literal directly; it does NOT use the solver's
///     reduced-CNF search). Because the domain is finite AND fully enumerated,
///     the ground instances ARE the quantified formula, so this Model proves
///     the UNIVERSAL formula satisfiable. We NEVER return sat from a partial /
///     incomplete instantiation: incomplete instantiation returns `unknown`.
///   * `unsat` is returned ONLY with COMPLETE finite-domain exhaustion:
///       (a) within_budget passed (all tuples count fits max_instances),
///       (b) instantiate generated ALL tuples (max_work NOT exhausted),
///       (c) the ground odometer examined ALL 2^m assignments (max_work NOT
///           exhausted) and every assignment falsified some ground clause, AND
///       (d) check_quant_style certificate checker (check_certificate)
///           independently re-derives the complete instantiation + reduced CNF
///           and confirms every assignment's recorded refutation.
///     Complete instantiation is equivalent to the formula, so its
///     unsatisfiability proves the formula unsatisfiable.
///   * INCOMPLETE / BOUNDED-OUT instantiation or ground search NEVER yields
///     `unsat` (nOR `sat`): it returns `unknown`. Resource exhaustion is
///     inconclusive, never a refutation -- an UNSAT subset of instances is
///     NOT used to fabricate unsat. "Beyond the bound -> unknown."
///
/// WHAT RETURNS `unknown` (inconclusive, NOT an error):
///   - existential or mixed-quantifier problems;
///   - instantiation budget exceeded (max_instances) => incomplete
///     instantiation (this is the "incomplete instantiation -> unknown, never
///     unsat" case);
///   - max_work exhausted during instantiation or before the ground odometer
///     completes (incomplete search);
///   - any candidate sat/unsat whose independent model/certificate check
///     fails or cannot complete within its budget.
/// Malformed problems are ERRORS (std::invalid_argument), not `unknown`.
/// Beyond this fragment (other theories, function-valued UF, arithmetic over
/// values, reals, arrays, unbounded/infinite domains, exists, etc.) is
/// unsupported / unknown. Full SMT-LIB 2.6 conformance is NOT claimed.
///
/// LIMITS: max_instances bounds the total ground tuples |domain|^k over all
/// assertions; max_work bounds elementary steps per phase (instantiation,
/// ground odometer, model check, certificate check each get their own bounded
/// budget). Large predicate-atom counts make 2^m effectively unreachable, so
/// the work bound then yields `unknown` rather than a wrong sat/unsat.

enum class Status { sat, unsat, unknown };

// ---- terms -----------------------------------------------------------------
enum class TermKind { variable, constant };
struct Term {
    TermKind kind = TermKind::constant;
    std::string name; // bound-variable name iff kind == variable
    Integer value;    // domain constant iff kind == constant
};
inline Term var(std::string name) {
    return Term{TermKind::variable, std::move(name), Integer{}};
}
inline Term con(Integer value) {
    return Term{TermKind::constant, std::string{}, std::move(value)};
}
inline Term con(long long value) {
    return con(Integer(static_cast<std::int64_t>(value)));
}

// ---- atoms -----------------------------------------------------------------
enum class AtomKind { eq, pred };
struct Atom {
    AtomKind kind = AtomKind::pred;
    std::string name;        // predicate name iff kind == pred
    std::vector<Term> args;  // exactly 2 for eq; any arity for pred
};
inline Atom eq(Term a, Term b) {
    Atom atom;
    atom.kind = AtomKind::eq;
    atom.args.push_back(std::move(a));
    atom.args.push_back(std::move(b));
    return atom;
}
inline Atom pred(std::string name, std::vector<Term> args) {
    Atom atom;
    atom.kind = AtomKind::pred;
    atom.name = std::move(name);
    atom.args = std::move(args);
    return atom;
}

// ---- literals, clauses, assertions ----------------------------------------
struct Literal {
    Atom atom;
    bool positive = true; // false == negated
};
inline Literal pos(Atom atom) { return Literal{std::move(atom), true}; }
inline Literal neg(Atom atom) { return Literal{std::move(atom), false}; }
using Clause = std::vector<Literal>;

enum class Quantifier { forall, exists };
struct Assertion {
    Quantifier quant = Quantifier::forall;
    std::vector<std::string> vars; // each ranges over `domain`
    std::vector<Clause> body;      // quantifier-free CNF
};
struct Problem {
    std::vector<Integer> domain; // explicit, finite, fully enumerated, distinct
    std::vector<Assertion> assertions;
};

// A ground predicate atom, identified by predicate name + resolved Integer
// arguments. Used as a Model key and as a canonical enumeration coordinate.
struct AtomKey {
    std::string name;
    std::vector<Integer> args;
};
inline bool operator<(const AtomKey& a, const AtomKey& b) {
    if (a.name != b.name) return a.name < b.name;
    if (a.args.size() != b.args.size()) return a.args.size() < b.args.size();
    for (std::size_t i = 0; i < a.args.size(); ++i)
        if (a.args[i] != b.args[i]) return a.args[i] < b.args[i];
    return false;
}
inline bool operator==(const AtomKey& a, const AtomKey& b) {
    return a.name == b.name && a.args == b.args;
}

using Model = std::map<AtomKey, bool>;

// UNSAT certificate: for each canonical assignment (odometer order) the index
// of the FIRST ground clause it falsifies. Its length must equal 2^m.
struct Certificate {
    std::vector<std::size_t> violated;
};

struct Config {
    std::size_t max_instances = 100000; // total ground tuples allowed
    std::size_t max_work = 1000000;     // elementary steps PER phase
};

struct Result {
    Status status = Status::unknown;
    Model model;             // meaningful iff status == sat
    Certificate certificate; // meaningful iff status == unsat
    std::string reason;      // human-readable, especially for `unknown`
    std::size_t instances = 0;            // ground tuples complete instantiation needs
    bool instantiation_complete = false;  // finite domain fully enumerated?
};

namespace detail {

// ---- validation (errors, NOT unknown) --------------------------------------
inline void validate(const Problem& p) {
    if (p.domain.empty()) throw std::invalid_argument("quant: empty domain");
    for (std::size_t i = 0; i < p.domain.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
            if (p.domain[i] == p.domain[j])
                throw std::invalid_argument("quant: duplicate domain value");
    for (const auto& a : p.assertions) {
        if (a.quant != Quantifier::forall && a.quant != Quantifier::exists)
            throw std::invalid_argument("quant: invalid quantifier");
        std::set<std::string> bound;
        for (const auto& v : a.vars) {
            if (v.empty()) throw std::invalid_argument("quant: empty variable name");
            if (!bound.insert(v).second)
                throw std::invalid_argument("quant: duplicate bound variable");
        }
        for (const auto& clause : a.body) {
            for (const auto& lit : clause) {
                const auto& atom = lit.atom;
                if (atom.kind == AtomKind::eq) {
                    if (atom.args.size() != 2)
                        throw std::invalid_argument("quant: eq needs 2 args");
                } else if (atom.kind == AtomKind::pred) {
                    if (atom.name.empty())
                        throw std::invalid_argument("quant: empty predicate name");
                } else {
                    throw std::invalid_argument("quant: invalid atom kind");
                }
                for (const auto& t : atom.args) {
                    if (t.kind == TermKind::variable) {
                        if (bound.count(t.name) == 0)
                            throw std::invalid_argument("quant: unbound variable");
                    } else if (t.kind != TermKind::constant) {
                        throw std::invalid_argument("quant: invalid term kind");
                    }
                }
            }
        }
    }
}

inline bool spend(std::size_t& work) {
    if (!work) return false;
    --work;
    return true;
}

inline bool has_existential(const Problem& p) {
    for (const auto& a : p.assertions)
        if (a.quant == Quantifier::exists && !a.vars.empty()) return true;
    return false;
}

// Precheck whether COMPLETE instantiation fits in max_instances, WITHOUT
// generating anything. Computes the total tuple count with clamping so a huge
// |domain|^k cannot overflow. Returns false == incomplete instantiation.
inline bool within_budget(const Problem& p, std::size_t max_instances,
                          std::size_t& total) {
    total = 0;
    const std::size_t D = p.domain.size(); // >= 1 (validated)
    for (const auto& a : p.assertions) {
        std::size_t tuples = 1; // a ground assertion is one tuple
        for (std::size_t i = 0; i < a.vars.size(); ++i) {
            if (tuples > max_instances / D) return false;
            tuples *= D;
            if (tuples > max_instances) return false;
        }
        if (tuples > max_instances - total) return false; // total <= max_instances
        total += tuples;
    }
    return true;
}

// ---- ground ("full") clauses, used by the INDEPENDENT model checker --------
struct FullLiteral {
    bool is_eq = false;
    bool atom_truth = false; // for eq: structural (lhs == rhs)
    AtomKey key;             // for pred
    bool positive = true;
};
using FullClause = std::vector<FullLiteral>;

inline Integer resolve(const Term& t, const std::map<std::string, Integer>& env) {
    return t.kind == TermKind::constant ? t.value : env.at(t.name);
}

inline bool substitute(const Clause& clause,
                       const std::map<std::string, Integer>& env,
                       FullClause& out, std::size_t& work) {
    for (const auto& lit : clause) {
        if (!spend(work)) return false;
        FullLiteral fl;
        fl.positive = lit.positive;
        if (lit.atom.kind == AtomKind::eq) {
            fl.is_eq = true;
            fl.atom_truth = resolve(lit.atom.args[0], env) ==
                            resolve(lit.atom.args[1], env);
        } else {
            fl.is_eq = false;
            fl.key.name = lit.atom.name;
            for (const auto& t : lit.atom.args)
                fl.key.args.push_back(resolve(t, env));
        }
        out.push_back(std::move(fl));
    }
    return true;
}

inline bool advance_tuple(std::vector<std::size_t>& idx, std::size_t D) {
    for (std::size_t i = 0; i < idx.size(); ++i) {
        if (idx[i] + 1 < D) { ++idx[i]; return true; }
        idx[i] = 0;
    }
    return false; // wrapped (or zero variables)
}

// Re-derive the COMPLETE ground instantiation from the source problem. Returns
// false (inconclusive) if the work budget is exhausted. No global state.
// Only called for forall/ground problems (exists short-circuits earlier).
inline bool instantiate(const Problem& p, std::vector<FullClause>& out,
                        std::size_t& work) {
    const std::size_t D = p.domain.size();
    const std::map<std::string, Integer> empty_env;
    for (const auto& a : p.assertions) {
        if (a.vars.empty()) {
            if (!spend(work)) return false;
            for (const auto& clause : a.body) {
                FullClause fc;
                if (!substitute(clause, empty_env, fc, work)) return false;
                out.push_back(std::move(fc));
            }
        } else {
            std::vector<std::size_t> idx(a.vars.size(), 0);
            for (;;) {
                if (!spend(work)) return false;
                std::map<std::string, Integer> env;
                for (std::size_t i = 0; i < a.vars.size(); ++i)
                    env[a.vars[i]] = p.domain[idx[i]];
                for (const auto& clause : a.body) {
                    FullClause fc;
                    if (!substitute(clause, env, fc, work)) return false;
                    out.push_back(std::move(fc));
                }
                if (!advance_tuple(idx, D)) break;
            }
        }
    }
    return true;
}

inline bool literal_truth(const FullLiteral& lit, const Model& model) {
    bool atom;
    if (lit.is_eq) {
        atom = lit.atom_truth;
    } else {
        auto it = model.find(lit.key);
        atom = (it == model.end()) ? false : it->second;
    }
    return lit.positive ? atom : !atom;
}

// ---- reduced propositional CNF, used by the solver + certificate checker ---
struct ReducedLiteral {
    std::size_t atom = 0;
    bool positive = true;
};
struct GroundCNF {
    std::vector<std::vector<ReducedLiteral>> clauses;
    std::vector<AtomKey> atoms; // sorted, distinct (enumeration coords)
};

inline GroundCNF reduce(const std::vector<FullClause>& full) {
    std::vector<std::vector<std::pair<AtomKey, bool>>> inter;
    std::vector<AtomKey> keys;
    for (const auto& clause : full) {
        bool trivially_satisfied = false;
        std::vector<std::pair<AtomKey, bool>> rc;
        for (const auto& lit : clause) {
            if (lit.is_eq) {
                const bool lt = lit.positive ? lit.atom_truth : !lit.atom_truth;
                if (lt) { trivially_satisfied = true; break; }
                // a structurally-false equality contributes nothing
            } else {
                rc.emplace_back(lit.key, lit.positive);
                keys.push_back(lit.key);
            }
        }
        if (trivially_satisfied) continue;
        inter.push_back(std::move(rc)); // may be empty == falsified clause
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    std::map<AtomKey, std::size_t> index;
    for (std::size_t i = 0; i < keys.size(); ++i) index[keys[i]] = i;
    GroundCNF cnf;
    cnf.atoms = std::move(keys);
    for (const auto& rc : inter) {
        std::vector<ReducedLiteral> c;
        for (const auto& kv : rc) c.push_back(ReducedLiteral{index[kv.first], kv.second});
        cnf.clauses.push_back(std::move(c));
    }
    return cnf;
}

inline bool clause_satisfied(const std::vector<ReducedLiteral>& c,
                             const std::vector<bool>& bits) {
    for (const auto& l : c) {
        const bool av = bits[l.atom];
        if (l.positive ? av : !av) return true;
    }
    return false; // empty clause is falsified
}

inline bool advance(std::vector<bool>& bits) {
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (!bits[i]) { bits[i] = true; return true; }
        bits[i] = false;
    }
    return false; // full cycle complete (also m == 0)
}

inline Model model_from_bits(const GroundCNF& cnf, const std::vector<bool>& bits) {
    Model model;
    for (std::size_t i = 0; i < cnf.atoms.size(); ++i) model[cnf.atoms[i]] = bits[i];
    return model;
}

// First clause falsified by `bits`, or clauses.size() if the model satisfies
// all clauses. `ok` is false on work exhaustion (inconclusive).
inline std::size_t first_violated(const GroundCNF& cnf,
                                  const std::vector<bool>& bits,
                                  std::size_t& work, bool& ok) {
    for (std::size_t i = 0; i < cnf.clauses.size(); ++i) {
        if (!spend(work)) { ok = false; return 0; }
        if (!clause_satisfied(cnf.clauses[i], bits)) { ok = true; return i; }
    }
    ok = true;
    return cnf.clauses.size();
}

} // namespace detail

// ---------------------------------------------------------------------------
// INDEPENDENT ground-model checker. Re-instantiates every universal assertion
// over the FULL domain from the source Problem and verifies the Model satisfies
// EVERY ground instance. It evaluates ground literals directly (no reduced-CNF
// search, no solver state), so it does not trust the solver's conclusions.
// Returns false (inconclusive) on budget exhaustion or for existential/mixed
// problems (which are outside the decided fragment).
inline bool check_model(const Problem& p, const Model& model,
                        std::size_t max_work = 1000000) {
    detail::validate(p);
    if (detail::has_existential(p)) return false;
    std::size_t inst_work = max_work;
    std::vector<detail::FullClause> full;
    if (!detail::instantiate(p, full, inst_work)) return false;
    std::size_t work = max_work;
    for (const auto& clause : full) {
        if (!detail::spend(work)) return false;
        bool satisfied = false;
        for (const auto& lit : clause) {
            if (!detail::spend(work)) return false;
            if (detail::literal_truth(lit, model)) { satisfied = true; break; }
        }
        if (!satisfied) return false;
    }
    return true;
}

// Independent UNSAT-certificate checker. Re-derives the complete instantiation
// and reduced CNF from the source Problem, replays the canonical assignment
// odometer, and verifies each recorded clause is genuinely the FIRST falsified
// one for that assignment (and that NO assignment satisfies all clauses).
inline bool check_certificate(const Problem& p, const Certificate& cert,
                              std::size_t max_work = 1000000) {
    detail::validate(p);
    if (detail::has_existential(p)) return false;
    std::size_t inst_work = max_work;
    std::vector<detail::FullClause> full;
    if (!detail::instantiate(p, full, inst_work)) return false;
    detail::GroundCNF cnf = detail::reduce(full);
    std::vector<bool> bits(cnf.atoms.size(), false);
    std::size_t work = max_work;
    std::size_t pos = 0;
    for (;;) {
        if (!detail::spend(work)) return false;
        bool ok = false;
        const std::size_t violated =
            detail::first_violated(cnf, bits, work, ok);
        if (!ok) return false;
        if (violated == cnf.clauses.size()) return false; // formula is SAT
        if (pos >= cert.violated.size()) return false;
        if (cert.violated[pos] != violated) return false;
        ++pos;
        if (!detail::advance(bits)) break;
    }
    return pos == cert.violated.size();
}

// ---------------------------------------------------------------------------
// Bounded, sound solver. See the @implstring contract above for the exact
// fragment and the soundness boundary. Incomplete instantiation / search and
// existential or mixed quantifiers ALWAYS yield unknown (never sat/unsat).
inline Result solve(const Problem& p, const Config& cfg = {}) {
    Result result;
    detail::validate(p); // malformed input is an ERROR, not unknown

    if (detail::has_existential(p)) {
        result.reason = "existential or mixed quantifiers are outside the decided fragment";
        return result; // unknown
    }

    std::size_t total = 0;
    if (!detail::within_budget(p, cfg.max_instances, total)) {
        result.reason = "instantiation budget exceeded (incomplete instantiation; "
                        "never unsat, never sat)";
        result.instances = total;
        return result; // unknown -- NEVER unsat
    }
    result.instances = total;

    // Complete instantiation (must finish within its own work budget).
    std::size_t inst_work = cfg.max_work;
    std::vector<detail::FullClause> full;
    if (!detail::instantiate(p, full, inst_work)) {
        result.reason = "work budget exhausted during instantiation (incomplete); never unsat";
        return result; // unknown -- NEVER unsat
    }
    result.instantiation_complete = true; // finite domain fully enumerated

    detail::GroundCNF cnf = detail::reduce(full);
    std::vector<bool> bits(cnf.atoms.size(), false);
    std::size_t work = cfg.max_work;
    Certificate cert;

    for (;;) {
        if (!detail::spend(work)) {
            result.reason = "work budget exhausted in ground search (incomplete); never unsat";
            return result; // unknown -- NEVER unsat
        }
        bool ok = false;
        const std::size_t violated = detail::first_violated(cnf, bits, work, ok);
        if (!ok) {
            result.reason = "work budget exhausted in ground search (incomplete); never unsat";
            return result; // unknown -- NEVER unsat
        }
        if (violated == cnf.clauses.size()) {
            // Candidate SAT model; confirm with the INDEPENDENT checker.
            Model model = detail::model_from_bits(cnf, bits);
            if (!check_model(p, model, cfg.max_work)) {
                result.reason = "candidate model failed independent ground check";
                return result; // unknown
            }
            result.status = Status::sat;
            result.model = std::move(model);
            result.reason =
                "sat: model independently verified against EVERY ground instance "
                "over the finite, fully enumerated domain; because the domain "
                "is finite and complete, this proves the universal formula "
                "satisfiable (no partial-instantiation sat is ever produced)";
            return result;
        }
        cert.violated.push_back(violated);
        if (!detail::advance(bits)) break; // exhausted all 2^m assignments
    }

    // All assignments falsified some clause AND instantiation was COMPLETE:
    // the full ground instantiation (== the formula) is unsatisfiable.
    result.certificate = std::move(cert);
    if (!check_certificate(p, result.certificate, cfg.max_work)) {
        result.reason = "UNSAT certificate failed independent check (never fabricated)";
        result.certificate = Certificate{};
        return result; // unknown
    }
    result.status = Status::unsat;
    result.reason =
        "unsat: COMPLETE finite-domain exhaustion (all tuples + all 2^m "
        "assignments checked) with an independently verified certificate; the "
        "complete ground instantiation is equivalent to the universal formula";
    return result;
}

} // namespace quant
} // namespace smtlib2
