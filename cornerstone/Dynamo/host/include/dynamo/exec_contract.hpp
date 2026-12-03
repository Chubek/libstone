#ifndef DYNAMO_EXEC_CONTRACT_HPP
#define DYNAMO_EXEC_CONTRACT_HPP

// ===========================================================================
// Dynamo execution contract — formal, checkable obligations for the abstract
// machine of `dynamo.semantic-model/v1`.
//
// Normative specification:
//   * docs/17-bitvector-semantics.md  §7 (undefinedness/poison/trap/budget),
//     §8 (machine state), §9 (parallel / simultaneous update) — authoritative;
//   * docs/18-execution-contract.md   — this header's normative refinement:
//     write-set capture rules, the documented interpretations I-1/I-2, the
//     conformance-suite protocol and the pinned nonconformance registry.
//
// This header deliberately does NOT re-implement the canonical evaluator. It
// provides three things:
//
//   1. OBSERVABLE PROJECTION (`Outcome`, `observe`/`observe_into`). One
//      execution is reduced to a deterministic, printable record so that ANY
//      engine (canonical `sem::eval`, W03's independent oracle, an SMT-backed
//      evaluator, a future native interpreter) can be compared against the
//      same contract without sharing implementation.
//
//   2. REFERENCE RULES for simultaneous update (`WriteSet`,
//      `merge_parallel_writes`, `apply_write_set`). These encode docs/17
//      §9.2–§9.3 independently of any evaluator, so a disagreement can be
//      attributed to the *rule* or to the *capture* rather than to "the code".
//
//   3. A PLUGGABLE CONFORMANCE SUITE (`Probe`, `SuiteReport`,
//      `run_contract_suite`) plus a PINNED KNOWN-DEFECT REGISTRY. A violation
//      that is not registered is a failure. A registered violation must still
//      reproduce *exactly* (same `Outcome::signature()`): if the engine gets
//      fixed the suite fails until the registry is updated, so a nonconformance
//      can never be silently absorbed and no probe can be weakened to green.
//
// Header-only, standard library only. Requires dynamo/semantic.hpp (frozen).
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {
namespace exec_contract {

// --------------------------------------------------------------------------
// 1. Versioning
// --------------------------------------------------------------------------
inline constexpr const char *kContractProtocol = "dynamo.execution-contract/v1";
inline constexpr sem::Version kContractVersion{1, 0, 0};

// The contract refines a semantic model generation. Refuse to pretend that a
// different major.minor model line is covered by these obligations.
inline bool model_supported(const sem::Version &v) {
    return v.compatible_with(sem::kModelVersion);
}

// docs/17 §9.3: the exact trap reason the canonical engine must set for a
// simultaneous-update conflict.
inline constexpr const char *kConflictReason = "parallel write conflict";

// --------------------------------------------------------------------------
// 2. Observable projection of one execution
// --------------------------------------------------------------------------
// Everything an external consumer (or an independent oracle) is allowed to
// observe about one evaluation. Deliberately a *copy*: the seed state is never
// mutated by `observe` (use `observe_into` for deliberately sequential probes
// such as trap stickiness).
struct Outcome {
    bool defined = false;          // a bit pattern exists for the result
    std::uint64_t bits = 0;        // result bits (already masked by the engine)
    unsigned width = 0;            // result width; 0 == void/statement
    bool trapped = false;
    std::string trap_reason;
    bool budget_exhausted = false;
    std::size_t steps = 0;         // cumulative step count (§7 shared counter)
    std::map<std::uint64_t, std::uint64_t> memory;
    std::map<std::string, std::uint64_t> slots;
    // Committed-write log carried by `MachineState` (docs/17 §9.2). It is the
    // capture mechanism `Parallel` uses, and it is observable, so the contract
    // can state obligations about *what was written* rather than only about the
    // resulting memory/slot contents. Append-only for the life of the state:
    // consumers that want one construct's writes must take a base offset first
    // (which is exactly what `Parallel` does).
    std::vector<sem::WriteRecord> write_log;

    bool value_is(std::uint64_t expect) const { return defined && bits == expect; }
    bool slot_is(const std::string &name, std::uint64_t expect) const {
        auto it = slots.find(name);
        return it != slots.end() && it->second == expect;
    }
    bool has_slot(const std::string &name) const { return slots.count(name) != 0; }

    // Log introspection (docs/18 §5.2). Records are appended in commit order.
    std::size_t log_size() const { return write_log.size(); }
    std::size_t logs_for_memory(std::uint64_t addr) const {
        std::size_t n = 0;
        for (const auto &w : write_log)
            if (w.is_memory && w.address == addr) ++n;
        return n;
    }
    std::size_t logs_for_slot(const std::string &name) const {
        std::size_t n = 0;
        for (const auto &w : write_log)
            if (!w.is_memory && w.slot == name) ++n;
        return n;
    }
    // Last logged value for a location; `found` reports whether it was written.
    std::uint64_t last_logged(bool is_memory, std::uint64_t addr,
                              const std::string &slot, bool &found) const {
        std::uint64_t v = 0;
        found = false;
        for (const auto &w : write_log) {
            if (is_memory ? (w.is_memory && w.address == addr)
                          : (!w.is_memory && w.slot == slot)) {
                v = w.value;
                found = true;
            }
        }
        return v;
    }

    // Deterministic, compact, printable identity of this observation. Used as
    // the pinned evidence for a registered nonconformance, so it must stay
    // stable (sorted maps, fixed field order, log order preserved exactly).
    std::string signature() const {
        std::string r = "defined=" + std::to_string(defined ? 1 : 0);
        r += " bits=" + std::to_string(bits);
        r += " w=" + std::to_string(width);
        r += " trap=" + std::to_string(trapped ? 1 : 0);
        if (trapped) r += " reason=" + sem::quote(trap_reason);
        r += " budget=" + std::to_string(budget_exhausted ? 1 : 0);
        r += " steps=" + std::to_string(steps);
        r += " mem={";
        bool first = true;
        for (const auto &kv : memory) {
            if (!first) r += ",";
            first = false;
            r += std::to_string(kv.first) + ":" + std::to_string(kv.second);
        }
        r += "} slots={";
        first = true;
        for (const auto &kv : slots) {
            if (!first) r += ",";
            first = false;
            r += kv.first + ":" + std::to_string(kv.second);
        }
        r += "} log=[";
        first = true;
        for (const auto &w : write_log) {
            if (!first) r += ",";
            first = false;
            r += (w.is_memory ? "m" + std::to_string(w.address) : "s" + w.slot);
            r += "=" + std::to_string(w.value);
        }
        return r + "]";
    }
};

inline Outcome project(const sem::EvalResult &r, const sem::MachineState &st) {
    Outcome o;
    o.defined = r.defined;
    o.bits = r.defined ? r.value.bits : 0;
    o.width = r.defined ? r.value.width : 0;
    o.trapped = st.trapped;
    o.trap_reason = st.trap_reason;
    o.budget_exhausted = st.budget_exhausted;
    o.steps = st.steps;
    o.memory = st.memory;
    o.slots = st.slots;
    o.write_log = st.write_log;
    return o;
}

// Evaluate `e` against a *copy* of `seed`; the caller's seed is untouched.
inline Outcome observe_into(const sem::SemExpr &e, sem::MachineState &st,
                            const sem::SemanticModel *model = nullptr,
                            const std::map<std::string, sem::Value> &env = {}) {
    const sem::EvalResult r = sem::eval(e, env, st, model);
    return project(r, st);
}

inline Outcome observe(const sem::SemExpr &e, sem::MachineState seed,
                       const sem::SemanticModel *model = nullptr) {
    return observe_into(e, seed, model);
}

// --------------------------------------------------------------------------
// 3. Reference rules for simultaneous update (docs/17 §9.2–§9.3)
// --------------------------------------------------------------------------
// A write set records the writes a child *performs*, keyed by masked address /
// slot name. This is the contract-level notion; how an engine captures it is
// the engine's business, but it MUST be faithful (see delta_write_set below).
struct WriteSet {
    std::map<std::uint64_t, std::uint64_t> memory;
    std::map<std::string, std::uint64_t> slots;

    bool empty() const { return memory.empty() && slots.empty(); }
    std::size_t size() const { return memory.size() + slots.size(); }
    std::string to_string() const {
        std::string r = "mem{";
        bool first = true;
        for (const auto &kv : memory) {
            if (!first) r += ",";
            first = false;
            r += std::to_string(kv.first) + ":" + std::to_string(kv.second);
        }
        r += "} slots{";
        first = true;
        for (const auto &kv : slots) {
            if (!first) r += ",";
            first = false;
            r += kv.first + ":" + std::to_string(kv.second);
        }
        return r + "}";
    }
};

inline WriteSet mem_write(std::uint64_t addr, std::uint64_t value) {
    WriteSet w;
    w.memory[addr] = value;
    return w;
}
inline WriteSet slot_write(std::string name, std::uint64_t value) {
    WriteSet w;
    w.slots[std::move(name)] = value;
    return w;
}

struct MergeResult {
    bool ok = true;        // no conflict: `merged` may be committed
    bool conflict = false; // docs/17 §9.3 triggered
    std::string reason;    // diagnostic ("" when ok)
    WriteSet merged;       // empty on conflict (fail-closed)
};

// docs/17 §9.3: two children writing the same memory address or state slot to
// DIFFERENT values is a conflict; identical values are not. §9.3 also demands
// fail-closed behaviour: on conflict NOTHING is committed, so `merged` is
// cleared and the caller must trap instead of applying it.
inline MergeResult merge_parallel_writes(const std::vector<WriteSet> &sets) {
    MergeResult out;
    for (const auto &w : sets) {
        for (const auto &kv : w.memory) {
            auto it = out.merged.memory.find(kv.first);
            if (it != out.merged.memory.end() && it->second != kv.second) {
                out.ok = false;
                out.conflict = true;
                out.reason = std::string(kConflictReason) + " at memory[" +
                             std::to_string(kv.first) + "]: " +
                             std::to_string(it->second) + " != " +
                             std::to_string(kv.second);
                out.merged = WriteSet{};
                return out;
            }
            out.merged.memory[kv.first] = kv.second;
        }
        for (const auto &kv : w.slots) {
            auto it = out.merged.slots.find(kv.first);
            if (it != out.merged.slots.end() && it->second != kv.second) {
                out.ok = false;
                out.conflict = true;
                out.reason = std::string(kConflictReason) + " at slots[" +
                             kv.first + "]: " + std::to_string(it->second) +
                             " != " + std::to_string(kv.second);
                out.merged = WriteSet{};
                return out;
            }
            out.merged.slots[kv.first] = kv.second;
        }
    }
    return out;
}

// Apply a conflict-free write set atomically (map assignment only; there is no
// partial-application window once the set has been validated).
inline void apply_write_set(sem::MachineState &st, const WriteSet &w) {
    for (const auto &kv : w.memory) st.memory[kv.first] = kv.second;
    for (const auto &kv : w.slots) st.slots[kv.first] = kv.second;
}

// --------------------------------------------------------------------------
// 4. Why a state diff is NOT a capture (historical defect D-1, fixed)
// --------------------------------------------------------------------------
// `delta_write_set` computes the difference between two states. It is kept as
// the counter-example that motivated the write log:
//
//   A write whose value equals the pre-state value is INVISIBLE here, yet it is
//   still a write. docs/17 §9.3 speaks of the values children *write*, not of
//   the values they *change the state to*, so a delta-based capture cannot
//   implement §9.3 faithfully: with pre-state x == 1,
//   `Parallel([write x 1, write x 2])` must trap (1 != 2) but a delta capture
//   sees only {x:2} and would commit.
//
// Master c7c88e088 replaced the diff with an explicit committed-write log
// (`MachineState::write_log`), so the canonical engine now conforms
// (docs/18 §8). This helper remains as documentation of the failure mode and
// for reasoning about engines that still diff states; it is never used to judge
// the canonical engine.
inline WriteSet delta_write_set(const sem::MachineState &pre,
                                const sem::MachineState &post) {
    WriteSet w;
    for (const auto &kv : post.memory) {
        auto it = pre.memory.find(kv.first);
        if (it == pre.memory.end() || it->second != kv.second)
            w.memory[kv.first] = kv.second;
    }
    for (const auto &kv : post.slots) {
        auto it = pre.slots.find(kv.first);
        if (it == pre.slots.end() || it->second != kv.second)
            w.slots[kv.first] = kv.second;
    }
    return w;
}

// --------------------------------------------------------------------------
// 5. Conformance suite
// --------------------------------------------------------------------------
// `Normative`   : docs/17 states the rule; a violation is a defect.
// `Interpretation`: docs/17 is silent/ambiguous; docs/18 records the chosen v1
//                 reading and this probe pins it (reported to A00, not claimed
//                 as derived from docs/17).
enum class RuleGrade { Normative, Interpretation };
inline std::string_view rule_grade_name(RuleGrade g) {
    return g == RuleGrade::Normative ? "normative" : "interpretation";
}

enum class CheckOutcome { Conform, Violate };

// An evaluator under test. Default is the canonical engine; W03's oracle or any
// other engine can be substituted without editing this header.
using Evaluator =
    std::function<Outcome(const sem::SemExpr &, sem::MachineState,
                          const sem::SemanticModel *)>;

inline Outcome canonical_evaluator(const sem::SemExpr &e, sem::MachineState st,
                                   const sem::SemanticModel *model) {
    return observe(e, std::move(st), model);
}

struct Probe {
    std::string id;         // stable probe identity (registry key)
    std::string rule;       // docs reference, e.g. "docs/17 §9.3"
    std::string intent;     // one-line statement of the obligation
    RuleGrade grade = RuleGrade::Normative;
    // Runs the probe (may need several observations, e.g. budget comparison or
    // trap stickiness) and returns the observations to judge.
    std::function<std::vector<Outcome>(const Evaluator &)> run;
    // "" == conforms; otherwise a diagnostic explaining the violation.
    std::function<std::string(const std::vector<Outcome> &)> violation;
};

// Convenience constructor for the common single-observation probe.
inline Probe make_single(std::string id, std::string rule, std::string intent,
                         RuleGrade grade, sem::SemExpr expr,
                         sem::MachineState seed,
                         std::function<std::string(const Outcome &)> judge,
                         const sem::SemanticModel *model = nullptr) {
    Probe p;
    p.id = std::move(id);
    p.rule = std::move(rule);
    p.intent = std::move(intent);
    p.grade = grade;
    p.run = [expr, seed, model](const Evaluator &ev) {
        std::vector<Outcome> outs;
        outs.push_back(ev(expr, seed, model));
        return outs;
    };
    p.violation = [judge](const std::vector<Outcome> &outs) -> std::string {
        if (outs.empty()) return "probe produced no observation";
        return judge(outs.front());
    };
    return p;
}

// A pinned, known nonconformance. `observed` is the exact
// `Outcome::signature()` recorded when the defect was characterised: a
// different wrong behaviour is a *changed* defect and fails the suite.
struct KnownDefect {
    std::string probe_id;
    std::string summary;
    std::string rule;
    std::string observed;
};

struct ProbeResult {
    std::string id;
    std::string rule;
    std::string intent;
    RuleGrade grade = RuleGrade::Normative;
    CheckOutcome outcome = CheckOutcome::Conform;
    bool known_defect = false;
    std::string detail;   // violation diagnostic ("" when conforming)
    std::string observed; // Outcome::signature() of the first observation
    std::string pinned;   // registry signature when known_defect
};

struct SuiteReport {
    std::vector<ProbeResult> results;
    std::vector<std::string> failures; // registry/consistency failures
    std::string evaluator_name = "canonical(sem::eval)";

    std::size_t conforming() const {
        std::size_t n = 0;
        for (const auto &r : results) if (r.outcome == CheckOutcome::Conform) ++n;
        return n;
    }
    std::size_t known_violations() const {
        std::size_t n = 0;
        for (const auto &r : results) if (r.known_defect) ++n;
        return n;
    }
    std::size_t unregistered_violations() const {
        std::size_t n = 0;
        for (const auto &r : results)
            if (r.outcome == CheckOutcome::Violate && !r.known_defect) ++n;
        return n;
    }
    bool clean() const { return failures.empty() && unregistered_violations() == 0; }

    std::string to_string() const {
        std::string s = "== execution contract " + std::string(kContractProtocol) +
                        " vs " + evaluator_name + " ==\n";
        for (const auto &r : results) {
            const char *tag = r.outcome == CheckOutcome::Conform
                                  ? "CONFORM "
                                  : (r.known_defect ? "DEFECT* " : "VIOLATE ");
            s += std::string(tag) + r.id + " [" +
                 std::string(rule_grade_name(r.grade)) + " " + r.rule + "] ";
            s += r.outcome == CheckOutcome::Conform ? r.intent : r.detail;
            if (r.outcome == CheckOutcome::Violate) s += "\n           observed: " + r.observed;
            s += "\n";
        }
        for (const auto &f : failures) s += std::string("FAILURE ") + f + "\n";
        s += "== total=" + std::to_string(results.size()) +
             " conform=" + std::to_string(conforming()) +
             " known_defect=" + std::to_string(known_violations()) +
             " unregistered=" + std::to_string(unregistered_violations()) +
             " registry_failures=" + std::to_string(failures.size()) +
             (clean() ? " CLEAN" : " NOT-CLEAN") + " ==\n";
        return s;
    }

    // Deterministic machine-readable report (archivable as evidence).
    std::string to_json() const {
        sem::json::J root = sem::json::J::O();
        root.obj.emplace_back("protocol", sem::json::J::S(kContractProtocol));
        root.obj.emplace_back("contract_version",
                              sem::json::J::S(kContractVersion.to_string()));
        root.obj.emplace_back("model_version",
                              sem::json::J::S(sem::kModelVersion.to_string()));
        root.obj.emplace_back("evaluator", sem::json::J::S(evaluator_name));
        sem::json::J arr = sem::json::J::A();
        for (const auto &r : results) {
            sem::json::J j = sem::json::J::O();
            j.obj.emplace_back("id", sem::json::J::S(r.id));
            j.obj.emplace_back("rule", sem::json::J::S(r.rule));
            j.obj.emplace_back("grade",
                               sem::json::J::S(std::string(rule_grade_name(r.grade))));
            j.obj.emplace_back("outcome", sem::json::J::S(
                r.outcome == CheckOutcome::Conform ? "conform" : "violate"));
            j.obj.emplace_back("known_defect", sem::json::J::B(r.known_defect));
            j.obj.emplace_back("detail", sem::json::J::S(r.detail));
            j.obj.emplace_back("observed", sem::json::J::S(r.observed));
            arr.arr.push_back(std::move(j));
        }
        root.obj.emplace_back("probes", std::move(arr));
        sem::json::J fails = sem::json::J::A();
        for (const auto &f : failures) fails.arr.push_back(sem::json::J::S(f));
        root.obj.emplace_back("failures", std::move(fails));
        root.obj.emplace_back("clean", sem::json::J::B(clean()));
        return sem::json::write(root);
    }
};

// Runs every probe. Classification rules (see docs/18 §7):
//   * conforms, no registry entry           -> Conform
//   * conforms, registry entry present      -> FAILURE "defect no longer reproduces"
//   * violates, registry entry, same shape  -> Violate + known_defect (pinned)
//   * violates, registry entry, other shape -> FAILURE "defect shape changed"
//   * violates, no registry entry           -> Violate (unregistered -> NOT CLEAN)
//   * registry entry without a probe        -> FAILURE "stale registry entry"
// Duplicate probe ids are a suite construction error and are reported too.
inline SuiteReport run_contract_suite(const std::vector<Probe> &probes,
                                      const std::vector<KnownDefect> &known,
                                      Evaluator ev = Evaluator(canonical_evaluator),
                                      const std::string &evaluator_name =
                                          "canonical(sem::eval)") {
    SuiteReport rep;
    rep.evaluator_name = evaluator_name;

    std::map<std::string, const KnownDefect *> registry;
    for (const auto &k : known) {
        if (!registry.emplace(k.probe_id, &k).second)
            rep.failures.push_back("duplicate registry entry for probe '" +
                                   k.probe_id + "'");
    }

    std::set<std::string> seen;
    std::set<std::string> used_registry;
    for (const auto &p : probes) {
        if (p.id.empty()) {
            rep.failures.push_back("probe with empty id");
            continue;
        }
        if (!seen.insert(p.id).second) {
            rep.failures.push_back("duplicate probe id '" + p.id + "'");
            continue;
        }
        if (!p.run || !p.violation) {
            rep.failures.push_back("probe '" + p.id + "' has no run/judge function");
            continue;
        }
        ProbeResult r;
        r.id = p.id;
        r.rule = p.rule;
        r.intent = p.intent;
        r.grade = p.grade;

        std::vector<Outcome> outs = p.run(ev);
        if (outs.empty()) {
            rep.failures.push_back("probe '" + p.id + "' produced no observation");
            continue;
        }
        r.observed = outs.front().signature();
        const std::string why = p.violation(outs);

        auto reg = registry.find(p.id);
        if (reg != registry.end()) used_registry.insert(p.id);
        if (why.empty()) {
            r.outcome = CheckOutcome::Conform;
            if (reg != registry.end())
                rep.failures.push_back(
                    "probe '" + p.id + "' now CONFORMS but is registered as a "
                    "known defect (" + reg->second->summary +
                    ") — the defect appears fixed: remove the registry entry "
                    "instead of leaving a stale waiver");
        } else {
            r.outcome = CheckOutcome::Violate;
            r.detail = why;
            if (reg != registry.end()) {
                if (reg->second->observed == r.observed) {
                    r.known_defect = true;
                    r.pinned = reg->second->observed;
                } else {
                    rep.failures.push_back(
                        "probe '" + p.id + "' violates the contract but the "
                        "observed behaviour changed shape — pinned '" +
                        reg->second->observed + "' observed '" + r.observed +
                        "' (re-characterise the defect, do not widen the pin)");
                }
            }
        }
        rep.results.push_back(std::move(r));
    }
    for (const auto &k : known)
        if (!used_registry.count(k.probe_id))
            rep.failures.push_back("stale registry entry '" + k.probe_id +
                                   "' has no matching probe");
    return rep;
}

// --------------------------------------------------------------------------
// 6. The published obligation set (docs/18 §5)
// --------------------------------------------------------------------------
namespace detail {

inline sem::SemExpr c(long long v, unsigned w = 32) { return sem::e_const(v, w); }
inline sem::SemExpr rd(const std::string &slot, unsigned w = 32) {
    return sem::e_state_read(slot, w);
}
inline sem::SemExpr wr(const std::string &slot, sem::SemExpr v) {
    return sem::e_state_write(slot, std::move(v));
}
inline sem::SemExpr st(std::uint64_t addr, sem::SemExpr v, unsigned aw = 32) {
    return sem::e_store(c(static_cast<long long>(addr), aw), std::move(v));
}
inline sem::SemExpr ld(std::uint64_t addr, unsigned w = 32) {
    return sem::e_load(w, c(static_cast<long long>(addr), 32));
}
inline sem::SemExpr udiv0(sem::SemExpr a) {
    return sem::e_bin(sem::Op::UDiv, std::move(a), c(0));
}
inline bool any_mem(const Outcome &o) { return !o.memory.empty(); }

} // namespace detail

// Small, immutable operation models used by the call/recursion obligations
// (docs/17 §7: `max_call_depth` bounds recursion, not AST depth).
inline const sem::SemanticModel &contract_models() {
    static const sem::SemanticModel m = [] {
        sem::SemanticModel mm("exec-contract-models");
        sem::OperationDecl inc{};
        inc.name = "inc";
        inc.representation = "custom";
        inc.operands = {{"x", sem::t_int(32)}};
        inc.results = {{"r", sem::t_int(32)}};
        inc.semantics = sem::e_bin(sem::Op::Add, sem::e_var("x", 32), sem::e_const(1, 32));
        (void)mm.add_operation(inc);

        sem::OperationDecl rec{};
        rec.name = "rec";
        rec.representation = "custom";
        rec.operands = {{"x", sem::t_int(32)}};
        rec.results = {{"r", sem::t_int(32)}};
        rec.semantics = sem::e_call("rec", {sem::e_var("x", 32)});
        (void)mm.add_operation(rec);

        sem::OperationDecl down{};
        down.name = "down";
        down.representation = "custom";
        down.operands = {{"x", sem::t_int(32)}};
        down.results = {{"r", sem::t_int(32)}};
        down.semantics = sem::e_select(
            sem::e_bin(sem::Op::Eq, sem::e_var("x", 32), sem::e_const(0, 32)),
            sem::e_const(0, 32),
            sem::e_call("down", {sem::e_bin(sem::Op::Sub, sem::e_var("x", 32),
                                           sem::e_const(1, 32))}));
        (void)mm.add_operation(down);

        sem::OperationDecl setx{};
        setx.name = "setx";
        setx.representation = "custom";
        setx.operands = {{"v", sem::t_int(32)}};
        setx.semantics = sem::e_state_write("x", sem::e_var("v", 32));
        (void)mm.add_operation(setx);
        return mm;
    }();
    return m;
}

inline std::vector<Probe> canonical_probes() {
    using detail::c;
    using detail::ld;
    using detail::rd;
    using detail::st;
    using detail::udiv0;
    using detail::wr;

    std::vector<Probe> ps;
    const std::string R9_1 = "docs/17 §9.1";
    const std::string R9_2 = "docs/17 §9.2";
    const std::string R9_3 = "docs/17 §9.3";
    const std::string R9_4 = "docs/17 §9.4";
    const std::string R9_5 = "docs/17 §9.5";
    const std::string R9_6 = "docs/17 §9.6";
    const std::string R7 = "docs/17 §7";
    const std::string R8 = "docs/17 §8";

    // ---------------- snapshot evaluation (§9.1) --------------------------
    ps.push_back(make_single(
        "parallel.snapshot.slot-read", R9_1,
        "every child reads the immutable pre-state, not a sibling's write",
        RuleGrade::Normative,
        sem::e_parallel({wr("y", rd("x")), wr("x", c(2))}),
        [] {
            sem::MachineState s;
            s.slots["x"] = 1;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "unexpected trap: " + o.trap_reason;
            if (!o.slot_is("y", 1))
                return "child read a sibling's write instead of the pre-state "
                       "(expected y=1 from pre-state x=1)";
            if (!o.slot_is("x", 2)) return "sibling write x=2 did not commit";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.snapshot.memory-read", R9_1,
        "memory reads inside children observe the pre-state snapshot",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({st(0, c(9))}), wr("r", ld(0))}),
        [] {
            sem::MachineState s;
            s.memory[0] = 7;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "unexpected trap: " + o.trap_reason;
            if (!o.slot_is("r", 7))
                return "child observed the sibling's store (expected r=7 from "
                       "pre-state mem[0]=7)";
            auto it = o.memory.find(0);
            if (it == o.memory.end() || it->second != 9)
                return "sibling store mem[0]=9 did not commit";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.order-independence", R9_1,
        "independent writes yield the same final state in either child order",
        RuleGrade::Normative,
        sem::e_parallel({wr("y", c(2)), wr("x", c(1))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "unexpected trap: " + o.trap_reason;
            if (!o.slot_is("x", 1) || !o.slot_is("y", 2))
                return "independent writes did not both commit";
            return "";
        }));

    {   // exactly-once evaluation: a doubly evaluated child would double the
        // step count of an otherwise identical Seq. Step accounting is not a
        // contract constant (§7), the *equality* is the obligation.
        sem::SemExpr child = sem::e_bin(sem::Op::Add, c(1), c(2));
        Probe p;
        p.id = "parallel.eval-once";
        p.rule = R9_1;
        p.intent = "each child is evaluated exactly once (step counts match Seq)";
        p.grade = RuleGrade::Normative;
        p.run = [child](const Evaluator &ev) {
            std::vector<Outcome> outs;
            outs.push_back(ev(sem::e_parallel({child, child}), sem::MachineState{}, nullptr));
            outs.push_back(ev(sem::e_seq({child, child}), sem::MachineState{}, nullptr));
            return outs;
        };
        p.violation = [](const std::vector<Outcome> &o) -> std::string {
            if (o.size() != 2) return "probe needs two observations";
            if (o[0].steps != o[1].steps)
                return "Parallel consumed " + std::to_string(o[0].steps) +
                       " steps for two children vs " + std::to_string(o[1].steps) +
                       " for the same children under Seq: a child was evaluated "
                       "more than once (or not at all)";
            return "";
        };
        ps.push_back(std::move(p));
    }

    // ---------------- conflict rule (§9.2–§9.3) --------------------------
    ps.push_back(make_single(
        "parallel.conflict.slot", R9_3,
        "two children writing one slot to different values trap, no commit",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1)), wr("x", c(2))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "conflicting slot writes did not trap";
            if (o.trap_reason != kConflictReason)
                return "trap reason is '" + o.trap_reason + "', expected '" +
                       kConflictReason + "'";
            if (o.has_slot("x")) return "writes committed despite the conflict (fail-closed violated)";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.conflict.memory", R9_3,
        "two children writing one address to different values trap, no commit",
        RuleGrade::Normative,
        sem::e_parallel({st(4, c(1)), st(4, c(2))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "conflicting memory writes did not trap";
            if (o.trap_reason != kConflictReason)
                return "trap reason is '" + o.trap_reason + "', expected '" +
                       kConflictReason + "'";
            if (detail::any_mem(o)) return "memory committed despite the conflict (fail-closed violated)";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.conflict.identical-ok", R9_3,
        "identical values are not a conflict (fresh location)",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1)), wr("x", c(1))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "identical writes trapped: " + o.trap_reason;
            if (!o.slot_is("x", 1)) return "identical writes did not commit x=1";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.conflict.identical-ok-preexisting", R9_3,
        "identical values are not a conflict (location already holds that value)",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1)), wr("x", c(1))}),
        [] {
            sem::MachineState s;
            s.slots["x"] = 1;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "identical writes trapped: " + o.trap_reason;
            if (!o.slot_is("x", 1)) return "x is not 1 after identical writes";
            return "";
        }));

    // The three following probes are the D-1 nonconformance: the write values
    // differ (docs/17 §9.3 => trap) but one of them equals the pre-state value,
    // so a delta-based capture cannot see it.
    ps.push_back(make_single(
        "parallel.conflict.preexisting-equal-first", R9_3,
        "write(x,1) vs write(x,2) conflict even when x already equals 1",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1)), wr("x", c(2))}),
        [] {
            sem::MachineState s;
            s.slots["x"] = 1;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.trapped)
                return "conflict missed: both children wrote x (1 and 2) but no "
                       "trap was raised (observed final x=" +
                       std::to_string(o.has_slot("x") ? o.slots.at("x") : 0) + ")";
            if (o.trap_reason != kConflictReason)
                return "trapped for the wrong reason: '" + o.trap_reason + "'";
            if (!o.slot_is("x", 1)) return "the pre-state value x=1 was not preserved";
            if (!o.write_log.empty()) return "writes were logged despite the conflict (fail-closed violated)";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.conflict.preexisting-equal-second", R9_3,
        "write(x,2) vs write(x,1) conflict even when x already equals 1",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(2)), wr("x", c(1))}),
        [] {
            sem::MachineState s;
            s.slots["x"] = 1;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.trapped)
                return "conflict missed: both children wrote x (2 and 1) but no "
                       "trap was raised (observed final x=" +
                       std::to_string(o.has_slot("x") ? o.slots.at("x") : 0) + ")";
            if (o.trap_reason != kConflictReason)
                return "trapped for the wrong reason: '" + o.trap_reason + "'";
            if (!o.slot_is("x", 1)) return "the pre-state value x=1 was not preserved";
            if (!o.write_log.empty()) return "writes were logged despite the conflict (fail-closed violated)";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.conflict.memory-preexisting", R9_3,
        "store(0,7) vs store(0,9) conflict even when mem[0] already equals 7",
        RuleGrade::Normative,
        sem::e_parallel({st(0, c(7)), st(0, c(9))}),
        [] {
            sem::MachineState s;
            s.memory[0] = 7;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.trapped)
                return "conflict missed: both children stored to address 0 (7 and "
                       "9) but no trap was raised";
            if (o.trap_reason != kConflictReason)
                return "trapped for the wrong reason: '" + o.trap_reason + "'";
            auto it = o.memory.find(0);
            if (it == o.memory.end() || it->second != 7)
                return "the pre-state value mem[0]=7 was not preserved";
            if (!o.write_log.empty()) return "writes were logged despite the conflict (fail-closed violated)";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.conflict.fail-closed", R9_3,
        "a conflict suppresses the independent siblings' writes too",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1)), wr("y", c(2)), wr("x", c(3))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "three-way conflict did not trap";
            if (o.has_slot("x") || o.has_slot("y"))
                return "some writes committed despite the conflict (fail-closed violated)";
            if (!o.write_log.empty())
                return "some writes were logged despite the conflict (fail-closed violated)";
            return "";
        }));

    // ---------------- trapped-child suppression (§9.4) -------------------
    ps.push_back(make_single(
        "parallel.trap.suppresses-sibling-writes", R9_4,
        "a trapped child suppresses a sibling's otherwise valid write",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("y", c(2))}), sem::e_trap()}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "trapped child did not trap the construct";
            if (o.has_slot("y")) return "sibling write committed despite the trap";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.trap.suppresses-own-writes", R9_4,
        "a child that writes and then traps commits nothing of its own",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("y", c(2)), sem::e_trap()})}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "trap did not propagate";
            if (o.has_slot("y")) return "write preceding the trap committed";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.trap.order-independent", R9_4,
        "the trapping child suppresses sibling writes regardless of order",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_trap(), wr("y", c(2))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "trap in the first child did not propagate";
            if (o.has_slot("y")) return "write committed despite the earlier trap";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.trap.div-zero-in-child", R9_4,
        "an arithmetic trap inside a child traps the whole construct",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("y", c(1)), udiv0(c(1))})}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "division by zero in a child did not trap";
            if (o.trap_reason != "division by zero")
                return "trap reason is '" + o.trap_reason +
                       "', expected 'division by zero'";
            if (o.has_slot("y")) return "write preceding the trap committed";
            return "";
        }));

    // ---------------- shared step budget (§7, §9.1) ----------------------
    {   // Children share ONE cumulative counter: a budget that is sufficient
        // for one child alone must be exhausted by two children.
        sem::SemExpr child = sem::e_bin(sem::Op::Add, c(1), c(2));
        Probe p;
        p.id = "parallel.budget.shared-cumulative";
        p.rule = R9_1;
        p.intent = "children consume one shared, cumulative step budget";
        p.grade = RuleGrade::Normative;
        p.run = [child](const Evaluator &ev) {
            // Budget that suffices for one child in the same wrapper shape.
            sem::MachineState probe_state;
            const std::size_t alone = ev(sem::e_seq({child}), probe_state, nullptr).steps;
            std::vector<Outcome> outs;
            sem::MachineState a;
            a.max_steps = alone;
            outs.push_back(ev(sem::e_parallel({child, child}), a, nullptr));
            sem::MachineState b;
            b.max_steps = alone;
            outs.push_back(ev(sem::e_seq({child}), b, nullptr));
            return outs;
        };
        p.violation = [](const std::vector<Outcome> &o) -> std::string {
            if (o.size() != 2) return "probe needs two observations";
            if (!o[1].defined || o[1].budget_exhausted)
                return "control observation failed: one child alone does not fit "
                       "its own step budget";
            if (!o[0].budget_exhausted)
                return "two children stayed within a budget that only fits one: "
                       "the counter is not shared";
            if (o[0].defined) return "budget exhaustion produced a defined result";
            return "";
        };
        ps.push_back(std::move(p));
    }

    ps.push_back(make_single(
        "parallel.budget.exhaustion-suppresses-writes", R7,
        "budget exhaustion inside a Parallel yields undefined and commits nothing",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1)),
                         sem::e_bin(sem::Op::Add, c(1), c(2)),
                         sem::e_bin(sem::Op::Add, c(1), c(2)),
                         sem::e_bin(sem::Op::Add, c(1), c(2))}),
        [] {
            sem::MachineState s;
            s.max_steps = 4;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.budget_exhausted) return "shared budget was not exhausted";
            if (o.defined) return "exhausted evaluation produced a defined result";
            if (o.has_slot("x")) return "writes committed after budget exhaustion";
            if (o.trapped) return "budget exhaustion was reported as a trap";
            return "";
        }));

    {   // Budget exhaustion is not a trap and stays sticky (§7).
        Probe p;
        p.id = "budget.sticky";
        p.rule = R7;
        p.intent = "an exhausted budget stays sticky: every later result is undefined";
        p.grade = RuleGrade::Normative;
        p.run = [](const Evaluator &ev) {
            sem::MachineState st;
            st.max_steps = 1;
            std::vector<Outcome> outs;
            outs.push_back(observe_into(sem::e_bin(sem::Op::Add, c(1), c(2)), st, nullptr));
            (void)ev; // the shared state is the point of this probe
            outs.push_back(observe_into(c(3), st, nullptr));
            return outs;
        };
        p.violation = [](const std::vector<Outcome> &o) -> std::string {
            if (o.size() != 2) return "probe needs two observations";
            if (!o[0].budget_exhausted) return "max_steps=1 did not exhaust the budget";
            if (o[0].defined) return "exhausted evaluation produced a defined result";
            if (!o[1].budget_exhausted) return "budget flag was cleared by a later evaluation";
            if (o[1].defined) return "a later evaluation produced a defined result after exhaustion";
            if (o[1].trapped) return "budget exhaustion was reported as a trap";
            return "";
        };
        ps.push_back(std::move(p));
    }

    // ---------------- value rule (§9.5–§9.6) ----------------------------
    ps.push_back(make_single(
        "parallel.value.last-child", R9_6,
        "a conflict-free Parallel of values yields the last child's value",
        RuleGrade::Normative,
        sem::e_parallel({c(1), c(2)}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.defined) return "Parallel of two defined values is undefined";
            if (o.bits != 2 || o.width != 32)
                return "expected the last child's value 2 (w=32), got " +
                       std::to_string(o.bits) + " (w=" + std::to_string(o.width) + ")";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.value.mixed-void", R9_5,
        "v1 reading I-2: a statement (void) child makes the construct value-less",
        RuleGrade::Interpretation,
        sem::e_parallel({wr("y", c(2)), c(5)}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "unexpected trap: " + o.trap_reason;
            if (o.defined)
                return "construct with a void child produced a value (v1 reading "
                       "I-2 says it must not)";
            if (!o.slot_is("y", 2)) return "the defined child's write did not commit";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.empty", R9_6,
        "an empty Parallel has no value and no effect",
        RuleGrade::Normative,
        sem::e_parallel({}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "empty Parallel produced a value";
            if (o.trapped) return "empty Parallel trapped";
            if (!o.memory.empty() || !o.slots.empty()) return "empty Parallel wrote state";
            return "";
        }));

    // ---------------- undefinedness / poison (§7) -----------------------
    ps.push_back(make_single(
        "undef.arith-propagates", R7,
        "a defined parent never manufactures a value from an undefined operand",
        RuleGrade::Normative,
        sem::e_bin(sem::Op::Add, sem::e_undef(32), c(1)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "Add(Undef,1) produced a defined value";
            if (o.trapped) return "undefinedness was reported as a trap";
            return "";
        }));

    ps.push_back(make_single(
        "undef.unary", R7,
        "unary operations propagate undefinedness",
        RuleGrade::Normative,
        sem::e_unary(sem::Op::Neg, sem::e_undef(32)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "Neg(Undef) produced a defined value";
            return "";
        }));

    ps.push_back(make_single(
        "undef.compare", R7,
        "comparisons propagate undefinedness (no predicate is invented)",
        RuleGrade::Normative,
        sem::e_cmp(sem::Op::Eq, sem::e_undef(32), c(1)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "Eq(Undef,1) produced a predicate";
            return "";
        }));

    ps.push_back(make_single(
        "undef.select-condition", R7,
        "an undefined select condition yields undefined (no branch is chosen)",
        RuleGrade::Normative,
        sem::e_select(sem::e_undef(1), c(1), c(2)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "Select(Undef,1,2) produced a defined value";
            return "";
        }));

    ps.push_back(make_single(
        "poison.is-undefined", R7,
        "Poison is undefined in v1 and propagates like Undef",
        RuleGrade::Normative,
        sem::e_bin(sem::Op::Add, sem::e_poison(32), c(1)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "Add(Poison,1) produced a defined value";
            if (o.trapped) return "poison was reported as a trap";
            return "";
        }));

    ps.push_back(make_single(
        "poison.freeze-defines", R7,
        "freeze is the only operation that turns Poison into a defined value (0)",
        RuleGrade::Normative,
        sem::e_freeze(sem::e_poison(32)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.defined) return "Freeze(Poison) is undefined";
            if (o.bits != 0) return "Freeze(Poison) != 0";
            if (o.trapped) return "freeze trapped";
            return "";
        }));

    ps.push_back(make_single(
        "undef.freeze-defines", R7,
        "freeze is the only operation that turns Undef into a defined value (0)",
        RuleGrade::Normative,
        sem::e_freeze(sem::e_undef(64)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.defined) return "Freeze(Undef) is undefined";
            if (o.bits != 0) return "Freeze(Undef) != 0";
            return "";
        }));

    // I-1: undefinedness is a property of the *value*; docs/17 §9.4 lists only
    // traps (and §9.3 conflicts) as suppressing commits. A defined sibling
    // write therefore still commits while the construct's result is undefined.
    ps.push_back(make_single(
        "parallel.undef.child-result", R9_5,
        "v1 reading I-1: an undefined child makes the result undefined but does "
        "not suppress a defined sibling's write",
        RuleGrade::Interpretation,
        sem::e_parallel({wr("y", c(2)), sem::e_undef(32)}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "undefinedness was reported as a trap";
            if (o.defined) return "undefined child produced a defined result";
            if (!o.slot_is("y", 2))
                return "defined sibling write was suppressed by an undefined child "
                       "(v1 reading I-1 commits it)";
            return "";
        }));

    ps.push_back(make_single(
        "parallel.undef.poison-first", R9_5,
        "v1 reading I-1: poison in a leading child does not suppress later writes",
        RuleGrade::Interpretation,
        sem::e_parallel({sem::e_poison(32), wr("y", c(4))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "poison child produced a defined result";
            if (!o.slot_is("y", 4))
                return "later child's write was suppressed by poison (v1 reading "
                       "I-1 commits it)";
            return "";
        }));

    ps.push_back(make_single(
        "select.lazy", R7,
        "Select evaluates only the chosen arm (an untaken Trap does not trap)",
        RuleGrade::Normative,
        sem::e_select(c(1, 1), c(5), sem::e_trap()),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "Select trapped from the untaken arm";
            if (!o.value_is(5)) return "Select(1,5,Trap) != 5";
            return "";
        }));

    // ---------------- trap stickiness (§7) ------------------------------
    {
        Probe p;
        p.id = "trap.sticky";
        p.rule = R7;
        p.intent = "once trapped, every later evaluation is undefined";
        p.grade = RuleGrade::Normative;
        p.run = [](const Evaluator &ev) {
            sem::MachineState st;
            std::vector<Outcome> outs;
            outs.push_back(observe_into(udiv0(c(1)), st, nullptr));
            (void)ev;
            outs.push_back(observe_into(sem::e_load(32, c(0)), st, nullptr));
            return outs;
        };
        p.violation = [](const std::vector<Outcome> &o) -> std::string {
            if (o.size() != 2) return "probe needs two observations";
            if (!o[0].trapped) return "division by zero did not trap";
            if (o[0].trap_reason != "division by zero")
                return "trap reason is '" + o[0].trap_reason + "'";
            if (!o[1].trapped) return "trap flag was cleared by a later evaluation";
            if (o[1].defined) return "a later evaluation returned a defined value after a trap";
            return "";
        };
        ps.push_back(std::move(p));
    }

    // ---------------- store of undefined (§8) ---------------------------
    ps.push_back(make_single(
        "store.undef-value-no-commit", R8,
        "a store of an undefined value does not commit (live value preserved)",
        RuleGrade::Normative,
        sem::e_store(c(0), sem::e_undef(32)),
        [] {
            sem::MachineState s;
            s.memory[0] = 7;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "a store of an undefined value trapped";
            auto it = o.memory.find(0);
            if (it == o.memory.end()) return "previous memory content was removed";
            if (it->second != 7) return "memory was overwritten with an undefined value";
            return "";
        }));

    ps.push_back(make_single(
        "store.undef-value-no-create", R8,
        "a store of an undefined value creates no new location",
        RuleGrade::Normative,
        sem::e_store(c(4), sem::e_undef(32)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (detail::any_mem(o)) return "an undefined value was committed to memory";
            return "";
        }));

    ps.push_back(make_single(
        "store.undef-address-no-commit", R8,
        "a store with an undefined address commits nothing",
        RuleGrade::Normative,
        sem::e_store(sem::e_undef(32), c(5)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (detail::any_mem(o)) return "a store with an undefined address committed";
            if (o.defined) return "a store produced a value";
            if (o.trapped) return "a store with an undefined address trapped";
            return "";
        }));

    ps.push_back(make_single(
        "statewrite.undef-no-commit", R8,
        "a state slot write of an undefined value does not commit",
        RuleGrade::Normative,
        sem::e_state_write("x", sem::e_undef(32)),
        [] {
            sem::MachineState s;
            s.slots["x"] = 3;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.slot_is("x", 3)) return "slot x was overwritten by an undefined write";
            return "";
        }));

    ps.push_back(make_single(
        "statewrite.undef-inside-parallel", R8,
        "an undefined slot write inside a Parallel commits nothing",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({sem::e_state_write("x", sem::e_undef(32))})}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.has_slot("x")) return "an undefined value was committed from a Parallel child";
            if (o.trapped) return "an undefined value was reported as a trap";
            return "";
        }));

    ps.push_back(make_single(
        "store.defined-commits", R8,
        "a store of a defined value commits at the masked address",
        RuleGrade::Normative,
        sem::e_store(c(4), c(9)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            auto it = o.memory.find(4);
            if (it == o.memory.end()) return "defined store did not commit";
            if (it->second != 9) return "defined store committed the wrong value";
            if (o.defined) return "a store produced a value (it is a statement)";
            return "";
        }));

    ps.push_back(make_single(
        "load.zero-init", R8,
        "memory is zero-initialised: an unwritten address loads 0",
        RuleGrade::Normative,
        sem::e_load(32, c(0)),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.defined) return "loading unwritten memory is undefined";
            if (o.bits != 0) return "loading unwritten memory did not yield 0";
            return "";
        }));

    // ---------------- committed-write log (docs/17 §9.2) ----------------
    // docs/17 §9.2 is normative about the capture mechanism: writes are recorded
    // in an explicit log (not inferred from a state diff), sequential writes to
    // one location inside a child collapse to the last value, and writes from a
    // nested Parallel are logged when that construct commits so an enclosing
    // Parallel observes them.
    ps.push_back(make_single(
        "log.single-child-unchanged-slot", R9_2,
        "a write of the value already held still counts as a write (one child, no conflict)",
        RuleGrade::Normative,
        sem::e_parallel({wr("x", c(1))}),
        [] {
            sem::MachineState s;
            s.slots["x"] = 1;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "a lone unchanged write trapped: " + o.trap_reason;
            if (!o.slot_is("x", 1)) return "x is not 1 after the write";
            if (o.logs_for_slot("x") != 1)
                return "the unchanged write was not logged exactly once (a "
                       "value-based capture would log it zero times)";
            bool found = false;
            if (o.last_logged(false, 0, "x", found) != 1 || !found)
                return "the logged value is not 1";
            return "";
        }));

    ps.push_back(make_single(
        "log.single-child-unchanged-memory", R9_2,
        "an unchanged memory store still counts as a write (one child, no conflict)",
        RuleGrade::Normative,
        sem::e_parallel({st(0, c(3))}),
        [] {
            sem::MachineState s;
            s.memory[0] = 3;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "a lone unchanged store trapped: " + o.trap_reason;
            auto it = o.memory.find(0);
            if (it == o.memory.end() || it->second != 3) return "mem[0] is not 3";
            if (o.logs_for_memory(0) != 1)
                return "the unchanged store was not logged exactly once";
            return "";
        }));

    ps.push_back(make_single(
        "log.seq-collapse", R9_2,
        "sequential writes to one location inside a child collapse to the last value",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("x", c(1)), wr("x", c(2))}), wr("y", c(3))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "sequential intra-child writes produced a conflict: " + o.trap_reason;
            if (!o.slot_is("x", 2)) return "x is not the child's last value 2";
            if (!o.slot_is("y", 3)) return "sibling write y=3 did not commit";
            if (o.log_size() != 2)
                return "commit log has " + std::to_string(o.log_size()) +
                       " records; a collapsed write set commits one record per location";
            if (o.logs_for_slot("x") != 1 || o.logs_for_slot("y") != 1)
                return "a location was logged more than once by the commit";
            bool found = false;
            if (o.last_logged(false, 0, "x", found) != 2) return "logged x is not 2";
            return "";
        }));

    ps.push_back(make_single(
        "log.nested-parallel", R9_2,
        "writes committed by a nested Parallel are observed (once) by the enclosing one",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({sem::e_parallel({wr("a", c(1))}), wr("b", c(2))})}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "nested commit trapped: " + o.trap_reason;
            if (!o.slot_is("a", 1) || !o.slot_is("b", 2))
                return "a nested Parallel's write was not carried into the enclosing construct";
            if (o.log_size() != 2)
                return "nested writes were logged " + std::to_string(o.log_size()) +
                       " times (expected exactly one record per location)";
            if (o.logs_for_slot("a") != 1 || o.logs_for_slot("b") != 1)
                return "a location was duplicated in the log by nesting";
            return "";
        }));

    ps.push_back(make_single(
        "log.call-writes-captured", R9_2,
        "writes performed inside a Call are captured by the enclosing Parallel",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_call("setx", {c(7)}), wr("y", c(1))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "call write trapped: " + o.trap_reason;
            if (!o.slot_is("x", 7) || !o.slot_is("y", 1))
                return "the call's write was not captured/committed";
            if (o.log_size() != 2) return "expected two committed writes in the log";
            return "";
        },
        &contract_models()));

    ps.push_back(make_single(
        "log.trapped-child-discards-writes", R9_4,
        "a trapped child's already-performed writes are not logged/committed",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("y", c(2)), sem::e_trap()}), wr("z", c(3))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "trap did not propagate";
            if (o.has_slot("y") || o.has_slot("z")) return "a write committed despite the trap";
            if (!o.write_log.empty())
                return "the write log is non-empty after a trap: a pre-trap write leaked";
            return "";
        }));

    ps.push_back(make_single(
        "log.nested-commit-in-trapped-child", R9_4,
        "a nested Parallel's commit inside a subsequently trapped child is discarded",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({sem::e_parallel({wr("x", c(1))}), sem::e_trap()}),
                         wr("z", c(3))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "trap did not propagate";
            if (o.has_slot("x") || o.has_slot("z")) return "a write committed despite the trap";
            if (!o.write_log.empty())
                return "a nested commit leaked into the log through the trapping child";
            return "";
        }));

    ps.push_back(make_single(
        "log.budget-child-discards-writes", R7,
        "writes performed before budget exhaustion are not logged/committed",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("y", c(2)), c(1), c(2), c(3)}), wr("z", c(3))}),
        [] {
            sem::MachineState s;
            s.max_steps = 4;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.budget_exhausted) return "budget was not exhausted";
            if (o.has_slot("y") || o.has_slot("z")) return "a write committed after exhaustion";
            if (!o.write_log.empty()) return "the write log is non-empty after exhaustion";
            return "";
        }));

    ps.push_back(make_single(
        "log.store-undefined-not-logged", R8,
        "a store of an undefined value logs nothing (it never committed)",
        RuleGrade::Normative,
        sem::e_store(c(0), sem::e_undef(32)),
        [] {
            sem::MachineState s;
            s.memory[0] = 7;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.trapped) return "a store of an undefined value trapped";
            if (!o.write_log.empty()) return "an uncommitted store appeared in the write log";
            auto it = o.memory.find(0);
            if (it == o.memory.end() || it->second != 7) return "the live value was destroyed";
            return "";
        }));

    ps.push_back(make_single(
        "log.append-not-reset", R9_2,
        "the log is append-only: a new commit is appended after pre-existing records",
        RuleGrade::Interpretation,
        sem::e_parallel({wr("x", c(1))}),
        [] {
            sem::MachineState s;
            s.memory[9] = 5;
            s.write_log.push_back(sem::WriteRecord{true, 9, std::string{}, 5});
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (o.log_size() != 2)
                return "expected the historical record plus the new commit, got " +
                       std::to_string(o.log_size()) + " record(s)";
            const sem::WriteRecord &first = o.write_log.front();
            if (!first.is_memory || first.address != 9 || first.value != 5)
                return "the pre-existing log record was destroyed or reordered";
            bool found = false;
            if (o.last_logged(false, 0, "x", found) != 1 || !found)
                return "the new commit was not appended";
            return "";
        }));

    ps.push_back(make_single(
        "log.no-rollback-after-commit", R9_3,
        "a completed Parallel's commit is not rolled back by a later trap",
        RuleGrade::Interpretation,
        sem::e_seq({sem::e_parallel({wr("x", c(1))}), sem::e_trap()}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "the trailing trap did not fire";
            if (!o.slot_is("x", 1))
                return "the earlier commit was rolled back by a later trap (fail-closed "
                       "governs a construct's own write set, not completed commits)";
            if (o.log_size() != 1) return "the committed write is missing from the log";
            return "";
        }));

    {   // Determinism is a project invariant (docs/12): identical input, identical
        // outcome -- including the committed-write log.
        sem::SemExpr expr = sem::e_parallel(
            {sem::e_seq({wr("x", c(1)), wr("x", c(2))}), wr("y", c(3))});
        Probe p;
        p.id = "log.deterministic";
        p.rule = "docs/12 invariants";
        p.intent = "evaluating the same construct twice yields the same outcome and log";
        p.grade = RuleGrade::Normative;
        p.run = [expr](const Evaluator &ev) {
            std::vector<Outcome> outs;
            outs.push_back(ev(expr, sem::MachineState{}, nullptr));
            outs.push_back(ev(expr, sem::MachineState{}, nullptr));
            return outs;
        };
        p.violation = [](const std::vector<Outcome> &o) -> std::string {
            if (o.size() != 2) return "probe needs two observations";
            if (o[0].signature() != o[1].signature())
                return "two identical evaluations differ:\n  " + o[0].signature() +
                       "\n  " + o[1].signature();
            return "";
        };
        ps.push_back(std::move(p));
    }

    // ---------------- freeze must not launder failures (docs/17 §7) ------
    ps.push_back(make_single(
        "freeze.does-not-launder-trap", R7,
        "freeze(Undef) == 0 but freeze(Trap) stays undefined and trapped",
        RuleGrade::Normative,
        sem::e_freeze(sem::e_trap()),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "freeze swallowed the trap";
            if (o.trap_reason != "explicit trap") return "trap reason was lost";
            if (o.defined) return "freeze manufactured a value from a trap";
            return "";
        }));

    ps.push_back(make_single(
        "freeze.does-not-launder-div0", R7,
        "freeze(div-by-zero) stays undefined and trapped",
        RuleGrade::Normative,
        sem::e_freeze(sem::e_bin(sem::Op::UDiv, c(1), c(0))),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "freeze swallowed the division-by-zero trap";
            if (o.trap_reason != "division by zero") return "trap reason was lost";
            if (o.defined) return "freeze manufactured a value from a trap";
            return "";
        }));

    ps.push_back(make_single(
        "freeze.does-not-launder-budget", R7,
        "freeze(.) stays undefined when the step budget is exhausted",
        RuleGrade::Normative,
        sem::e_freeze(c(1)),
        [] {
            sem::MachineState s;
            s.max_steps = 1;
            return s;
        }(),
        [](const Outcome &o) -> std::string {
            if (!o.budget_exhausted) return "budget was not exhausted";
            if (o.defined) return "freeze manufactured a value from budget exhaustion";
            if (o.trapped) return "budget exhaustion was reported as a trap";
            return "";
        }));

    ps.push_back(make_single(
        "freeze.in-child-no-launder", R7,
        "a laundering freeze inside a child cannot hide a trap from Parallel",
        RuleGrade::Normative,
        sem::e_parallel({sem::e_seq({wr("y", c(1)), sem::e_freeze(sem::e_trap())}),
                         wr("z", c(2))}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.trapped) return "the trap was laundered away by freeze";
            if (o.has_slot("y") || o.has_slot("z")) return "a write committed despite the trap";
            if (!o.write_log.empty()) return "the write log is non-empty after a trap";
            return "";
        }));

    // ---------------- call depth bounds recursion (docs/17 §7) ----------
    {   // A deeply nested (non-recursive) expression must still evaluate: the
        // depth limit is on active calls, not on AST depth.
        sem::SemExpr e = sem::e_call("inc", {c(41)});
        for (int i = 0; i < 40; ++i) e = sem::e_unary(sem::Op::Neg, e);
        Probe p;
        p.id = "call.deep-nesting-not-recursion";
        p.rule = R7;
        p.intent = "a deeply nested non-recursive expression is not cut by max_call_depth";
        p.grade = RuleGrade::Normative;
        const sem::SemanticModel *m = &contract_models();
        p.run = [e, m](const Evaluator &ev) {
            std::vector<Outcome> outs;
            outs.push_back(ev(e, sem::MachineState{}, m));
            return outs;
        };
        p.violation = [](const std::vector<Outcome> &o) -> std::string {
            if (o.empty()) return "probe produced no observation";
            if (!o[0].defined)
                return "a call at AST depth 41 was rejected: max_call_depth was "
                       "applied to AST depth instead of active recursion";
            if (o[0].bits != 42) return "inc(41) under 40 negations is not 42 (mod 2^32)";
            return "";
        };
        ps.push_back(std::move(p));
    }

    ps.push_back(make_single(
        "call.recursion-bounded", R7,
        "unbounded recursion terminates as undefined (not a trap, no crash)",
        RuleGrade::Normative,
        sem::e_call("rec", {c(1)}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (o.defined) return "unbounded recursion produced a value";
            if (o.trapped) return "recursion depth was reported as a trap";
            return "";
        },
        &contract_models()));

    ps.push_back(make_single(
        "call.recursion-within-depth", R7,
        "recursion below max_call_depth still evaluates",
        RuleGrade::Normative,
        sem::e_call("down", {c(5)}),
        sem::MachineState{},
        [](const Outcome &o) -> std::string {
            if (!o.defined) return "a 6-deep recursion (limit 32) was rejected";
            if (o.bits != 0) return "down(5) is not 0";
            return "";
        },
        &contract_models()));

    return ps;
}

// The pinned nonconformance registry.
//
// Round 1 carried three entries for defect D-1 (delta-based write capture hid a
// write whose value equalled the pre-state, so a real §9.3 conflict was not
// detected). Master c7c88e088 replaced the diff with the committed-write log in
// `MachineState`, and those three probes now CONFORM, so the registry is empty.
//
// The mechanism is kept (and exercised by the test against deliberately stale /
// wrong-shape entries) so a future nonconformance cannot be absorbed silently:
// an entry whose probe conforms fails the suite, and an entry whose wrong
// behaviour changed shape fails the suite. Re-adding an entry is a *waiver* and
// must be justified in docs/18, not a way to make the suite green.
inline std::vector<KnownDefect> canonical_known_defects() {
    return {};
}

} // namespace exec_contract
} // namespace dynamo

#endif // DYNAMO_EXEC_CONTRACT_HPP
