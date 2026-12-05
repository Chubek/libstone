# 18 — Execution contract: parallel, undefinedness, budget, traps

Protocol: `dynamo.execution-contract/v1` (refines `dynamo.semantic-model/v1`).
Status: **normative for execution-level obligations** (W02, corrective round;
revision 2 — D-1 is fixed on master `c7c88e088` and is now a conformance
obligation, not a waiver).
Authority chain:

1. `docs/17-bitvector-semantics.md` §7–§9 is the bit-vector and execution
   authority. Nothing here overrides it.
2. This document refines the parts of §7–§9 that a *checkable contract* needs
   but that the prose leaves implicit: the committed-write log, the commit
   discipline, the value rule for mixed constructs, and the definitions of
   "observable outcome", "conformance" and "nonconformance".
3. `host/include/dynamo/exec_contract.hpp` is the executable form of this
   document. `host/tests/exec_contract_test.cpp` runs it against the frozen
   canonical evaluator.

`host/include/dynamo/semantic.hpp` is **not** edited by W02. Where the canonical
engine disagrees with a normative obligation it is recorded as a defect (§8),
never repaired by relaxing the obligation.

---

## 1. Vocabulary

| Term | Meaning |
| --- | --- |
| **value** | An unsigned bit pattern `(bits, width)`, `1 ≤ width ≤ 64` (docs/17 §1). |
| **void** | A node with `width == 0`: a statement (store, slot write, `Seq`/`Parallel` of statements). It has no value. |
| **undefined** | No bit pattern exists for the result. `Undef`, `Poison`, any operation consuming undefined, any evaluation after a trap or after budget exhaustion (docs/17 §7). |
| **seed state** | `MachineState` handed to one execution: `memory`, `slots`, `write_log`, flags, step counter, `max_steps`, `max_call_depth`. |
| **committed write** | A write that has been applied to `memory`/`slots` and appended to `write_log`. A store of an undefined value, a discarded `Parallel` write set, and any write in a trapped or budget-exhausted construct are *not* committed. |
| **outcome** | The observable projection of one execution: `defined`, `bits`, `width`, `trapped`, `trap_reason`, `budget_exhausted`, `steps`, final `memory`, final `slots`, final `write_log` (`exec_contract::Outcome`). |
| **signature** | Deterministic printable form of an outcome, used to pin nonconformances (sorted maps, fixed field order, log order preserved). |
| **conforms** | The outcome satisfies the obligation stated by the probe. |

Two state namespaces are disjoint: `memory` is keyed by masked address,
`slots` by slot name. A memory conflict and a slot conflict are independent.

## 2. Observable outcome and determinism

The contract is stated over outcomes, not over implementation internals. Three
consequences:

* `observe()` evaluates against a **copy** of the seed. A contract check never
  mutates the caller's state; sequential effects (trap stickiness, budget
  stickiness, log append) are probed with `observe_into()` on a deliberately
  shared state.
* `steps` is a **diagnostic**, not a contract constant. No obligation asserts an
  absolute step count; the step counter only appears in *relative* obligations
  (§5.1 "exactly once", §5.4 "shared budget").
* Evaluating the same expression against the same seed twice must produce the
  same signature — including the same committed-write log (`log.deterministic`).

Every obligation in §5 is a predicate on an outcome, so any engine — the
canonical `sem::eval`, W03's independent oracle, an SMT-backed evaluator, a
native interpreter — can be held to it.

## 3. Undefinedness and poison (refines docs/17 §7)

| Rule | Statement |
| --- | --- |
| U1 | `Undef` and `Poison` evaluate to undefined. |
| U2 | **No-manufacture.** Any operation consuming an undefined operand yields undefined. No parent invents a value (including comparisons, which must not produce a predicate, and `Select`, which must not choose an arm on an undefined condition). |
| U3 | `freeze` is the **only** definition point: `freeze(x) == 0` for undefined-but-otherwise-well-behaved `x`, defined. |
| U4 | Undefinedness is **not** a trap. `trapped` stays false. |
| U5 | In v1 `Poison` and `Undef` are observationally indistinguishable: both are "undefined". The distinction (deferred UB) is not modelled; see §9. |
| U6 | `Select` evaluates only the chosen arm. An untaken trapping arm does not trap. |

### 3.1 Freeze must not launder execution failures (docs/17 §7)

`freeze` defines *nondeterministic values*, not *execution failures*. It must
not turn a trap or budget exhaustion into a value:

| Rule | Statement |
| --- | --- |
| U7 | `freeze(Trap)` is undefined and stays trapped (with its reason). |
| U8 | `freeze(div-by-zero)` is undefined and stays trapped. |
| U9 | `freeze(·)` with `budget_exhausted` set is undefined, and the flag stays set. |
| U10 | A laundering-freeze cannot hide a trap from an enclosing `Parallel`: the construct still traps and commits nothing. |

Regression: an earlier evaluator returned `0` from `freeze(Trap)` (fixed in
master `2c2d85af3`). Obligations: `freeze.does-not-launder-trap`,
`freeze.does-not-launder-div0`, `freeze.does-not-launder-budget`,
`freeze.in-child-no-launder`.

## 4. Traps and machine state (refines docs/17 §7–§8)

| Rule | Statement |
| --- | --- |
| T1 | A trap sets `trapped` and a `trap_reason`; the trapping node yields undefined. |
| T2 | **Sticky.** Once trapped, every later evaluation on that state is undefined. |
| T3 | `Seq` evaluates in order, returns the last child's value, and short-circuits on a trap. |
| T4 | Memory reads of unwritten addresses yield `0` (zero-initialised). |
| T5 | State slots are undefined until written; reading an unwritten slot is undefined (conservative). |
| T6 | **Store of undefined does not commit.** `store(addr, undef)`, `store(undef, value)` and `slot := undef` leave the previous content intact (they neither create nor overwrite) and add **no** log record. |
| T7 | The result of a store / slot write is **void**, not a defined value. |

Rule T6 states the *observable* requirement. It applies to memory and slots
alike, and inside `Parallel` children: an undefined write contributes no write
to the child's log, so it can neither commit nor conflict.

## 5. Parallel: simultaneous update (refines docs/17 §9)

`Parallel([c₁…cₙ])` is a simultaneous update, not a sequential block.

### 5.1 Snapshot evaluation

| Rule | Statement |
| --- | --- |
| P1 | Each child is evaluated **exactly once**. |
| P2 | Each child reads the **immutable pre-state snapshot**: memory and slots as they were when the `Parallel` began. No child observes another child's write, in either order. |
| P3 | Children share the parent's **single, cumulative** step counter and the parent's trap/budget flags. |

The "exactly once" obligation is checked structurally: the step count of
`Parallel([c,c])` must equal that of `Seq([c,c])` for a pure `c`. A child
evaluated twice (or a duplicated side effect) breaks that equality. This is the
strongest engine-independent witness available without an effect log; it is
weaker than a full effect-log check (§9, L3).

### 5.2 Write capture: the committed-write log (docs/17 §9.2)

docs/17 §9.2 is normative about *how* writes are captured, not only about the
resulting conflict decision:

| Rule | Statement |
| --- | --- |
| P4 | A child's effect is captured from an **explicit log of committed writes**, not inferred from the difference between its final state and the pre-state. |
| P4a | A write whose value equals the value already held **is still a write** and appears in the log. |
| P4b | Several sequential writes to one location inside one child **collapse to the last value**; that is not a self-conflict. |
| P4c | Writes committed by a **nested `Parallel`** are logged when that construct commits, so the enclosing `Parallel` observes them — exactly once, with no duplication. |
| P4d | Writes performed inside a `Call` are logged in the caller's state, so they are captured too. |
| P4e | A write that does not commit (store of undefined; any write inside a construct that then traps, exhausts the budget, or detects a conflict) adds **no** record and leaves no trace. |
| P5 | Two children writing the same location to **identical** values is **not** a conflict. |

P4 is load-bearing: "the difference between the child's final state and the
pre-state" is *not* a capture, because it cannot see P4a. Round 1 recorded the
consequence as defect D-1 (§8.1); master `c7c88e088` replaced the diff with the
log and the engine now satisfies P4–P4e.

### 5.3 Conflict and commit discipline

| Rule | Statement |
| --- | --- |
| P6 | Two children writing the same memory address or state slot to **different** values is a **conflict**: the construct traps with reason `parallel write conflict`. |
| P7 | **Fail-closed.** On a conflict *no* write commits and *no* record is logged — including the independent, non-conflicting writes of other children. |
| P8 | A **trapped child** traps the whole construct and commits **no** writes: not the sibling's, not the child's own writes that preceded the trap, and not writes a nested `Parallel` committed inside that child before the trap. |
| P9 | Writes commit **atomically** once the construct is known to be conflict-free and trap-free: an observer never sees a partial commit. |
| P9a | Budget exhaustion inside the construct behaves like P7/P8: no commit, no record. |
| P9b | A commit is **not rolled back** by a later failure elsewhere. If a completed `Parallel` committed and the enclosing `Seq` then traps, the earlier commit stands (`log.no-rollback-after-commit`). Fail-closed governs a construct's *own* uncommitted write set, not history. |

### 5.4 Value rule

| Rule | Statement |
| --- | --- |
| P10 | If any value-producing child's result is undefined (and no trap occurred), the construct yields undefined. |
| P11 | Otherwise, if the last child is value-producing, the construct yields that child's value. |
| P12 | If no child is value-producing (all void), the construct is void. Empty `Parallel` is void, traps nothing and writes nothing. |

P10–P12 leave one corner open: a construct that mixes void and value children.
Reading **I-2** (§6) fixes it conservatively.

### 5.5 Evaluation order and early exit

Children are *semantically* simultaneous; their *evaluation* is sequential. When
a child traps (or exhausts the budget) later children need not be evaluated —
fail-fast is permitted, since the construct is already undefined and can commit
nothing. No child may be evaluated twice, and the step counter must account for
exactly the children actually evaluated. Consumers must not depend on which
suffix was skipped (it is not observable in the outcome, only in `steps`).

## 6. Documented interpretations (docs/17 is silent or ambiguous)

These are **not** claimed to follow from docs/17. They are the v1 readings
pinned by the suite, with the alternative and the reason for the choice.

### I-1 — an undefined child does not suppress a defined sibling's writes

**Reading.** If a child's result is undefined (no trap), the construct's *value*
is undefined (P10) but the conflict-free writes of the defined children **do**
commit and are logged.

**Why.** docs/17 §9.3 makes conflicts and §9.4 trapped children the fail-closed
events; T6 already prevents an undefined value from being committed by its own
writer, so a sibling's defined write is independent. The alternative — treat
undefinedness like a trap and discard all writes — would make `Parallel`
non-compositional: a poison result in a diagnostic lane would silently drop a
register update.

Probes: `parallel.undef.child-result`, `parallel.undef.poison-first`.

### I-2 — a void child makes the construct value-less

**Reading.** If any child of a `Parallel` is not value-producing (width 0), the
construct produces **no value**, even when a later child is a value.

**Why.** `Parallel` of statements is a statement; allowing a value to appear by
virtue of position would make the construct's type depend on a prefix property
that no consumer checks. The conservative reading can never invent a value.
docs/17 §9.6 ("yields the last child's value") is read as applying to constructs
whose children are all values.

Probe: `parallel.value.mixed-void`.

### I-3 — the log is append-only; consumers take an offset

**Reading.** `MachineState::write_log` accumulates for the lifetime of the state.
A consumer that wants one construct's writes must record the log size first and
read the suffix (exactly what `Parallel` does internally). Logging is not reset
between evaluations, and a pre-existing record is never rewritten.

**Why.** `Parallel` needs the suffix discipline; stating it as a contract keeps
other consumers (oracles, lifters, analyses) from assuming a per-evaluation log.
The alternative — clear the log per evaluation — would break the nested-capture
rule P4c.

Probe: `log.append-not-reset`.

### I-4 — commit is not rolled back by later failure

See P9b. Probe: `log.no-rollback-after-commit`. Failure rollback is deliberately
*not* modelled: there is no transaction spanning a `Seq`, so "a trap erases
history" would be a new (and much more expensive) semantics. If a consumer needs
all-or-nothing over a region it must express it with a single `Parallel`.

## 7. Conformance: how an obligation is judged

* A probe states an intent, a docs reference, a **grade** and a violation
  predicate. The obligation lives in the probe, not in the engine, so it cannot
  drift with the implementation.
* `RuleGrade::Normative` — docs/17 states the rule; a violation is a **defect**
  and must be registered (§8) or the suite fails.
* `RuleGrade::Interpretation` — docs/17 is silent/ambiguous; §6 records the
  reading and the probe pins it.
* A violation that is **not** in the pinned registry is an *unregistered
  violation*: the report is `NOT-CLEAN` and the test fails.
* A registry entry must still (a) be violated and (b) reproduce the **exact**
  recorded signature. If the engine is fixed the suite fails with *"now
  CONFORMS but is registered as a known defect"*; if the wrong behaviour changes
  shape it fails with *"observed behaviour changed shape"*; an entry with no
  probe fails as *"stale registry entry"*. A waiver therefore cannot outlive the
  defect, and no probe can be weakened to make the suite green.
  **The registry is empty as of this revision** (`canonical_known_defects()`
  returns `{}`), and the test exercises all three guards against synthetic
  entries so the machinery stays live.
* **Non-vacuity.** The test runs the suite against three deliberately broken
  evaluators — "drop the trap flag", "define everything", "obliterate the write
  log" — and requires each to be rejected on the expected obligations. A green
  suite that also accepted mutants would be evidence of nothing.

## 8. Defects: found, fixed, and guarded

### 8.1 D-1 — `Parallel` conflict detection via state diffs (FOUND in round 1, FIXED in `c7c88e088`)

**Obligation violated (round 1).** docs/17 §9.3 / P6+P7: two children writing
the same location to different values must trap and commit nothing. The engine
captured each child's write set as a diff against the pre-state, so a write whose
value equalled the pre-state value vanished; `Parallel([x:=1, x:=2])` with
`x == 1` committed `x = 2` instead of trapping. Impact: the fail-closed guarantee
was broken exactly for the "one lane writes back the same value" shape
(conditional register write-back, ABI shuffles, memory-touching SIMD lanes).

**Fix (master).** `MachineState::write_log` (an explicit record of committed
writes, appended by `Store`, `StateWrite` and by a committing `Parallel`);
`Parallel` slices the log per child instead of diffing states. Repeated writes
inside one child collapse to the last value; nested commits are visible to the
enclosing construct (docs/17 §9.2).

**Verification (this revision).** The three obligations that failed in round 1
now **conform**, and are asserted explicitly as expected conformance:

| Obligation | Seed → construct | Now observed |
| --- | --- | --- |
| `parallel.conflict.preexisting-equal-first` | `x=1` → `Parallel([x:=1, x:=2])` | trap `parallel write conflict`, `x=1` preserved, log empty |
| `parallel.conflict.preexisting-equal-second` | `x=1` → `Parallel([x:=2, x:=1])` | trap `parallel write conflict`, `x=1` preserved, log empty |
| `parallel.conflict.memory-preexisting` | `mem[0]=7` → `Parallel([store(0,7), store(0,9)])` | trap `parallel write conflict`, `mem[0]=7` preserved, log empty |

**Guards against regression.** The capture rules P4a–P4e are themselves
obligations, so a revert to diffing (or a log that misses a case) is caught
directly rather than only through the conflict outcome:

| Obligation | Guards |
| --- | --- |
| `log.single-child-unchanged-slot` | P4a for slots: an unchanged write is one record, no trap |
| `log.single-child-unchanged-memory` | P4a for memory |
| `log.seq-collapse` | P4b: intra-child collapse, one record per location at commit |
| `log.nested-parallel` | P4c: nested commit observed exactly once |
| `log.call-writes-captured` | P4d: call writes captured (and can conflict) |
| `log.trapped-child-discards-writes` | P4e/P8: pre-trap writes leave no record |
| `log.nested-commit-in-trapped-child` | P4e/P8: a nested commit inside a later-trapping child is discarded |
| `log.budget-child-discards-writes` | P4e/P9a: writes before exhaustion leave no record |
| `log.store-undefined-not-logged` | P4e/T6: uncommitted store never logged |
| `log.append-not-reset` | I-3 |
| `log.no-rollback-after-commit` | P9b |
| `log.deterministic` | identical input ⇒ identical outcome and log |

The "obliterate the log" mutant in the test proves these obligations are real:
a suite that ignored the log would still be green against it.

### 8.2 Freeze laundering traps (FOUND elsewhere, FIXED in `2c2d85af3`)

`freeze(Trap)`/`freeze(div0)` previously returned `0`, and `freeze(·)` under
budget exhaustion returned a value. Now undefined with the failure sticky
(U7–U10). Obligations: `freeze.does-not-launder-*`,
`freeze.in-child-no-launder`.

### 8.3 Call depth bounded AST depth instead of recursion (FIXED in `af41eb116`)

`max_call_depth` was compared against AST depth, so a call at AST depth > 32 was
rejected even with no active recursion. It now bounds `call_depth`. Obligations:
`call.deep-nesting-not-recursion` (a call under 40 negations evaluates),
`call.recursion-bounded` (unbounded recursion terminates as *undefined*, not a
trap), `call.recursion-within-depth` (6-deep recursion evaluates).

### 8.4 Remaining nonconformance

**None.** Against master `af41eb116`, all 59 obligations conform
(`conform=59 known_defect=0 unregistered=0 CLEAN`). Corners probed specifically
for this revision, all conforming: writes made before a child traps (including
nested commits and call writes), writes discarded by budget exhaustion, conflict
fail-closed at the log level, `Parallel` return values under I-1/I-2, freeze
laundering, and recursion depth.

Re-verified at revision `4928da1e` (2026-12-05) by building and running the
same suite: `---- EXEC CONTRACT: PASS=136 FAIL=0 ----` and
`== total=59 conform=59 known_defect=0 unregistered=0 registry_failures=0 CLEAN ==`.
The pinned-defect registry is still empty; the three former D-1 waivers are
asserted conforming; the three mutant evaluators are still rejected.

## 9. Limitations

* **L1 — poison is not modelled separately.** v1 collapses `Poison` into
  "undefined" (§3 U5). Deferred-UB reasoning ("poison only hurts if observed")
  is not expressible; no consumer may treat a poison-free path as a licence to
  speculate an undefined operation.
* **L2 — capture is observable only through the log's consequences and its
  records.** P4 is checked against `Outcome::write_log`; a *different* engine
  could satisfy every conflict outcome while logging differently, and the
  obligations would say so (the log *is* the contract surface, docs/17 §9.2).
* **L3 — "exactly once" is checked by step-count equality, not by an effect
  log.** An engine that evaluates a child twice while halving its step
  accounting would evade the probe.
* **L4 — address aliasing.** Write-set keys are masked addresses; the canonical
  memory model keys on the masked address value only, so two accesses that alias
  through different declared address widths are not distinguished.
* **L5 — no timing or ordering model.** `steps` is a deterministic resource
  counter, not a cost model.
* **L6 — the log grows monotonically and is copied per child.** A
  `Parallel` with `n` children copies the whole log `n` times, and a long-lived
  `MachineState` keeps every historical record (I-3). Memory is linear in the
  number of committed writes for the state's lifetime; there is no compaction or
  truncation API. Consumers must take an offset rather than clear the log.
* **L7 — commit order within one `Parallel` commit is deterministic but
  unspecified.** The canonical engine appends memory records (ascending address)
  then slot records (lexicographic), not in child order; simultaneous writes have
  no program order. No obligation may depend on the record order of a single
  commit, only on the set of records and their values.
* **L8 — I-1/I-2/I-3/I-4 are rulings, not derivations.** If docs/17 is clarified
  differently, §6 and the corresponding probes change together.
* **L9 — this contract says nothing about bit-vector results.** Those are
  docs/17 + W01 (`bitvec_ref`) + W03 (oracle) + W04 (SMT).

## 10. Running the contract

```
cd cornerstone/Dynamo
g++ -std=c++20 -O1 -Wall -Wextra -Werror -I host/include \
    host/tests/exec_contract_test.cpp -o /tmp/exec_contract_test
/tmp/exec_contract_test
```

Output: one line per obligation (`CONFORM` / `DEFECT*` / `VIOLATE`), an explicit
nonconformance section (which states "no violations" rather than printing an
empty list), a machine-readable JSON report (`SuiteReport::to_json`,
protocol-tagged) suitable for archival as evidence, and a `CLEAN` / `NOT-CLEAN`
verdict. Exit status is 0 only when the report is clean.

To check another engine (oracle, SMT-backed evaluator, native interpreter):

```cpp
auto rep = dynamo::exec_contract::run_contract_suite(
    dynamo::exec_contract::canonical_probes(),
    dynamo::exec_contract::canonical_known_defects(),   // empty on master
    my_evaluator, "my-engine");
if (!rep.clean()) { /* report unregistered violations as defects */ }
```

The registry is a statement about *one* engine. An engine that legitimately
differs (for example because it models poison separately) must be reported, not
averaged into a waiver.

## 11. Obligation index (59 obligations: 54 normative, 5 interpretation)

| Group | Probes |
| --- | --- |
| Snapshot (P1–P3) | `parallel.snapshot.slot-read`, `parallel.snapshot.memory-read`, `parallel.order-independence`, `parallel.eval-once` |
| Conflict (P5–P7) | `parallel.conflict.slot`, `parallel.conflict.memory`, `parallel.conflict.identical-ok`, `parallel.conflict.identical-ok-preexisting`, `parallel.conflict.preexisting-equal-first`, `parallel.conflict.preexisting-equal-second`, `parallel.conflict.memory-preexisting`, `parallel.conflict.fail-closed` |
| Trapped child (P8) | `parallel.trap.suppresses-sibling-writes`, `parallel.trap.suppresses-own-writes`, `parallel.trap.order-independent`, `parallel.trap.div-zero-in-child` |
| Budget (§7, P3, P9a) | `parallel.budget.shared-cumulative`, `parallel.budget.exhaustion-suppresses-writes`, `budget.sticky` |
| Value rule (P10–P12) | `parallel.value.last-child`, `parallel.value.mixed-void` (I-2), `parallel.empty` |
| Undefinedness (§3) | `undef.arith-propagates`, `undef.unary`, `undef.compare`, `undef.select-condition`, `poison.is-undefined`, `poison.freeze-defines`, `undef.freeze-defines`, `parallel.undef.child-result` (I-1), `parallel.undef.poison-first` (I-1), `select.lazy` |
| Traps (T1–T3) | `trap.sticky` |
| Store of undefined (T4–T7) | `store.undef-value-no-commit`, `store.undef-value-no-create`, `store.undef-address-no-commit`, `statewrite.undef-no-commit`, `statewrite.undef-inside-parallel`, `store.defined-commits`, `load.zero-init` |
| Write log (P4–P4e, P9b) | `log.single-child-unchanged-slot`, `log.single-child-unchanged-memory`, `log.seq-collapse`, `log.nested-parallel`, `log.call-writes-captured`, `log.trapped-child-discards-writes`, `log.nested-commit-in-trapped-child`, `log.budget-child-discards-writes`, `log.store-undefined-not-logged`, `log.append-not-reset` (I-3), `log.no-rollback-after-commit` (I-4), `log.deterministic` |
| Freeze (§3.1) | `freeze.does-not-launder-trap`, `freeze.does-not-launder-div0`, `freeze.does-not-launder-budget`, `freeze.in-child-no-launder` |
| Calls (§7) | `call.deep-nesting-not-recursion`, `call.recursion-bounded`, `call.recursion-within-depth` |
