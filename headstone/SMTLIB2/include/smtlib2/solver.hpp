#pragma once
#include "sexpr.hpp"
#include "certificate.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace smtlib2 {
enum class CheckResult { sat, unsat, unknown };
inline const char* to_string(CheckResult result) noexcept { return result == CheckResult::sat ? "sat" : result == CheckResult::unsat ? "unsat" : "unknown"; }
using BoolModel = std::map<std::string, bool>;
struct SolveResult { CheckResult status = CheckResult::unknown; BoolModel model; };

// Contract for a DPLL(T) integrator. The original single-plugin path
// (session.hpp's direct use of ints::Plugin) is unchanged; additionally the
// additive CDCLBoolSolver consults a TheoryPluginRegistry of such plugins per
// check, and TheoryPluginRegistry defines their combination contract. A plugin
// receives assigned theory literals in trail order and a level for each
// decision, and must restore exactly the requested prefix on backtrack.
// Conflict explanations must be theory-entailed and falsified by the trail.
// This minimal interface does not expose theory propagation. A complete
// consistent trail requires a model agreeing with every assigned theory
// literal. Unsupported combinations, failed model construction, and
// incomplete checks must return incomplete, never a conflict. The Boolean
// integrator must validate explanations and the final combined model before
// reporting a result; proof production additionally needs checkable theory
// lemmas. Ownership and all state are per plugin instance/check.
enum class TheoryCheck { consistent, conflict, incomplete };
class BooleanTheoryPlugin {
public:
    virtual ~BooleanTheoryPlugin() = default;
    virtual void assign(int literal, std::size_t decision_level) = 0;
    virtual void backtrack(std::size_t trail_size) = 0;
    // On conflict, explanation is a clause over assigned Boolean IDs, all
    // currently false. On incomplete/consistent it must be empty.
    virtual TheoryCheck check(std::vector<int>& explanation) = 0;
    // Returns false if no validated, compatible theory model can be built.
    virtual bool construct_model() = 0;
};

// Opt-in CNF certificate output. The clauses include assertion roots and the
// caller must trust or independently check their source-to-CNF translation.
struct CertifiedBoolResult {
    SolveResult result;
    std::size_t variables = 0;
    std::vector<std::vector<int>> clauses;
    std::optional<UnsatCertificate> certificate;
};

struct SatLimits {
    std::size_t max_cnf_variables = 262144;
    // Includes assertion/assumption units as well as definitional clauses.
    std::size_t max_cnf_literals = 2097152;
    // Counts accepted declarations, encoded/validated term nodes, examined
    // CNF/root literals, backtracked assignments, and projected bindings.
    // This is a structural budget, not a byte or elapsed-time limit.
    std::size_t max_work = 10000000;
    // Counts nested applications; additionally capped at 512 for stack safety.
    std::size_t max_depth = 512;
    // BV-only: number of distinct non-input gates before CNF search.
    std::size_t max_bv_gates = 262144;
};

// Exact-CNF CDCL uses signed variable IDs in 1..variables; zero is invalid.
using CnfClauses = std::vector<std::vector<int>>;
enum class CnfCdclStatus { sat, unsat, resource_limit, invalid };
struct CnfCdclLimits {
    std::size_t max_work = 10000000;
    std::size_t max_variables = 262144;
    // Both caps charge the supplied CNF plus learned clauses.
    std::size_t max_clauses = 262144;
    std::size_t max_literals = 2097152;
    std::size_t max_decision_depth = 512;
};
struct CnfCdclStatistics {
    std::size_t decisions = 0, propagations = 0, conflicts = 0;
    std::size_t learned = 0, backjumps = 0, nonchronological = 0;
    std::size_t watch_moves = 0, steps = 0;
};
struct CnfCdclResult {
    CnfCdclStatus status = CnfCdclStatus::invalid;
    std::vector<signed char> model; // on SAT: index zero unused, other entries +/-1
    CnfClauses additions;           // on UNSAT: addition-only RUP ending with {}
    CnfCdclStatistics stats;
};

/// @implstring A generic, ordered, non-owning registry of BooleanTheoryPlugin
/// instances for DPLL(T)-style checks. It lets MULTIPLE theory plugins take
/// part in one Boolean search instead of wiring a single plugin by hand. All
/// state stays in the plugin instances; the registry only holds borrowed
/// pointers, so every check must use plugins whose lifetime outlives it and
/// whose per-check state is fresh (or reset). Registration order is preserved
/// and is the deterministic consultation order. Combination contract used by
/// the CDCL engine (and exposed here so it can be tested independently):
///  - assign_all(lit, level) forwards every trail assignment to every plugin;
///  - backtrack_all(size) restores every plugin to that trail prefix;
///  - check(explanation, is_false) consults every plugin at a propagation
///    fixpoint. A plugin's `conflict` is trusted only if its explanation is a
///    nonempty clause whose literals are ALL currently false under is_false;
///    an empty/invalid explanation is downgraded to `incomplete` rather than
///    trusted. Any valid conflict wins (first in registration order supplies
///    the explanation); otherwise any incomplete yields incompleteness; only
///    all-consistent yields consistent. This never turns incompleteness into a
///    refutation.
///  - construct_models() requires every plugin to build a validated model; a
///    single failure makes a SAT claim unavailable (unknown), never sat.
/// A single registered plugin follows the same rules, so this path is a strict
/// generalization of the single-plugin case and does not alter it.
class TheoryPluginRegistry {
public:
    // Borrowed pointer; null is ignored; duplicates are allowed and consulted
    // in insertion order. Ownership and lifetime remain with the caller.
    void add(BooleanTheoryPlugin* plugin) {
        if (plugin) plugins_.push_back(plugin);
    }
    void clear() noexcept { plugins_.clear(); }
    const std::vector<BooleanTheoryPlugin*>& plugins() const noexcept { return plugins_; }
    std::size_t size() const noexcept { return plugins_.size(); }
    bool empty() const noexcept { return plugins_.empty(); }

    void assign_all(int literal, std::size_t decision_level) const {
        for (auto* plugin : plugins_) plugin->assign(literal, decision_level);
    }
    void backtrack_all(std::size_t trail_size) const {
        for (auto* plugin : plugins_) plugin->backtrack(trail_size);
    }

    // Combined theory consultation at a Boolean propagation fixpoint. On a
    // validated conflict, `explanation` receives the winning clause and the
    // result is `conflict`. An invalid conflict explanation is treated as
    // `incomplete` so no refutation is fabricated from malformed input.
    TheoryCheck check(std::vector<int>& explanation,
                      const std::function<bool(int)>& is_false) const {
        explanation.clear();
        bool have_conflict = false;
        bool saw_incomplete = false;
        std::vector<int> winning;
        for (auto* plugin : plugins_) {
            std::vector<int> candidate;
            const TheoryCheck r = plugin->check(candidate);
            if (r == TheoryCheck::conflict) {
                bool valid = !candidate.empty();
                for (int lit : candidate)
                    if (!lit || !is_false(lit)) { valid = false; break; }
                if (valid) {
                    if (!have_conflict) { winning = std::move(candidate); have_conflict = true; }
                } else {
                    saw_incomplete = true; // a malformed explanation is never trusted
                }
            } else if (r == TheoryCheck::incomplete) {
                saw_incomplete = true;
            }
        }
        if (have_conflict) { explanation = std::move(winning); return TheoryCheck::conflict; }
        if (saw_incomplete) return TheoryCheck::incomplete;
        return TheoryCheck::consistent;
    }

    // Every plugin must produce a validated, compatible model for SAT.
    bool construct_models() const {
        for (auto* plugin : plugins_)
            if (!plugin->construct_model()) return false;
        return true;
    }

private:
    std::vector<BooleanTheoryPlugin*> plugins_;
};

namespace sat_detail {
inline constexpr std::size_t default_max_variables = 65536;
inline constexpr std::size_t safe_depth = 512;

struct WorkBudget {
    std::size_t remaining;
    bool exhausted = false;

    bool spend(std::size_t amount = 1) noexcept {
        if (amount > remaining) {
            exhausted = true;
            return false;
        }
        remaining -= amount;
        return true;
    }
};

struct CdclRun {
    const CnfCdclLimits& limits;
    CnfCdclResult& result;
    std::size_t literals_left;
    bool limited = false;
};

// Pure-Boolean CDCL SAT search over a clause database `clauses` that already
// includes the assertion/root unit clauses. Variable IDs are 1..variables.
// Implements two-watched-literal propagation, 1-UIP conflict analysis producing
// an asserting learned clause, non-chronological backjumping (explicit
// backtracking), and a deterministic decision heuristic (lowest unassigned
// variable, false first) matching the reference enumerator's variable order.
// Learned clauses are resolution consequences of the input clauses, so they
// cannot introduce spurious UNSAT. Returns sat only at a complete, consistent
// assignment; the caller validates the projected model against the original
// assertions. An exhausted work budget yields unknown, never unsat.
inline CheckResult cdcl_search(const std::vector<std::vector<int>>& clauses,
                               std::size_t variables, WorkBudget& work,
                               std::vector<signed char>& value, CdclRun* run = nullptr) {
    if ((!work.remaining && (variables || !clauses.empty())) ||
        variables > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return CheckResult::unknown;
    const std::size_t kNoReason = std::numeric_limits<std::size_t>::max();
    value.assign(variables + 1, 0);
    std::vector<std::vector<int>> db;                       // learned clauses appended
    std::vector<std::vector<std::size_t>> watches(2 * variables);
    std::vector<std::size_t> marked(2 * variables, kNoReason);
    std::vector<char> seen(variables + 1, 0);
    std::size_t head = 0, next = 1;
    std::vector<int> lvl(variables + 1, 0);                 // decision level per var
    std::vector<std::size_t> reason(variables + 1, kNoReason);
    std::vector<int> trail;                                 // assigned literals, in order
    std::vector<std::size_t> trail_lim(1, 0);               // start index of each level

    auto var = [](int lit) -> std::size_t {
        return static_cast<std::size_t>(lit < 0 ? -static_cast<std::int64_t>(lit)
                                                : static_cast<std::int64_t>(lit));
    };
    auto lit_true = [&](int lit) { return value[var(lit)] == (lit > 0 ? 1 : -1); };
    auto lit_false = [&](int lit) { return lit_true(-lit); };
    auto key = [&](int lit) { return 2 * (var(lit) - 1) + (lit < 0); };
    auto dlevel = [&]() -> std::size_t { return trail_lim.size() - 1; };

    auto enqueue = [&](int lit, std::size_t rsn) {
        const std::size_t v = var(lit);
        value[v] = lit > 0 ? 1 : -1;
        lvl[v] = static_cast<int>(dlevel());
        reason[v] = rsn;
        trail.push_back(lit);
        if (run && rsn != kNoReason) ++run->result.stats.propagations;
    };

    auto backtrack_to = [&](std::size_t level) {
        const std::size_t target = trail_lim[level + 1];
        while (trail.size() > target) {
            if (!work.spend()) return false;
            const auto v = var(trail.back());
            value[v] = 0;
            next = std::min(next, v);
            trail.pop_back();
        }
        head = target;
        trail_lim.resize(level + 1);
        return true;
    };

    auto watch = [&](std::size_t ci) {
        const auto& c = db[ci];
        if (c.size() >= 2) {
            watches[key(c[0])].push_back(ci);
            watches[key(c[1])].push_back(ci);
        }
    };
    for (const auto& source : clauses) {
        if (!work.spend()) return CheckResult::unknown;
        const auto ci = db.size();
        auto& c = db.emplace_back();
        for (const int lit : source) {
            if (!work.spend() || !lit || var(lit) > variables) return CheckResult::unknown;
            // A repeated literal must not occupy both watches.
            const auto k = key(lit);
            if (marked[k] == ci) continue;
            marked[k] = ci;
            c.push_back(lit);
        }
        if (c.empty()) {
            if (run) ++run->result.stats.conflicts;
            return CheckResult::unsat;
        }
        if (c.size() == 1) {
            if (lit_false(c[0])) {
                if (run) ++run->result.stats.conflicts;
                return CheckResult::unsat;
            }
            if (!lit_true(c[0])) enqueue(c[0], ci);
        } else watch(ci);
    }

    // 1-UIP analysis of a clause `conflict` falsified by the trail. Produces
    // `learned` with the asserting literal (negated UIP) at index 0 and the
    // backjump `level`. Returns false only on an exhausted work budget.
    auto analyze = [&](const std::vector<int>& conflict,
                       std::vector<int>& learned, std::size_t& level) -> bool {
        learned.clear();
        learned.push_back(0);
        int path = 0;
        int p = 0;
        std::size_t index = trail.size();
        const std::vector<int>* c = &conflict;
        for (;;) {
            if (!work.spend()) return false;
            for (int q : *c) {
                if (!work.spend()) return false;
                if (p != 0 && q == p) continue;            // skip implied literal
                const std::size_t v = var(q);
                if (seen[v] || lvl[v] == 0) continue;
                seen[v] = 1;
                if (lvl[v] == static_cast<int>(dlevel())) ++path;
                else learned.push_back(q);
            }
            bool found = false;
            while (index > 0) {
                if (!work.spend()) return false;
                --index;
                if (seen[var(trail[index])]) { found = true; break; }
            }
            if (!found) return false;                       // defensive
            p = trail[index];
            seen[var(p)] = 0;
            --path;
            if (path == 0) break;                           // p is the UIP
            const std::size_t r = reason[var(p)];
            if (r == kNoReason || r >= db.size()) return false; // defensive
            c = &db[r];
        }
        learned[0] = -p;
        level = 0;
        for (std::size_t i = 1; i < learned.size(); ++i) {
            if (!work.spend()) return false;
            seen[var(learned[i])] = 0;
            const std::size_t l = static_cast<std::size_t>(lvl[var(learned[i])]);
            // Watch the asserting literal and one from the backjump level.
            if (l > level) { level = l; std::swap(learned[1], learned[i]); }
        }
        return true;
    };

    for (;;) {
        const std::vector<int>* confl = nullptr;
        while (head < trail.size() && !confl) {
            if (!work.spend()) return CheckResult::unknown;
            const int falsified = -trail[head++];
            auto& watching = watches[key(falsified)];
            for (std::size_t i = 0; i < watching.size();) {
                if (!work.spend()) return CheckResult::unknown;
                const auto ci = watching[i];
                auto& c = db[ci];
                if (c[0] == falsified) std::swap(c[0], c[1]);
                const int other = c[0];
                if (lit_true(other)) { ++i; continue; }
                std::size_t j = 2;
                for (; j < c.size(); ++j) {
                    if (!work.spend()) return CheckResult::unknown;
                    if (!lit_false(c[j])) break;
                }
                if (j < c.size()) {
                    std::swap(c[1], c[j]);
                    watches[key(c[1])].push_back(ci);
                    watching[i] = watching.back();
                    watching.pop_back();
                    if (run) ++run->result.stats.watch_moves;
                } else {
                    if (lit_false(other)) { confl = &c; break; }
                    enqueue(other, ci);
                    ++i;
                }
            }
        }
        if (confl) {
            if (run) ++run->result.stats.conflicts;
            if (dlevel() == 0) return CheckResult::unsat;
            std::vector<int> learned;
            std::size_t back_level = 0;
            if (!analyze(*confl, learned, back_level)) return CheckResult::unknown;
            const auto prior_level = dlevel();
            if (run) {
                if (db.size() >= run->limits.max_clauses || learned.size() > run->literals_left) {
                    run->limited = true;
                    return CheckResult::unknown;
                }
                if (!work.spend(learned.size() + 1)) return CheckResult::unknown;
            }
            if (!backtrack_to(back_level)) return CheckResult::unknown;
            if (run) {
                run->literals_left -= learned.size();
                run->result.additions.push_back(learned);
                ++run->result.stats.learned;
                ++run->result.stats.backjumps;
                if (prior_level - back_level > 1) ++run->result.stats.nonchronological;
            }
            const std::size_t idx = db.size();
            db.push_back(std::move(learned));
            watch(idx);
            enqueue(db[idx][0], idx);
            continue;
        }
        while (next <= variables && value[next] != 0) {
            if (!work.spend()) return CheckResult::unknown;
            ++next;
        }
        if (next > variables) return CheckResult::sat;    // complete assignment
        if (run) {
            if (dlevel() >= run->limits.max_decision_depth) {
                run->limited = true;
                return CheckResult::unknown;
            }
        }
        if (!work.spend()) return CheckResult::unknown;
        if (run) ++run->result.stats.decisions;
        trail_lim.push_back(trail.size());
        enqueue(-static_cast<int>(next), kNoReason);        // decide, false first
    }
}


inline std::optional<std::string_view> symbol(const SExpr& e) {
    if (e.is_list || !e.children.empty()) return {};
    if (e.kind == TokenKind::atom && !e.atom.empty()) return std::string_view(e.atom);
    if (e.kind == TokenKind::quoted_symbol && e.atom.size() >= 2 &&
        e.atom.front() == '|' && e.atom.back() == '|')
        return std::string_view(e.atom).substr(1, e.atom.size() - 2);
    return {};
}

enum class Op { invalid, not_, and_, or_, xor_, implies, equal, distinct, ite };
inline Op operation_name(std::string_view name) {
    if (name == "not") return Op::not_;
    if (name == "ite") return Op::ite;
    if (name == "and") return Op::and_;
    if (name == "or") return Op::or_;
    if (name == "xor") return Op::xor_;
    if (name == "=>") return Op::implies;
    if (name == "=") return Op::equal;
    if (name == "distinct") return Op::distinct;
    return Op::invalid;
}

inline bool reserved(std::string_view name) {
    return name == "true" || name == "false" || operation_name(name) != Op::invalid;
}

inline Op operation(const SExpr& e) {
    if (!e.is_list || !e.atom.empty() || e.children.empty()) return Op::invalid;
    const auto name = symbol(e.children.front());
    if (!name) return Op::invalid;
    const auto op = operation_name(*name);
    const auto n = e.children.size() - 1;
    return (op == Op::not_ ? n == 1 : op == Op::ite ? n == 3 : n >= 2) ? op : Op::invalid;
}

// Independent direct semantics used both by the enumerator and to verify
// the projected SAT assignment. Every operand is visited even if it cannot
// affect the value, so an unsupported term cannot be hidden by short-circuiting.
inline bool evaluate(const SExpr& e, const BoolModel& model, bool& result,
                     std::size_t depth, WorkBudget* work = nullptr) {
    if (work && !work->spend()) return false;
    if (!e.is_list) {
        const auto name = symbol(e);
        if (!name) return false;
        if (name == "true" || name == "false") { result = name == "true"; return true; }
        if (operation_name(*name) != Op::invalid) return false;
        auto it = model.find(std::string(*name));
        if (it == model.end()) return false;
        result = it->second;
        return true;
    }
    const auto op = operation(e);
    if (op == Op::invalid || depth == 0) return false;
    auto operand = [&](std::size_t i, bool& value) {
        return evaluate(e.children[i], model, value, depth - 1, work);
    };
    bool first;
    if (!operand(1, first)) return false;
    if (op == Op::not_) { result = !first; return true; }
    if (op == Op::ite) {
        bool on_true, on_false;
        if (!operand(2, on_true) || !operand(3, on_false)) return false;
        result = first ? on_true : on_false;
        return true;
    }
    const auto last = e.children.size() - 1;
    bool value = op == Op::equal ? true : op == Op::implies ? !first : first;
    for (std::size_t i = 2; i <= last; ++i) {
        bool arg;
        if (!operand(i, arg)) return false;
        switch (op) {
        case Op::and_: value = value && arg; break;
        case Op::or_: value = value || arg; break;
        case Op::xor_: value = value != arg; break;
        case Op::implies: value = value || (i == last ? arg : !arg); break;
        case Op::equal: value = value && (arg == first); break;
        case Op::distinct: value = last == 2 && (arg != first); break;
        default: return false;
        }
    }
    result = value;
    return true;
}

using Literal = int; // Positive or negative variable ID; zero signals failure.
// Tseitin gates emit clauses of at most three literals. Store them inline
// with zero padding to avoid a separate allocation for every clause.
using Clause = std::array<Literal, 3>;
inline std::size_t variable(Literal lit) {
    return static_cast<std::size_t>(lit < 0 ? -lit : lit);
}

// An append-only encoding with stack-discipline checkpoints. Search is local
// to each solve call; assertion units are supplied separately from the gates.
class Cnf {
public:
    struct Checkpoint {
    private:
        friend class Cnf;
        std::size_t clauses, symbols, literals_left, work_left;
        Literal variables, truth;

        Checkpoint(std::size_t clauses, std::size_t symbols, std::size_t literals_left,
                   std::size_t work_left, Literal variables, Literal truth) noexcept
            : clauses(clauses), symbols(symbols), literals_left(literals_left),
              work_left(work_left), variables(variables), truth(truth) {}
    };

    explicit Cnf(SatLimits bounds)
        : limits_(bounds), literals_left_(bounds.max_cnf_literals), work_{bounds.max_work} {}

    Checkpoint checkpoint() const noexcept {
        return {clauses_.size(), symbol_order_.size(), literals_left_, work_.remaining, variables_, truth_};
    }

    // The checkpoint must belong to the current encoding history, not a
    // branch that has already been discarded.
    void rollback(Checkpoint checkpoint) noexcept {
        while (clauses_.size() > checkpoint.clauses) clauses_.pop_back();
        while (symbol_order_.size() > checkpoint.symbols) {
            symbols_.erase(symbols_.find(symbol_order_.back()));
            symbol_order_.pop_back();
        }
        literals_left_ = checkpoint.literals_left;
        work_.remaining = checkpoint.work_left;
        variables_ = checkpoint.variables;
        truth_ = checkpoint.truth;
    }

    bool declare_symbol(std::string_view name, std::size_t max_variables = default_max_variables) {
        if (reserved(name) || work_.remaining == 0) return false;
        if (symbols_.find(name) != symbols_.end()) return work_.spend();
        if (symbols_.size() >= max_variables || !can_allocate_variable()) return false;
        symbol_order_.emplace_back(name);
        try {
            symbols_.emplace(symbol_order_.back(), variables_ + 1);
        } catch (...) {
            symbol_order_.pop_back();
            throw;
        }
        ++variables_;
        work_.spend();
        return true;
    }

    // Reserve room for the root unit as well as encoding the root expression.
    // A failed encoding leaves the active CNF and construction budget intact.
    Literal encode_root(const SExpr& term) {
        if (literals_left_ == 0) return 0;
        const auto saved = checkpoint();
        try {
            --literals_left_;
            if (const auto root = encode(term, depth())) return root;
        } catch (...) {
            rollback(saved);
            throw;
        }
        rollback(saved);
        return 0;
    }

    // Roots returned by encode_root and their original terms must correspond
    // and remain in the active encoding history. No clauses or search state
    // change here; repeated checks start with the same remaining work budget.
    SolveResult solve(const std::vector<Literal>& roots, const std::vector<const SExpr*>& assertions) const {
        // Every root must be visited, even for an immediate contradiction.
        // Avoid allocating search state when that work cannot fit.
        if (roots.size() != assertions.size() || roots.size() > work_.remaining) return {};
        auto work = work_;
        std::vector<signed char> values;
        const auto status = search(roots, assertions, values, work);
        if (status != CheckResult::sat) return {status, {}};
        BoolModel model;
        for (const auto& entry : symbols_) {
            if (!work.spend()) return {};
            // Unassigned variables can be completed arbitrarily: each clause
            // is already witnessed by a literal assigned true.
            model.emplace_hint(model.end(), entry.first, values[variable(entry.second)] > 0);
        }
        for (const auto* a : assertions) {
            bool value;
            if (!evaluate(*a, model, value, depth(), &work) || !value) return {};
        }
        return {CheckResult::sat, std::move(model)};
    }

    // CDCL solve over the same definitional CNF. Uses 1-UIP learned clauses and
    // explicit non-chronological backjumping (cdcl_search). SAT models are
    // validated against the original terms exactly as solve() does.
    SolveResult solve_cdcl(const std::vector<Literal>& roots,
                           const std::vector<const SExpr*>& assertions) const {
        if (roots.size() != assertions.size() || roots.size() > work_.remaining) return {};
        auto work = work_;
        std::vector<std::vector<int>> clauses = certificate_clauses(roots);
        std::vector<signed char> values;
        const auto status = cdcl_search(clauses, variable_count(), work, values);
        if (status != CheckResult::sat) return {status, {}};
        return build_model(values, assertions, work);
    }

    // Additive DPLL(T)-style check with a GENERIC registry of theory plugins.
    // The pure-Boolean CDCL search proposes complete Boolean models; at each one
    // the whole registry is consulted (assign_all / check / construct_models).
    // Combination contract (see TheoryPluginRegistry): a validated theory
    // conflict contributes its falsified explanation as a lemma and the search
    // repeats with that lemma excluded; incompleteness or failed model building
    // yields unknown, never unsat; SAT needs every plugin consistent with a
    // validated model and a Boolean model validated against the assertions.
    // UNSAT is reported only when CNF + theory lemmas has no Boolean model,
    // which is sound because each lemma is theory-entailed by contract.
    SolveResult solve_cdcl_with_plugins(const std::vector<Literal>& roots,
                                        const std::vector<const SExpr*>& assertions,
                                        TheoryPluginRegistry& registry) const {
        if (roots.size() != assertions.size() || roots.size() > work_.remaining) return {};
        auto work = work_;
        std::vector<std::vector<int>> clauses = certificate_clauses(roots);
        const std::size_t n = variable_count();
        for (;;) {
            if (!work.spend()) return {};                 // bounded lemma iterations
            registry.backtrack_all(0);                    // fresh plugin trails
            std::vector<signed char> values;
            const auto status = cdcl_search(clauses, n, work, values);
            if (status == CheckResult::unsat) return {CheckResult::unsat, {}};
            if (status == CheckResult::unknown) return {};
            for (std::size_t v = 1; v <= n; ++v) {        // deterministic full trail
                if (!work.spend()) return {};
                registry.assign_all(values[v] > 0 ? static_cast<int>(v)
                                                   : -static_cast<int>(v), 0);
            }
            auto is_false = [&](int lit) {
                const auto v = static_cast<std::size_t>(lit < 0 ? -static_cast<std::int64_t>(lit) : lit);
                return v && v <= n && values[v] == (lit > 0 ? -1 : 1);
            };
            std::vector<int> explanation;
            const TheoryCheck tc = registry.check(explanation, is_false);
            if (tc == TheoryCheck::incomplete) return {};
            if (tc == TheoryCheck::conflict) {
                bool valid = !explanation.empty();
                for (int lit : explanation)
                    if (!is_false(lit)) { valid = false; break; }
                if (!valid) return {};                    // never trust malformed
                clauses.push_back(explanation);
                continue;                                 // re-solve with the lemma
            }
            if (!registry.construct_models()) return {};  // every theory model valid
            return build_model(values, assertions, work); // validated SAT model
        }
    }


    // A separate bounded exhaustive tree generator. It never turns an
    // interrupted search into a proof and does not change ordinary checks.
    std::optional<UnsatCertificate> certificate(const std::vector<Literal>& roots,
                                                std::size_t max_work) const {
        std::vector<signed char> values(variable(variables_) + 1, 0);
        UnsatCertificate proof;
        struct Frame { Literal var; bool second; };
        std::vector<Frame> stack;
        auto spend = [&]() { if (!max_work) return false; --max_work; return true; };
        for (auto lit : roots)
            if (!spend() || !lit || lit > variables_ || lit < -variables_) return {};
        for (;;) {
            bool conflict = false;
            if (!spend()) return {};
            for (auto lit : roots) {
                if (!spend()) return {};
                const auto v = values[variable(lit)];
                if (v && (lit > 0 ? v < 0 : v > 0)) { conflict = true; break; }
            }
            if (!conflict) for (const auto& clause : clauses_) {
                if (!spend()) return {};
                bool falsified = true;
                for (auto lit : clause) {
                    if (!lit) break;
                    if (!spend()) return {};
                    const auto v = values[variable(lit)];
                    if (!v || (lit > 0 ? v > 0 : v < 0)) { falsified = false; break; }
                }
                if (falsified) { conflict = true; break; }
            }
            if (!spend()) return {};
            if (conflict) {
                proof.preorder.push_back(0);
                while (!stack.empty() && stack.back().second) {
                    if (!spend()) return {};
                    values[variable(stack.back().var)] = 0;
                    stack.pop_back();
                }
                if (stack.empty()) return proof;
                stack.back().second = true;
                values[variable(stack.back().var)] = 1;
                continue;
            }
            Literal next = 0;
            for (Literal v = 1; v <= variables_; ++v) {
                if (!spend()) return {};
                if (!values[variable(v)]) { next = v; break; }
                if (v == variables_) break; // avoid signed overflow
            }
            if (!next) return {}; // a satisfying assignment: no refutation
            proof.preorder.push_back(next);
            values[variable(next)] = -1;
            stack.push_back({next, false});
        }
    }

    // Additive, more efficient refutation generator (D7). Unlike certificate()
    // it treats assertion roots as unit clauses in one combined set, branches
    // on a variable drawn from a currently-unsatisfied clause (preferring unit
    // clauses) instead of rescanning all variables, and stops with NO
    // refutation as soon as every clause is satisfied (a genuine SAT witness).
    // These make the bounded proof budget go much further, so certificates are
    // available for more UNSAT checks. The emitted tree is still a full
    // preorder binary decision tree whose every leaf is a falsified clause, so
    // check_unsat_certificate accepts it independently; a satisfying partial
    // assignment or an exhausted budget returns {} and is NEVER a fake proof.
    // BoolSolver::check_certified keeps using certificate(); new APIs use this.
    std::optional<UnsatCertificate> certificate_ex(const std::vector<Literal>& roots,
                                                std::size_t max_work) const {
        for (auto lit : roots) {
            if (!max_work || !lit || lit > variables_ || lit < -variables_) return {};
            --max_work;
        }
        return certificate_ex_cnf(variable_count(), certificate_clauses(roots), max_work);
    }

    // Internal proof search over an already validated CNF, including roots.
    // Used by direct BV encoding; it does not depend on the CDCL trail.
    static std::optional<UnsatCertificate> certificate_ex_cnf(
        std::size_t variables, const std::vector<std::vector<int>>& clauses,
        std::size_t max_work) {
        if (!max_work) return {};
        std::vector<signed char> values(variables + 1, 0);
        UnsatCertificate proof;
        struct Frame { Literal var; bool second; };
        std::vector<Frame> stack;
        auto spend = [&]() { if (!max_work) return false; --max_work; return true; };
        auto var = [](int lit) -> std::size_t {
            return static_cast<std::size_t>(lit < 0 ? -static_cast<std::int64_t>(lit)
                                                     : static_cast<std::int64_t>(lit));
        };
        // state: 1 = literal true, -1 = literal false, 0 = unassigned.
        auto state = [&](int lit) -> int {
            const signed char v = values[var(lit)];
            if (v == 0) return 0;
            return lit > 0 ? v : -v;
        };
        for (;;) {
            if (!spend()) return {};
            bool conflict = false;
            int first_candidate = 0, unit_candidate = 0;
            for (const auto& clause : clauses) {
                if (!spend()) return {};
                bool satisfied = false;
                int unassigned = 0, candidate = 0;
                for (int lit : clause) {
                    if (!spend()) return {};
                    const int s = state(lit);
                    if (s == 1) { satisfied = true; break; }
                    if (s == 0) { ++unassigned; candidate = static_cast<int>(var(lit)); }
                }
                if (satisfied) continue;
                if (unassigned == 0) { conflict = true; break; } // falsified clause
                if (first_candidate == 0) first_candidate = candidate;
                if (unassigned == 1 && unit_candidate == 0) unit_candidate = candidate;
            }
            if (conflict) {
                proof.preorder.push_back(0); // conflict leaf
                while (!stack.empty() && stack.back().second) {
                    if (!spend()) return {};
                    values[var(stack.back().var)] = 0;
                    stack.pop_back();
                }
                if (stack.empty()) return proof;
                stack.back().second = true;
                values[var(stack.back().var)] = 1; // explore the true branch
                continue;
            }
            const int decision = unit_candidate ? unit_candidate : first_candidate;
            // No decision means every clause is satisfied: a SAT witness, not
            // a refutation. For an UNSAT CNF this branch is unreachable.
            if (!decision) return {};
            proof.preorder.push_back(decision);
            values[var(decision)] = -1; // false branch first, as the checker does
            stack.push_back({decision, false});
        }
    }

    std::vector<std::vector<int>> certificate_clauses(const std::vector<Literal>& roots) const {
        std::vector<std::vector<int>> result;
        result.reserve(clauses_.size() + roots.size());
        for (const auto& clause : clauses_) {
            result.emplace_back();
            for (auto lit : clause) { if (!lit) break; result.back().push_back(lit); }
        }
        for (auto lit : roots) result.push_back({lit});
        return result;
    }
    std::size_t variable_count() const noexcept { return variable(variables_); }

private:
    std::size_t depth() const noexcept {
        return std::min(limits_.max_depth, safe_depth);
    }

    bool can_allocate_variable() const noexcept {
        return variable(variables_) < limits_.max_cnf_variables &&
               variables_ < std::numeric_limits<Literal>::max();
    }

    Literal fresh() noexcept {
        return can_allocate_variable() ? ++variables_ : 0;
    }

    bool add(Clause clause) {
        const std::size_t size = clause[2] ? 3 : clause[1] ? 2 : 1;
        if (size > literals_left_) return false;
        clauses_.push_back(clause);
        literals_left_ -= size;
        return true;
    }

    Literal constant(bool value) {
        if (!truth_) {
            truth_ = fresh();
            if (!truth_ || !add({truth_})) return 0;
        }
        return value ? truth_ : -truth_;
    }

    // Every gate is constrained in both directions; literals can be signed.
    Literal conjunction(Literal a, Literal b) {
        const auto z = fresh();
        return z && add({-z, a}) && add({-z, b}) && add({z, -a, -b}) ? z : 0;
    }

    Literal exclusive_or(Literal a, Literal b) {
        const auto z = fresh();
        return z && add({-z, a, b}) && add({-z, -a, -b}) &&
               add({z, -a, b}) && add({z, a, -b}) ? z : 0;
    }

    Literal encode(const SExpr& e, std::size_t depth) {
        if (!work_.spend()) return 0;
        if (!e.is_list) {
            const auto name = symbol(e);
            if (!name) return 0;
            if (name == "true" || name == "false") return constant(name == "true");
            const auto it = symbols_.find(*name);
            return it == symbols_.end() ? 0 : it->second;
        }
        const auto op = operation(e);
        if (op == Op::invalid || depth == 0) return 0;
        if (op == Op::not_) return -encode(e.children[1], depth - 1);
        std::vector<Literal> args;
        for (std::size_t i = 1; i < e.children.size(); ++i) {
            const auto child = encode(e.children[i], depth - 1);
            if (!child) return 0;
            args.push_back(child);
        }
        switch (op) {
        case Op::distinct: return args.size() == 2 ? exclusive_or(args[0], args[1]) : constant(false);
        case Op::ite: {
            const auto c = args[0], t = args[1], f = args[2], z = fresh();
            return z && add({-c, -t, z}) && add({-c, t, -z}) &&
                   add({c, -f, z}) && add({c, f, -z}) ? z : 0;
        }
        case Op::implies: {
            // Right-associative a => b => c is !a || !b || c.
            auto result = args.back();
            for (std::size_t i = args.size() - 1; i != 0 && result; --i)
                result = -conjunction(args[i - 1], -result);
            return result;
        }
        case Op::equal: {
            // Chainable equality, not a left fold of binary equality.
            auto result = -exclusive_or(args[0], args[1]);
            for (std::size_t i = 2; i < args.size() && result; ++i) {
                const auto pair = -exclusive_or(args[0], args[i]);
                if (!pair) return 0;
                result = conjunction(result, pair);
            }
            return result;
        }
        case Op::and_: case Op::or_: case Op::xor_: {
            auto result = args[0];
            for (std::size_t i = 1; i < args.size() && result; ++i) {
                if (op == Op::and_) result = conjunction(result, args[i]);
                else if (op == Op::or_) result = -conjunction(-result, -args[i]);
                else result = exclusive_or(result, args[i]);
            }
            return result;
        }
        default: return 0;
        }
    }

    // Project a complete signed assignment (1=true, -1=false, indices 1..N)
    // into a named BoolModel and validate it against the original assertions.
    // Shared by the CDCL and DPLL(T) checks; identical to solve()'s model step.
    SolveResult build_model(const std::vector<signed char>& values,
                            const std::vector<const SExpr*>& assertions,
                            WorkBudget& work) const {
        BoolModel model;
        for (const auto& entry : symbols_) {
            if (!work.spend()) return {};
            model.emplace_hint(model.end(), entry.first,
                               values[variable(entry.second)] > 0);
        }
        for (const auto* a : assertions) {
            bool value;
            if (!evaluate(*a, model, value, depth(), &work) || !value) return {};
        }
        return {CheckResult::sat, std::move(model)};
    }


    CheckResult search(const std::vector<Literal>& roots, const std::vector<const SExpr*>& assertions,
                       std::vector<signed char>& assignment,
                       WorkBudget& work) const {
        struct Decision { Literal lit; std::size_t trail_start; bool flipped = false; };
        assignment.assign(variable(variables_) + 1, 0);
        std::vector<Literal> trail;
        std::vector<Decision> decisions;
        auto sign = [](Literal lit) -> signed char { return lit > 0 ? 1 : -1; };
        auto assign = [&](Literal lit) {
            assignment[variable(lit)] = sign(lit);
            trail.push_back(lit);
        };
        // Establish root units once. Their trail entries precede all decisions
        // and therefore survive every backtrack. Validate and charge all root
        // units even if a conflict is already known.
        bool root_conflict = false;
        for (std::size_t i = 0; i < roots.size(); ++i) {
            const auto lit = roots[i];
            if (!work.spend() || !assertions[i] || !lit || lit > variables_ || lit < -variables_)
                return CheckResult::unknown;
            const auto value = assignment[variable(lit)];
            if (value == 0) assign(lit);
            else if (value != sign(lit)) root_conflict = true;
        }
        if (root_conflict) return CheckResult::unsat;
        for (;;) {
            bool conflict = false, changed = false;
            Literal branch = 0;
            for (const auto& clause : clauses_) {
                bool satisfied = false;
                Literal unit = 0;
                bool multiple = false;
                for (const auto lit : clause) {
                    if (!lit) break; // end of this clause's nonzero literals
                    if (!work.spend()) return CheckResult::unknown;
                    const auto value = assignment[variable(lit)];
                    if (value == sign(lit)) { satisfied = true; break; }
                    if (value == 0) {
                        if (!unit) unit = lit;
                        else if (lit != unit) multiple = true;
                    }
                }
                if (satisfied) continue;
                if (!unit) { conflict = true; break; }
                if (!multiple) { assign(unit); changed = true; }
                else if (!branch) branch = unit;
            }
            if (conflict) {
                // Drop decisions whose two branches have both failed.
                while (!decisions.empty()) {
                    auto& d = decisions.back();
                    while (trail.size() > d.trail_start) {
                        if (!work.spend()) return CheckResult::unknown;
                        assignment[variable(trail.back())] = 0;
                        trail.pop_back();
                    }
                    if (!d.flipped) { d.flipped = true; assign(-d.lit); break; }
                    decisions.pop_back();
                }
                if (decisions.empty()) return CheckResult::unsat;
            } else if (!changed) {
                if (!branch) return CheckResult::sat;
                // Choose the first unresolved variable, false first.
                const auto lit = -static_cast<Literal>(variable(branch));
                decisions.push_back({lit, trail.size()});
                assign(lit);
            }
        }
    }

    SatLimits limits_;
    std::size_t literals_left_;
    WorkBudget work_;
    Literal variables_ = 0, truth_ = 0;
    std::map<std::string, Literal, std::less<>> symbols_;
    std::vector<std::string> symbol_order_;
    std::vector<Clause> clauses_;
};
} // namespace sat_detail

/// @implstring Run deterministic CDCL directly on the caller's CNF, with no
/// assertion encoding or variable remapping. Validate the entire input before
/// search, and replay the complete SAT assignment on that input. Duplicate
/// literals and tautologies are admitted. On UNSAT expose the search's learned
/// clauses and final empty clause as a candidate RUP refutation; callers that
/// admit proof evidence must independently replay it against the input CNF.
/// The clause/literal caps bound the original CNF plus learned clauses; the
/// work cap covers input validation, search, and result construction/replay.
/// Errors and exhausted limits carry neither a model nor a proof.
inline CnfCdclResult solve_cnf_cdcl(const CnfClauses& clauses, std::size_t variables,
                                   CnfCdclLimits limits = {}) {
    CnfCdclResult result;
    sat_detail::WorkBudget work{limits.max_work};
    auto finish = [&](CnfCdclStatus status) {
        result.status = status;
        result.stats.steps = limits.max_work - work.remaining;
        if (status != CnfCdclStatus::sat) result.model.clear();
        if (status != CnfCdclStatus::unsat) result.additions.clear();
        return std::move(result);
    };
    if (variables > limits.max_variables || clauses.size() > limits.max_clauses ||
        variables > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        variables > std::numeric_limits<std::size_t>::max() / 2)
        return finish(CnfCdclStatus::resource_limit);
    const auto variable_limit = static_cast<int>(variables);
    sat_detail::CdclRun run{limits, result, limits.max_literals};
    for (const auto& row : clauses) {
        if (row.size() > run.literals_left || !work.spend(row.size() + 1))
            return finish(CnfCdclStatus::resource_limit);
        run.literals_left -= row.size();
        for (auto lit : row)
            if (!lit || lit < -variable_limit || lit > variable_limit)
                return finish(CnfCdclStatus::invalid);
    }
    if (!work.spend(variables + 1)) return finish(CnfCdclStatus::resource_limit);

    switch (sat_detail::cdcl_search(clauses, variables, work, result.model, &run)) {
    case CheckResult::sat:
        if (!work.spend(variables)) return finish(CnfCdclStatus::resource_limit);
        for (std::size_t v = 1; v <= variables; ++v)
            if (result.model[v] != 1 && result.model[v] != -1) return finish(CnfCdclStatus::invalid);
        for (const auto& row : clauses) {
            if (!work.spend(row.size() + 1)) return finish(CnfCdclStatus::resource_limit);
            if (std::none_of(row.begin(), row.end(), [&](int lit) {
                    return result.model[sat_detail::variable(lit)] == (lit > 0 ? 1 : -1);
                })) return finish(CnfCdclStatus::invalid);
        }
        return finish(CnfCdclStatus::sat);
    case CheckResult::unsat:
        if (result.additions.size() >= limits.max_clauses - clauses.size() || !work.spend())
            return finish(CnfCdclStatus::resource_limit);
        result.additions.emplace_back();
        ++result.stats.learned;
        return finish(CnfCdclStatus::unsat);
    case CheckResult::unknown:
        break;
    }
    return finish(run.limited || work.exhausted || !work.remaining ?
                  CnfCdclStatus::resource_limit : CnfCdclStatus::invalid);
}

/// @implstring Bounded deterministic DPLL over a fresh, definitional Tseitin
/// CNF for each check. Takes normalized Core Boolean terms with valid token
/// spellings and canonical variable names (without quoting delimiters).
/// Core Boolean operators and constants cannot be declared as variables.
/// Unsupported terms or exhausted bounds give unknown. SAT models are checked
/// against the original terms. No retained search state or theory solving.
/// Optional bounded CNF refutations are independently checkable; the checker
/// does not verify the source-to-CNF translation. check_certified_ex is an
/// additive sibling using a more efficient (D7) refutation generator and an
/// independent re-check; the original check_certified is unchanged. A separate
/// additive CDCLBoolSolver adds 1-UIP learned clauses, non-chronological
/// backjumping and generic multi-plugin DPLL(T), without altering this class's
/// check/check_certified results.
class BoolSolver {
public:
    static constexpr std::size_t default_max_variables = sat_detail::default_max_variables;
    explicit BoolSolver(std::size_t max_variables = default_max_variables, SatLimits limits = {})
        : max_variables_(max_variables), limits_(limits) {}

    static bool evaluate(const SExpr& e, const BoolModel& model, bool& result) {
        return sat_detail::evaluate(e, model, result, sat_detail::safe_depth);
    }

    // A definitive UNSAT search remains UNSAT if this separately budgeted
    // certificate generation fails; an absent certificate is not a proof.
    CertifiedBoolResult check_certified(const std::vector<std::string>& variables,
                                        const std::vector<SExpr>& assertions,
                                        std::size_t proof_work = 10000000) const {
        CertifiedBoolResult output;
        if (variables.size() > max_variables_) return output;
        sat_detail::Cnf cnf(limits_);
        for (const auto& name : variables)
            if (!cnf.declare_symbol(name, max_variables_)) return output;
        std::vector<sat_detail::Literal> roots;
        std::vector<const SExpr*> originals;
        for (const auto& assertion : assertions) {
            const auto root = cnf.encode_root(assertion);
            if (!root) return output;
            roots.push_back(root);
            originals.push_back(&assertion);
        }
        output.result = cnf.solve(roots, originals);
        if (output.result.status == CheckResult::unsat) {
            output.certificate = cnf.certificate(roots, proof_work);
            if (output.certificate) {
                output.variables = cnf.variable_count();
                output.clauses = cnf.certificate_clauses(roots);
            }
        }
        return output;
    }

    // Additive D7 variant of check_certified. Uses the more efficient
    // certificate_ex generator and independently re-checks every emitted
    // refutation, so more UNSAT checks produce a valid, verifiable certificate
    // (better availability) while exhaustion/incompleteness is NEVER exposed
    // as a proof. The original check_certified is left completely unchanged.
    CertifiedBoolResult check_certified_ex(const std::vector<std::string>& variables,
                                           const std::vector<SExpr>& assertions,
                                           std::size_t proof_work = 10000000) const {
        CertifiedBoolResult output;
        if (variables.size() > max_variables_) return output;
        sat_detail::Cnf cnf(limits_);
        for (const auto& name : variables)
            if (!cnf.declare_symbol(name, max_variables_)) return output;
        std::vector<sat_detail::Literal> roots;
        std::vector<const SExpr*> originals;
        for (const auto& assertion : assertions) {
            const auto root = cnf.encode_root(assertion);
            if (!root) return output;
            roots.push_back(root);
            originals.push_back(&assertion);
        }
        output.result = cnf.solve(roots, originals);
        if (output.result.status == CheckResult::unsat) {
            auto cert = cnf.certificate_ex(roots, proof_work);
            if (cert) {
                output.variables = cnf.variable_count();
                output.clauses = cnf.certificate_clauses(roots);
                const std::size_t check_budget = std::max(proof_work, limits_.max_work);
                if (check_unsat_certificate(output.variables, output.clauses,
                                            *cert, check_budget))
                    output.certificate = std::move(cert);
                else { output.variables = 0; output.clauses.clear(); }
            }
        }
        return output;
    }


    SolveResult check(const std::vector<std::string>& variables, const std::vector<SExpr>& assertions) const {
        if (variables.size() > max_variables_) return {};
        sat_detail::Cnf cnf(limits_);
        for (const auto& name : variables)
            if (!cnf.declare_symbol(name, max_variables_)) return {};
        std::vector<sat_detail::Literal> roots;
        std::vector<const SExpr*> originals;
        for (const auto& a : assertions) {
            const auto root = cnf.encode_root(a);
            if (!root) return {};
            roots.push_back(root);
            originals.push_back(&a);
        }
        return cnf.solve(roots, originals);
    }

private:
    std::size_t max_variables_;
    SatLimits limits_;
};

/// @implstring Additive CDCL solver over the same definitional Tseitin CNF as
/// BoolSolver, adding 1-UIP learned clauses and explicit non-chronological
/// backjumping (sat_detail::cdcl_search). It is deterministic (lowest
/// unassigned variable, false first), so its sat/unsat results and validated
/// SAT models agree with BoolSolver and the reference enumerator; unsupported
/// terms or exhausted bounds give unknown. It additionally offers a generic
/// DPLL(T)-style check that lets MULTIPLE BooleanTheoryPlugin instances (via a
/// TheoryPluginRegistry) participate in one check under the documented
/// combination contract. check_certified uses the more efficient certificate_ex
/// generator (D7) and independently re-checks every emitted refutation, so a
/// missing, exhausted, or failing certificate is NEVER exposed as a proof.
/// All existing symbols and behavior of BoolSolver are unchanged.
class CDCLBoolSolver {
public:
    static constexpr std::size_t default_max_variables = sat_detail::default_max_variables;
    explicit CDCLBoolSolver(std::size_t max_variables = default_max_variables,
                            SatLimits limits = {})
        : max_variables_(max_variables), limits_(limits) {}

    static bool evaluate(const SExpr& e, const BoolModel& model, bool& result) {
        return sat_detail::evaluate(e, model, result, sat_detail::safe_depth);
    }

    // Pure-Boolean CDCL check.
    SolveResult check(const std::vector<std::string>& variables,
                      const std::vector<SExpr>& assertions) const {
        Encoded e = encode(variables, assertions);
        if (!e.ok) return {};
        return e.cnf.solve_cdcl(e.roots, e.originals);
    }

    // Generic DPLL(T)-style check: multiple theory plugins participate.
    // Overload does not disturb the single-plugin path (session.hpp's direct
    // use of ints::Plugin) because it is a distinct, additive entry point.
    SolveResult check(const std::vector<std::string>& variables,
                      const std::vector<SExpr>& assertions,
                      TheoryPluginRegistry& registry) const {
        Encoded e = encode(variables, assertions);
        if (!e.ok) return {};
        return e.cnf.solve_cdcl_with_plugins(e.roots, e.originals, registry);
    }

    // CDCL check with an independently verified UNSAT certificate. The
    // improved certificate_ex generator succeeds for more UNSAT checks (D7);
    // a refutation is exposed only after check_unsat_certificate accepts it.
    CertifiedBoolResult check_certified(const std::vector<std::string>& variables,
                                        const std::vector<SExpr>& assertions,
                                        std::size_t proof_work = 10000000) const {
        CertifiedBoolResult output;
        Encoded e = encode(variables, assertions);
        if (!e.ok) return output;
        output.result = e.cnf.solve_cdcl(e.roots, e.originals);
        if (output.result.status == CheckResult::unsat) {
            auto cert = e.cnf.certificate_ex(e.roots, proof_work);
            if (cert) {
                output.variables = e.cnf.variable_count();
                output.clauses = e.cnf.certificate_clauses(e.roots);
                const std::size_t check_budget =
                    std::max(proof_work, limits_.max_work);
                if (check_unsat_certificate(output.variables, output.clauses,
                                            *cert, check_budget)) {
                    output.certificate = std::move(cert);
                } else {
                    // Never fabricate: drop an unverifiable certificate.
                    output.variables = 0;
                    output.clauses.clear();
                }
            }
        }
        return output;
    }

private:
    struct Encoded {
        sat_detail::Cnf cnf;
        std::vector<sat_detail::Literal> roots;
        std::vector<const SExpr*> originals;
        bool ok = false;
    };
    Encoded encode(const std::vector<std::string>& variables,
                   const std::vector<SExpr>& assertions) const {
        Encoded e{sat_detail::Cnf(limits_), {}, {}, false};
        if (variables.size() > max_variables_) return e;
        for (const auto& name : variables)
            if (!e.cnf.declare_symbol(name, max_variables_)) return e;
        for (const auto& assertion : assertions) {
            const auto root = e.cnf.encode_root(assertion);
            if (!root) return e;
            e.roots.push_back(root);
            e.originals.push_back(&assertion);
        }
        e.ok = true;
        return e;
    }
    std::size_t max_variables_;
    SatLimits limits_;
};


/// Truth-table reference for small differential tests.
class ReferenceBoolSolver {
public:
    explicit ReferenceBoolSolver(std::size_t max_variables = 16) : max_variables_(max_variables) {}

    SolveResult check(const std::vector<std::string>& variables, const std::vector<SExpr>& assertions) const {
        if (variables.size() > max_variables_ || variables.size() >= 63) return {};
        BoolModel model;
        std::vector<BoolModel::iterator> bindings;
        for (const auto& v : variables) {
            if (sat_detail::reserved(v)) return {};
            const auto entry = model.emplace(v, false);
            if (entry.second) bindings.push_back(entry.first);
        }
        for (const auto& a : assertions) {
            bool value;
            if (!BoolSolver::evaluate(a, model, value)) return {};
        }
        const auto count = std::uint64_t{1} << bindings.size();
        for (std::uint64_t bits = 0; bits < count; ++bits) {
            for (std::size_t i = 0; i < bindings.size(); ++i) bindings[i]->second = ((bits >> i) & 1U) != 0;
            bool all = true;
            for (const auto& a : assertions) {
                bool value;
                if (!BoolSolver::evaluate(a, model, value)) return {};
                if (!value) { all = false; break; }
            }
            if (all) return {CheckResult::sat, std::move(model)};
        }
        return {CheckResult::unsat, {}};
    }

private:
    std::size_t max_variables_;
};
} // namespace smtlib2
