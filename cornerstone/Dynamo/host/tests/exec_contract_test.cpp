// ===========================================================================
// exec_contract_test.cpp — execution-contract conformance test (W02).
//
// Checks the obligations of docs/18-execution-contract.md (refining docs/17
// §7–§9) against the canonical evaluator `dynamo::sem::eval`:
//
//   * Parallel snapshot evaluation and single evaluation of each child
//   * committed-write-log capture (unchanged values, Seq collapse, nesting,
//     calls) and write-conflict rule + fail-closed commit discipline
//   * trapped-child / budget-exhaustion suppression (including writes made
//     before the failure, and writes committed by a nested Parallel)
//   * shared, cumulative step budget; budget is not a trap
//   * poison/undefined propagation, and freeze as the only definition point
//     that does NOT launder traps or budget exhaustion
//   * store-of-undefined (memory and state slots) does not commit or log
//   * trap stickiness; call depth bounds recursion, not AST depth
//
// The suite is never weakened to match the engine: a violation is either
// unregistered (test fails) or carried by the pinned registry in
// exec_contract.hpp, which must reproduce exactly. Since master c7c88e088 fixed
// D-1, the registry is empty and the previously failing obligations are now
// *expected conformance* — asserted explicitly below.
//
// Standalone build (from the Dynamo directory):
//   g++ -std=c++20 -O1 -Wall -Wextra -Werror -I host/include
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
static SemExpr S(std::uint64_t addr, SemExpr v) { return e_store(C((long long)addr), std::move(v)); }

// Find a probe result by id in a report.
static const ProbeResult *find(const SuiteReport &rep, const std::string &id) {
    for (const auto &r : rep.results) if (r.id == id) return &r;
    return nullptr;
}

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
    // 1. Why the capture must be a log, not a state diff (historical D-1).
    //    `delta_write_set` is the counter-example, kept for reasoning about
    //    engines that diff states; the canonical engine no longer does.
    // ------------------------------------------------------------------
    {
        MachineState pre;
        pre.slots["x"] = 1;
        MachineState post_same = pre;      // a child wrote x = 1 (same as pre)
        MachineState post_diff = pre;
        post_diff.slots["x"] = 2;          // a child wrote x = 2

        WriteSet w1 = delta_write_set(pre, post_same);
        WriteSet w2 = delta_write_set(pre, post_diff);
        ck(w1.empty(), "D-1 rationale: a diff cannot see a write equal to the pre-state");
        MergeResult via_delta = merge_parallel_writes({w1, w2});
        ck(via_delta.ok && !via_delta.conflict,
           "D-1 rationale: a diff-based capture would hide the conflict");

        MergeResult via_writes =
            merge_parallel_writes({slot_write("x", 1), slot_write("x", 2)});
        ck(!via_writes.ok && via_writes.conflict,
           "D-1 rationale: the performed-write rule rejects the same writes");
    }

    // ------------------------------------------------------------------
    // 2. Direct contract assertions (independent of the suite machinery),
    //    one block per required area. These use observe() only.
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
        ck(a.write_log.empty() && b.write_log.empty(),
           "direct/parallel: a trap logs no writes");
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
        // 2e. store of undefined never commits, never logs, never destroys data.
        MachineState s;
        s.memory[0] = 7;
        s.slots["x"] = 3;
        Outcome a = observe(S(0, e_undef(32)), s);
        Outcome b = observe(e_state_write("x", e_undef(32)), s);
        Outcome c = observe(e_store(e_undef(32), C(5)), s);
        ck(a.memory.at(0) == 7 && !a.trapped, "direct/store: store(undef) preserves the live value");
        ck(b.slots.at("x") == 3, "direct/store: state write(undef) preserves the live value");
        ck(c.memory.size() == 1, "direct/store: store with undef address commits nothing");
        ck(a.write_log.empty() && b.write_log.empty() && c.write_log.empty(),
           "direct/store: uncommitted stores never reach the write log");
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
    // 2g. D-1 regression, now EXPECTED CONFORMANCE (master c7c88e088):
    //     writes are captured by the committed-write log, so a write of the
    //     value already held is still a write and still conflicts.
    // ------------------------------------------------------------------
    {
        MachineState a;
        a.slots["x"] = 1;
        Outcome o = observe(e_parallel({W("x", C(1)), W("x", C(2))}), a);
        ck(o.trapped && o.trap_reason == kConflictReason,
           "D-1 fixed: Parallel([x:=1, x:=2]) with x==1 traps 'parallel write conflict'");
        ck(o.slot_is("x", 1) && o.write_log.empty(),
           "D-1 fixed: the conflict commits and logs nothing (pre-state preserved)");
    }
    {
        MachineState a;
        a.slots["x"] = 1;
        Outcome o = observe(e_parallel({W("x", C(2)), W("x", C(1))}), a);
        ck(o.trapped && o.trap_reason == kConflictReason,
           "D-1 fixed: the same conflict is detected with the pre-state-equal write second");
        ck(o.slot_is("x", 1) && o.write_log.empty(), "D-1 fixed: reversed order commits nothing");
    }
    {
        MachineState a;
        a.memory[0] = 7;
        Outcome o = observe(e_parallel({S(0, C(7)), S(0, C(9))}), a);
        ck(o.trapped && o.trap_reason == kConflictReason,
           "D-1 fixed: the memory-location conflict is detected too");
        ck(o.memory.at(0) == 7 && o.write_log.empty(), "D-1 fixed: memory conflict commits nothing");
    }
    {
        // A lone child writing the value already held must NOT trap, and the
        // write must be visible in the log (it is a write, not a no-op).
        MachineState a;
        a.slots["x"] = 1;
        Outcome o = observe(e_parallel({W("x", C(1))}), a);
        ck(!o.trapped && o.slot_is("x", 1), "D-1 fixed: a single unchanged slot write does not trap");
        ck(o.logs_for_slot("x") == 1, "D-1 fixed: the unchanged slot write is logged exactly once");

        MachineState b;
        b.memory[0] = 3;
        Outcome p = observe(e_parallel({S(0, C(3))}), b);
        ck(!p.trapped && p.memory.at(0) == 3,
           "D-1 fixed: a single unchanged memory store does not trap");
        ck(p.logs_for_memory(0) == 1, "D-1 fixed: the unchanged store is logged exactly once");
    }
    {
        // Seq writes inside one child are captured and collapse to the last
        // value (docs/17 §9.2), with no self-conflict.
        MachineState a;
        Outcome o = observe(e_parallel({e_seq({W("x", C(1)), W("x", C(2))}), W("y", C(3))}), a);
        ck(!o.trapped && o.slot_is("x", 2) && o.slot_is("y", 3),
           "write log: Seq writes inside a child are captured (last value wins)");
        bool found = false;
        ck(o.log_size() == 2 && o.logs_for_slot("x") == 1 &&
               o.last_logged(false, 0, "x", found) == 2,
           "write log: the collapsed child commit logs one record per location");
    }
    {
        // A nested Parallel's commit is observed by the enclosing construct,
        // exactly once (docs/17 §9.2).
        MachineState a;
        Outcome o = observe(
            e_parallel({e_seq({e_parallel({W("a", C(1))}), W("b", C(2))})}), a);
        ck(!o.trapped && o.slot_is("a", 1) && o.slot_is("b", 2),
           "write log: a nested Parallel's writes reach the enclosing Parallel");
        ck(o.log_size() == 2 && o.logs_for_slot("a") == 1 && o.logs_for_slot("b") == 1,
           "write log: nested commits are logged once, not duplicated");
    }
    {
        // Writes performed before a child traps (including a nested commit)
        // must not leak into the parent's log or state.
        MachineState a;
        Outcome o = observe(
            e_parallel({e_seq({e_parallel({W("x", C(1))}), W("y", C(2)), e_trap()}),
                        W("z", C(3))}),
            a);
        ck(o.trapped, "write log: trap propagates out of the child");
        ck(o.slots.empty() && o.write_log.empty(),
           "write log: pre-trap and nested-commit writes are discarded on trap");
    }
    {
        // Same for budget exhaustion.
        MachineState a;
        a.max_steps = 4;
        Outcome o = observe(
            e_parallel({e_seq({W("y", C(2)), C(1), C(2), C(3)}), W("z", C(3))}), a);
        ck(o.budget_exhausted && o.slots.empty() && o.write_log.empty(),
           "write log: writes before budget exhaustion are discarded");
    }
    {
        // A completed Parallel's commit is not rolled back by a later trap.
        MachineState a;
        Outcome o = observe(e_seq({e_parallel({W("x", C(1))}), e_trap()}), a);
        ck(o.trapped && o.slot_is("x", 1) && o.log_size() == 1,
           "write log: a completed commit survives a later trap (no rollback)");
    }
    {
        // Writes performed inside a Call are captured by the enclosing Parallel.
        const SemanticModel *m = &contract_models();
        MachineState a;
        Outcome o = observe(e_parallel({e_call("setx", {C(7)}), W("y", C(1))}), a, m);
        ck(!o.trapped && o.slot_is("x", 7) && o.slot_is("y", 1) && o.log_size() == 2,
           "write log: a call's write is captured by the enclosing Parallel");

        MachineState b;
        Outcome c = observe(e_parallel({e_call("setx", {C(7)}), W("x", C(8))}), b, m);
        ck(c.trapped && c.trap_reason == kConflictReason,
           "write log: a call's write participates in conflict detection");
    }
    {
        // freeze must not launder a trap, a division by zero or exhaustion.
        MachineState s;
        Outcome a = observe(e_freeze(e_trap()), s);
        Outcome b = observe(e_freeze(e_bin(Op::UDiv, C(1), C(0))), s);
        MachineState ex;
        ex.max_steps = 1;
        Outcome c = observe(e_freeze(C(1)), ex);
        ck(a.trapped && !a.defined, "direct/freeze: freeze(Trap) stays undefined and trapped");
        ck(b.trapped && !b.defined, "direct/freeze: freeze(div0) stays undefined and trapped");
        ck(c.budget_exhausted && !c.defined && !c.trapped,
           "direct/freeze: freeze(.) does not launder budget exhaustion");
    }
    {
        // Call depth bounds recursion, not AST depth.
        const SemanticModel *m = &contract_models();
        SemExpr e = e_call("inc", {C(41)});
        for (int i = 0; i < 40; ++i) e = e_unary(Op::Neg, e);
        MachineState s;
        Outcome a = observe(e, s, m);
        MachineState r;
        Outcome b = observe(e_call("rec", {C(1)}), r, m);
        MachineState d;
        Outcome c = observe(e_call("down", {C(5)}), d, m);
        ck(a.defined && a.bits == 42,
           "direct/call: a call at AST depth 41 evaluates (depth limit is recursion, not AST)");
        ck(!b.defined && !b.trapped, "direct/call: unbounded recursion is undefined, not a trap");
        ck(c.defined && c.bits == 0, "direct/call: recursion within the limit evaluates");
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
    ck(known.empty(), "suite: the known-defect registry is empty (D-1 fixed, not waived)");
    ck(report.known_violations() == 0, "suite: no pinned nonconformance remains");

    // The three obligations that failed in round 1 must now conform.
    for (const char *id : {"parallel.conflict.preexisting-equal-first",
                           "parallel.conflict.preexisting-equal-second",
                           "parallel.conflict.memory-preexisting"}) {
        const ProbeResult *r = find(report, id);
        ck(r && r->outcome == CheckOutcome::Conform && !r->known_defect,
           std::string("D-1 fixed: obligation '") + id + "' now conforms");
    }

    // Report section: explicitly state that nothing is outstanding, so a future
    // regression cannot hide in an empty-looking defect list.
    std::cout << "\n---- nonconformance report ----\n";
    {
        std::size_t n = 0;
        for (const auto &r : report.results)
            if (r.outcome == CheckOutcome::Violate) { ++n; std::cout << "VIOLATE " << r.id << ": " << r.detail << "\n"; }
        if (n == 0)
            std::cout << "no violations against " << kProtocol << " "
                      << kModelVersion.to_string()
                      << " (D-1 write-log capture: conforming since c7c88e088)\n";
        ck(n == 0, "nonconformance report: zero violations (not an empty list by accident)");
        ck(report.results.size() >= 59,
           "nonconformance report: the obligation set still covers >= 59 checks");
    }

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
    // 4. The registry guards must still be live with an empty registry: a
    //    stale waiver and a changed-shape waiver must both fail the suite.
    // ------------------------------------------------------------------
    {
        std::vector<KnownDefect> stale = {
            {"parallel.conflict.preexisting-equal-first",
             "stale waiver that must be rejected", "docs/17 §9.3", "any-signature"}};
        const SuiteReport r = run_contract_suite(probes, stale);
        bool said_fixed = false;
        for (const auto &f : r.failures)
            if (f.find("now CONFORMS") != std::string::npos) said_fixed = true;
        ck(!r.clean() && said_fixed,
           "registry guard: a waiver for a conforming obligation is rejected");

        std::vector<KnownDefect> orphans = {
            {"no.such.probe", "orphan waiver", "docs/17 §9.3", "any-signature"}};
        const SuiteReport o = run_contract_suite(probes, orphans);
        bool said_stale = false;
        for (const auto &f : o.failures)
            if (f.find("stale registry entry") != std::string::npos) said_stale = true;
        ck(!o.clean() && said_stale,
           "registry guard: a registry entry without a probe is rejected");
    }

    // ------------------------------------------------------------------
    // 5. Non-vacuity: a broken evaluator (or a broken log) must be REJECTED.
    //    A green suite that also passed mutants would be evidence of nothing.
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
        const ProbeResult *t = find(r1, "parallel.trap.suppresses-sibling-writes");
        ck(t && t->outcome == CheckOutcome::Violate,
           "non-vacuity: mutant 'drop-trap' violates trapped-child suppression");
        const ProbeResult *fz = find(r1, "freeze.does-not-launder-trap");
        ck(fz && fz->outcome == CheckOutcome::Violate,
           "non-vacuity: mutant 'drop-trap' violates freeze-no-laundering");

        // A waiver pinning the wrong shape for a violating probe must fail.
        std::vector<KnownDefect> wrong_shape = {
            {"parallel.trap.suppresses-sibling-writes", "wrong pin", "docs/17 §9.4",
             "defined=1 bits=0 w=0 trap=1 budget=0 steps=0 mem={} slots={} log=[]"}};
        const SuiteReport r1b = run_contract_suite(probes, wrong_shape, m1, "mutant(drop-trap)");
        bool said_shape = false;
        for (const auto &f : r1b.failures)
            if (f.find("changed shape") != std::string::npos) said_shape = true;
        ck(!r1b.clean() && said_shape,
           "registry guard: a waiver whose wrong behaviour changed shape is rejected");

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

        // Mutant M3: obliterates the committed-write log (the capture mechanism
        // added by c7c88e088). The log obligations must catch it.
        Evaluator m3 = [](const SemExpr &e, MachineState st,
                          const SemanticModel *m) {
            Outcome o = canonical_evaluator(e, std::move(st), m);
            o.write_log.clear();
            return o;
        };
        const SuiteReport r3 =
            run_contract_suite(probes, known, m3, "mutant(log-blind)");
        ck(!r3.clean(), "non-vacuity: mutant 'log-blind' is rejected");
        bool caught_log = false;
        for (const auto &r : r3.results)
            if ((r.id == "log.single-child-unchanged-slot" ||
                 r.id == "log.seq-collapse" || r.id == "log.nested-parallel") &&
                r.outcome == CheckOutcome::Violate)
                caught_log = true;
        ck(caught_log, "non-vacuity: mutant 'log-blind' violates write-log capture");

        std::cout << "[info] mutant rejection: drop-trap unregistered="
                  << r1.unregistered_violations()
                  << ", always-defined unregistered="
                  << r2.unregistered_violations()
                  << ", log-blind unregistered=" << r3.unregistered_violations() << "\n";
    }

    std::cout << "\n==== EXEC CONTRACT: PASS=" << PASS << " FAIL=" << FAIL << " ====\n";
    return FAIL == 0 ? 0 : 1;
}
