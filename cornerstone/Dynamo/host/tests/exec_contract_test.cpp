// ===========================================================================
// exec_contract_test.cpp — execution-contract conformance test (W02).
//
// Checks the obligations of docs/18-execution-contract.md (which refine
// docs/17 §7–§9) against the frozen canonical evaluator `dynamo::sem::eval`:
//
//   * Parallel snapshot evaluation and single evaluation of each child
//   * Parallel write-conflict rule + fail-closed commit discipline
//   * trapped-child suppression
//   * shared, cumulative step budget; budget is not a trap
//   * poison/undefined propagation and the single definition point (freeze)
//   * store-of-undefined (memory and state slots) does not commit
//   * trap stickiness
//
// The suite is *not* weakened to match the engine. A nonconformance is either
// reported as an unregistered violation (test fails) or carried by the pinned
// registry in exec_contract.hpp, which must still reproduce exactly — if the
// engine is fixed, this test fails and demands the registry be updated.
//
// Standalone build (from the Dynamo directory):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/exec_contract_test.cpp -o /tmp/exec_contract_test
// ===========================================================================
#include <dynamo/exec_contract.hpp>

#include <iostream>
#include <string>
#include <vector>

using namespace dynamo::sem;
using namespace dynamo::exec_contract;

static int PASS = 0, FAIL = 0;
static void ck(bool c, const std::string &m) {
    if (c) { ++PASS; std::cout << "[PASS] " << m << "\n"; }
    else   { ++FAIL; std::cout << "[FAIL] " << m << "\n"; }
}

static SemExpr C(long long v, unsigned w = 32) { return e_const(v, w); }
static SemExpr W(const std::string &s, SemExpr v) { return e_state_write(s, std::move(v)); }
static SemExpr R(const std::string &s) { return e_state_read(s, 32); }

int main() {
    std::cout << "=== W02 execution contract: " << kContractProtocol
              << " (contract " << kContractVersion.to_string()
              << ", model " << kModelVersion.to_string() << ") ===\n";

    // ------------------------------------------------------------------
    // 0. Reference rules are evaluator-independent and must hold by
    //    construction: the conflict rule itself is correct.
    // ------------------------------------------------------------------
    {
        MergeResult a = merge_parallel_writes({slot_write("x", 1), slot_write("y", 2)});
        ck(a.ok && !a.conflict && a.merged.slots.size() == 2,
           "reference merge: independent slot writes merge");

        MergeResult b = merge_parallel_writes({slot_write("x", 1), slot_write("x", 1)});
        ck(b.ok && !b.conflict && b.merged.slots.at("x") == 1,
           "reference merge: identical slot values are not a conflict");

        MergeResult d = merge_parallel_writes({slot_write("x", 1), slot_write("x", 2)});
        ck(!d.ok && d.conflict && d.merged.empty(),
           "reference merge: differing slot values conflict and merge nothing");
        ck(d.reason.find(kConflictReason) == 0, "reference merge: conflict reason is documented");

        MergeResult e = merge_parallel_writes({mem_write(0, 7), mem_write(0, 9)});
        ck(!e.ok && e.conflict && e.merged.memory.empty(),
           "reference merge: differing memory values conflict");

        MergeResult f = merge_parallel_writes({});
        ck(f.ok && f.merged.empty(), "reference merge: empty write set is trivially fine");
    }

    // ------------------------------------------------------------------
    // 1. Root cause of the registered defect D-1: a state-diff capture is
    //    lossy, while the reference rule on the *same writes* traps.
    //    (This is what "the defect is in capture, not in the rule" means.)
    // ------------------------------------------------------------------
    {
        MachineState pre;
        pre.slots["x"] = 1;
        MachineState post_same = pre;      // child wrote x = 1 (same as pre)
        MachineState post_diff = pre;
        post_diff.slots["x"] = 2;          // child wrote x = 2

        WriteSet w1 = delta_write_set(pre, post_same);
        WriteSet w2 = delta_write_set(pre, post_diff);
        ck(w1.empty(), "D-1 cause: delta capture cannot see a write equal to the pre-state");
        MergeResult via_delta = merge_parallel_writes({w1, w2});
        ck(via_delta.ok && !via_delta.conflict,
           "D-1 cause: the delta capture makes the real conflict invisible");

        MergeResult via_writes =
            merge_parallel_writes({slot_write("x", 1), slot_write("x", 2)});
        ck(!via_writes.ok && via_writes.conflict,
           "D-1 cause: faithful performed-write capture would trap (rule is correct)");
    }

    // ------------------------------------------------------------------
    // 2. Direct contract assertions (independent of the suite machinery),
    //    one per required area. These use observe() only.
    // ------------------------------------------------------------------
    {
        // 2a. snapshot evaluation: a child never sees a sibling's write.
        MachineState s;
        s.slots["x"] = 1;
        Outcome o = observe(e_parallel({W("y", R("x")), W("x", C(2))}), s);
        ck(!o.trapped && o.slot_is("y", 1) && o.slot_is("x", 2),
           "direct/parallel: children read the pre-state snapshot");
        ck(!s.slots.count("y") && s.slots.at("x") == 1,
           "direct/parallel: observe() does not mutate the caller's seed state");
    }
    {
        // 2b. trapped child suppresses every commit (sibling and own).
        MachineState s;
        Outcome a = observe(e_parallel({e_seq({W("y", C(2))}), e_trap()}), s);
        Outcome b = observe(e_parallel({e_seq({W("y", C(2)), e_trap()})}), s);
        ck(a.trapped && !a.has_slot("y"), "direct/parallel: trapped child suppresses sibling write");
        ck(b.trapped && !b.has_slot("y"), "direct/parallel: trap discards the child's own write");
        ck(a.trap_reason == "explicit trap", "direct/parallel: trap reason is preserved");
    }
    {
        // 2c. shared budget: one counter across children, and it is not a trap.
        SemExpr child = e_bin(Op::Add, C(1), C(2));
        MachineState alone_state;
        const std::size_t alone = observe(e_seq({child}), alone_state).steps;
        MachineState two;
        two.max_steps = alone;
        Outcome two_out = observe(e_parallel({child, child}), two);
        ck(two_out.budget_exhausted && !two_out.defined && !two_out.trapped,
           "direct/budget: two children exhaust a one-child budget (shared counter, not a trap)");
    }
    {
        // 2d. poison/undefined propagation, and freeze as the only definition point.
        MachineState s;
        Outcome a = observe(e_bin(Op::Add, e_poison(32), C(1)), s);
        Outcome b = observe(e_bin(Op::Add, e_undef(32), C(1)), s);
        Outcome f = observe(e_freeze(e_poison(32)), s);
        ck(!a.defined && !a.trapped, "direct/poison: Add(Poison,1) is undefined, not a trap");
        ck(!b.defined && !b.trapped, "direct/undef: Add(Undef,1) is undefined, not a trap");
        ck(f.defined && f.bits == 0, "direct/freeze: Freeze(Poison) == 0 (defined)");
    }
    {
        // 2e. store of undefined never commits, and never destroys live data.
        MachineState s;
        s.memory[0] = 7;
        s.slots["x"] = 3;
        Outcome a = observe(e_store(C(0), e_undef(32)), s);
        Outcome b = observe(e_state_write("x", e_undef(32)), s);
        Outcome c = observe(e_store(e_undef(32), C(5)), s);
        ck(a.memory.at(0) == 7 && !a.trapped, "direct/store: store(undef) preserves the live value");
        ck(b.slots.at("x") == 3, "direct/store: state write(undef) preserves the live value");
        ck(c.memory.size() == 1, "direct/store: store with undef address commits nothing");
    }
    {
        // 2f. trap stickiness on a shared state.
        MachineState st;
        Outcome a = observe_into(e_bin(Op::UDiv, C(1), C(0)), st);
        Outcome b = observe_into(C(3), st);
        ck(a.trapped && a.trap_reason == "division by zero", "direct/trap: division by zero traps");
        ck(b.trapped && !b.defined, "direct/trap: once trapped every later result is undefined");
    }

    // ------------------------------------------------------------------
    // 3. The published obligation suite, run against the canonical engine.
    // ------------------------------------------------------------------
    const std::vector<Probe> probes = canonical_probes();
    const std::vector<KnownDefect> known = canonical_known_defects();

    ck(!probes.empty(), "suite: obligation set is non-empty");
    for (const auto &p : probes) {
        ck(!p.id.empty() && !p.rule.empty() && !p.intent.empty() && p.run && p.violation,
           "suite: probe '" + p.id + "' is well formed");
    }
    {
        std::size_t normative = 0, interpretation = 0;
        for (const auto &p : probes) {
            if (p.grade == RuleGrade::Normative) ++normative; else ++interpretation;
        }
        std::cout << "[info] obligations: " << probes.size() << " (normative="
                  << normative << ", interpretation=" << interpretation
                  << "), pinned known defects=" << known.size() << "\n";
    }

    const SuiteReport report = run_contract_suite(probes, known);

    std::cout << "\n---- contract report ----\n" << report.to_string();

    ck(report.results.size() == probes.size(), "suite: every probe produced a result");
    ck(report.unregistered_violations() == 0,
       "suite: no unregistered contract violation (" +
           std::to_string(report.unregistered_violations()) + ")");
    ck(report.failures.empty(),
       "suite: no registry inconsistency (stale/fixed/changed-shape entries)");
    ck(report.clean(), "suite: report is CLEAN");
    ck(report.known_violations() == known.size(),
       "suite: every pinned known defect reproduced exactly");

    // Defect report, stated explicitly so it cannot be missed in the log.
    std::cout << "\n---- defect report (pinned nonconformances) ----\n";
    for (const auto &r : report.results) {
        if (!r.known_defect) continue;
        std::cout << "DEFECT " << r.id << " [" << r.rule << "]\n"
                  << "  intent  : " << r.intent << "\n"
                  << "  observed: " << r.observed << "\n"
                  << "  detail  : " << r.detail << "\n";
    }
    ck(report.known_violations() > 0,
       "defect report: the D-1 nonconformance is visible in the report (not waived)");

    // Machine-readable evidence must be well formed and carry the protocol.
    {
        const std::string js = report.to_json();
        ck(js.find(std::string("\"protocol\":\"") + kContractProtocol) != std::string::npos,
           "suite: JSON report carries the contract protocol id");
        dynamo::sem::json::J parsed = dynamo::sem::json::parse(js);
        ck(parsed.str("protocol") == kContractProtocol, "suite: JSON report round-trips");
        ck(parsed.boolean("clean") == report.clean(), "suite: JSON 'clean' matches the report");
    }

    // ------------------------------------------------------------------
    // 4. Non-vacuity: a broken evaluator must be REJECTED. A green suite that
    //    also passes mutants would be evidence of nothing.
    // ------------------------------------------------------------------
    {
        // Mutant M1: drops the trap flag (traps become "undefined only").
        Evaluator m1 = [](const SemExpr &e, MachineState st,
                          const SemanticModel *m) {
            Outcome o = canonical_evaluator(e, std::move(st), m);
            o.trapped = false;
            o.trap_reason.clear();
            return o;
        };
        const SuiteReport r1 =
            run_contract_suite(probes, known, m1, "mutant(drop-trap)");
        ck(!r1.clean(), "non-vacuity: mutant 'drop-trap' is rejected");
        bool caught = false;
        for (const auto &r : r1.results)
            if (r.id == "parallel.trap.suppresses-sibling-writes" &&
                r.outcome == CheckOutcome::Violate)
                caught = true;
        ck(caught, "non-vacuity: mutant 'drop-trap' violates trapped-child suppression");

        // Mutant M2: manufactures a defined value for everything.
        Evaluator m2 = [](const SemExpr &e, MachineState st,
                          const SemanticModel *m) {
            Outcome o = canonical_evaluator(e, std::move(st), m);
            o.defined = true;
            if (o.width == 0) o.width = 32;
            return o;
        };
        const SuiteReport r2 =
            run_contract_suite(probes, known, m2, "mutant(always-defined)");
        ck(!r2.clean(), "non-vacuity: mutant 'always-defined' is rejected");
        bool caught_undef = false, caught_void = false;
        for (const auto &r : r2.results) {
            if ((r.id == "undef.arith-propagates" || r.id == "poison.is-undefined") &&
                r.outcome == CheckOutcome::Violate)
                caught_undef = true;
            if (r.id == "parallel.value.mixed-void" &&
                r.outcome == CheckOutcome::Violate)
                caught_void = true;
        }
        ck(caught_undef, "non-vacuity: mutant 'always-defined' violates undefinedness propagation");
        ck(caught_void, "non-vacuity: mutant 'always-defined' violates the void-value reading");
        std::cout << "[info] mutant rejection: drop-trap unregistered="
                  << r1.unregistered_violations()
                  << ", always-defined unregistered="
                  << r2.unregistered_violations() << "\n";
    }

    std::cout << "\n==== EXEC CONTRACT: PASS=" << PASS << " FAIL=" << FAIL << " ====\n";
    return FAIL == 0 ? 0 : 1;
}
