# 18 — Execution contract: parallel, undefinedness, budget, traps

Protocol: `dynamo.execution-contract/v1` (refines `dynamo.semantic-model/v1`).
Status: **normative for execution-level obligations** (W02, corrective round).
Authority chain:

1. `docs/17-bitvector-semantics.md` §7–§9 is the bit-vector and execution
   authority. Nothing here overrides it.
2. This document refines the parts of §7–§9 that a *checkable contract* needs
   but that the prose leaves implicit: write-set capture, the commit discipline,
   the value rule for mixed constructs, and the definitions of "observable
   outcome", "conformance" and "nonconformance".
3. `host/include/dynamo/exec_contract.hpp` is the executable form of this
   document. `host/tests/exec_contract_test.cpp` runs it against the frozen
   canonical evaluator.

`host/include/dynamo/semantic.hpp` is **frozen** for this round and is not
edited here. Where the canonical engine disagrees with a normative obligation it
is recorded as a defect (§8), never repaired by relaxing the obligation.

---

## 1. Vocabulary

| Term | Meaning |
| --- | --- |
| **value** | An unsigned bit pattern `(bits, width)`, `1 ≤ width ≤ 64` (docs/17 §1). |
| **void** | A node with `width == 0`: a statement (store, slot write, `Seq`/`Parallel` of statements). It has no value. |
| **undefined** | No bit pattern exists for the result. `Undef`, `Poison`, any operation consuming undefined, any evaluation after a trap or after budget exhaustion (docs/17 §7). |
| **seed state** | `MachineState` handed to one execution: `memory`, `slots`, flags, step counter, `max_steps`, `max_call_depth`. |
| **outcome** | The observable projection of one execution: `defined`, `bits`, `width`, `trapped`, `trap_reason`, `budget_exhausted`, `steps`, final `memory`, final `slots` (`exec_contract::Outcome`). |
| **signature** | Deterministic printable form of an outcome, used to pin nonconformances (sorted maps, fixed field order). |
| **conforms** | The outcome satisfies the obligation stated by the probe. |

Two state namespaces are disjoint: `memory` is keyed by masked address,
`slots` by slot name. A memory conflict and a slot conflict are independent.

## 2. Observable outcome and determinism

The contract is stated over outcomes, not over implementation internals. Two
consequences:

* `observe()` evaluates against a **copy** of the seed. A contract check never
  mutates the caller's state; sequential effects (trap stickiness, budget
  stickiness) are probed with `observe_into()` on a deliberately shared state.
* `steps` is a **diagnostic**, not a contract constant. No obligation asserts an
  absolute step count; the step counter only appears in *relative* obligations
  (§5.4, §5.1 "exactly once").

Every obligation in §5 is a predicate on an outcome, so any engine — the
canonical `sem::eval`, W03's independent oracle, an SMT-backed evaluator, a
native interpreter — can be held to it.

## 3. Undefinedness and poison (refines docs/17 §7)

| Rule | Statement |
| --- | --- |
| U1 | `Undef` and `Poison` evaluate to undefined. |
| U2 | **No-manufacture.** Any operation consuming an undefined operand yields undefined. No parent invents a value (including comparisons, which must not produce a predicate, and `Select`, which must not choose an arm on an undefined condition). |
| U3 | `freeze` is the **only** definition point: `freeze(x) == 0` for undefined `x`, defined. |
| U4 | Undefinedness is **not** a trap. `trapped` stays false. |
| U5 | In v1 `Poison` and `Undef` are observationally indistinguishable: both are "undefined". The distinction (deferred UB) is not modelled; see §9. |
| U6 | `Select` evaluates only the chosen arm. An untaken trapping arm does not trap. |

## 4. Traps and machine state (refines docs/17 §7–§8)

| Rule | Statement |
| --- | --- |
| T1 | A trap sets `trapped` and a `trap_reason`; the trapping node yields undefined. |
| T2 | **Sticky.** Once trapped, every later evaluation on that state is undefined. |
| T3 | `Seq` evaluates in order, returns the last child's value, and short-circuits on a trap. |
| T4 | Memory reads of unwritten addresses yield `0` (zero-initialised). |
| T5 | State slots are undefined until written; reading an unwritten slot is undefined (conservative). |
| T6 | **Store of undefined does not commit.** `store(addr, undef)`, `store(undef, value)` and `slot := undef` leave the previous content intact (they neither create nor overwrite). |
| T7 | The result of a store / slot write is **void**, not a defined value. |

Rule T6 states the *observable* requirement. It applies to memory and slots
alike, and inside `Parallel` children (a child's undefined write contributes no
write to the write set, so nothing is committed even if the construct commits).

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

### 5.2 Write sets

| Rule | Statement |
| --- | --- |
| P4 | A child's effect is captured as a **write set**: the writes the child *performs*, keyed by masked address / slot name. |
| P5 | Two children writing the same location to **identical** values is **not** a conflict. |

P4 is the load-bearing requirement and it is *not* the same as "the difference
between the child's final state and the pre-state". A write whose value happens
to equal the pre-state value is still a write, and §5.3 is stated over the
values children write. Capturing writes by state diffing loses that
information; §8 (D-1) records the consequence in the canonical engine. A
faithful implementation records performed writes (a write log) inside the
construct.

### 5.3 Conflict and commit discipline

| Rule | Statement |
| --- | --- |
| P6 | Two children writing the same memory address or state slot to **different** values is a **conflict**: the construct traps with reason `parallel write conflict`. |
| P7 | **Fail-closed.** On a conflict *no* write commits — including the independent, non-conflicting writes of other children. |
| P8 | A **trapped child** traps the whole construct and commits **no** writes: not the sibling's, not the child's own writes that preceded the trap. |
| P9 | Writes commit **atomically** once the construct is known to be conflict-free and trap-free: an observer never sees a partial commit. |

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
pinned by the suite, with the alternative and the reason for the choice. They
are reported to A00 for normative clarification in docs/17; W02 does not edit
that file.

### I-1 — an undefined child does not suppress a defined sibling's writes

**Reading.** If a child's result is undefined (no trap), the construct's *value*
is undefined (P10) but the conflict-free writes of the defined children **do**
commit.

**Why.** docs/17 §9.4 makes trapped children (and §9.3 conflicts) the only
fail-closed events; §8 T6 already prevents an undefined value from being
committed by its own writer, so a sibling's defined write is independent. The
alternative reading — treat undefinedness like a trap and discard all writes —
would make `Parallel` non-compositional: a poison result in a diagnostic lane
would silently drop a register update.

**Impact if the other reading is chosen.** Fail-closed is strictly more
conservative; consumers must in any case treat a construct whose value is
undefined as unusable, so the difference is only observable in memory/slots.
Probes: `parallel.undef.child-result`, `parallel.undef.poison-first`.

### I-2 — a void child makes the construct value-less

**Reading.** If any child of a `Parallel` is not value-producing (width 0), the
construct produces **no value**, even when a later child is a value.

**Why.** `Parallel` of statements is a statement; allowing a value to appear by
virtue of position would make the construct's type depend on a prefix property
that no consumer checks. The conservative reading can never invent a value.
docs/17 §9.6 ("yields the last child's value") is read as applying to constructs
whose children are all values.

**Alternative.** "Value = last value-producing child" is more precise but
re-introduces a value into a statement construct. If adopted, both the canonical
engine and this probe must change together.

Probe: `parallel.value.mixed-void`.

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
  shape it fails with *"observed behaviour changed shape"*. Therefore a waiver
  cannot outlive the defect and no probe can be weakened to make the suite
  green.
* Registry entries without a probe are stale and fail the suite.
* **Non-vacuity.** The test additionally runs the suite against two deliberately
  broken evaluators ("drop the trap flag", "define everything") and requires
  both to be rejected. A green suite that also accepted mutants would be
  evidence of nothing.

## 8. Known nonconformance (pinned): D-1 — delta-based write capture

**Obligation violated.** docs/17 §9.3 / P6 + P7 of this document: two children
writing the same location to different values must trap with `parallel write
conflict` and commit nothing.

**Cause.** `host/include/dynamo/semantic.hpp`, `case Op::Parallel`, captures a
child's write set as the diff between the child's final state and the pre-state
(`for (kv : sub.memory) if (pre != kv.second) w.mem[kv] = ...`, same for slots).
A child whose write value equals the pre-state value therefore contributes **no**
write entry, so the conflict scan never sees it.

**Reproductions** (all three are failing obligations today):

| Probe | Seed | Construct | Required | Observed |
| --- | --- | --- | --- | --- |
| `parallel.conflict.preexisting-equal-first` | `slots.x = 1` | `Parallel([x := 1, x := 2])` | trap `parallel write conflict`, no commit | **no trap**, `x = 2` |
| `parallel.conflict.preexisting-equal-second` | `slots.x = 1` | `Parallel([x := 2, x := 1])` | trap, no commit | **no trap**, `x = 2` |
| `parallel.conflict.memory-preexisting` | `mem[0] = 7` | `Parallel([store(0,7), store(0,9)])` | trap, no commit | **no trap**, `mem[0] = 9` |

**Attribution.** The conflict *rule* is correct and independently implemented in
`exec_contract::merge_parallel_writes`: given the same write sets
(`{x:1}`, `{x:2}`) it rejects them and merges nothing. The defect is in the
*capture*. The test demonstrates precisely this: the delta capture of
"write x := 1 when x == 1" is empty, so the reference rule sees only `{x:2}`;
supplying the performed writes makes the rule trap.

**Impact.** The fail-closed guarantee of simultaneous update is broken for any
pre-state that coincides with one child's write value — which is exactly the
common case of "write back the same value in one lane, a new value in another"
(e.g. a conditional register update, or a swap where one lane is a no-op). The
construct silently commits instead of trapping. Safety-relevant for any consumer
that relies on §9.3 to reject ambiguous simultaneous updates (register-file
write-back, memory-touching SIMD lanes, ABI argument shuffles).

**Fix (owned by A00, not W02).** Record performed writes inside `Parallel`
instead of diffing states: each child needs a write log (or an instrumented
store path) that appends `(address|slot, value)` at the moment of the write,
including writes whose value equals the current content. The conflict scan then
runs over those logs with the existing rule. Until that lands, the three probes
stay pinned with their exact signatures
(`defined=0 bits=0 w=0 trap=0 budget=0 steps=5 mem={} slots={x:2}` and
`… steps=7 mem={0:9} slots={}`), and every downstream engine must treat
`Parallel` conflict detection as **unsound** in that pre-state-coincidence case
rather than assume §9.3 holds.

**Not defects** (checked and conforming): `Parallel` snapshot isolation,
per-child single evaluation, conflict trap reason for non-coinciding values,
fail-closed on detected conflicts, trapped-child suppression in both orders,
`Seq` short-circuit, division-by-zero traps inside children, shared cumulative
budget, zero-initialised memory, undefined-until-written slots, store-of-
undefined, and `freeze` as the only definition point.

## 9. Limitations

* **L1 — poison is not modelled separately.** v1 collapses `Poison` into
  "undefined" (§3 U5). Real deferred-UB reasoning ("poison only hurts if
  observed") is not expressible, so no consumer may treat a poison-free path as
  a licence to speculate an undefined operation.
* **L2 — write sets are not observable from outside.** P4 is enforced by probes
  that exercise *consequences* (P6/P7), not by inspecting an engine's internal
  write log. A faithful implementation would expose the log for direct checking.
* **L3 — "exactly once" is checked by step-count equality, not by an effect
  log.** An engine that evaluates a child twice but halves its step accounting
  would evade the probe. The canonical engine is checked structurally (it
  evaluates each child in a single recursive call), but the obligation itself is
  only indirectly witnessed.
* **L4 — address aliasing.** Write-set keys are masked addresses; the canonical
  memory model keys on the masked address value only, so two accesses that
  legally alias through different declared address widths are not distinguished.
  §9.3 conflicts are therefore checked at the key level, as docs/17 §8 states.
* **L5 — no timing or ordering model.** The contract says nothing about wall
  time; `steps` is a deterministic resource counter, not a cost model.
* **L6 — interpretation I-1/I-2 are rulings, not derivations.** They are
  reported to A00; if docs/17 is clarified differently, §6 and the three probes
  change together, and the registry/suite must be re-run.
* **L7 — the canonical evaluator is the reference for everything except the
  obligations.** Conformance is checked against the probes; nothing here proves
  the canonical engine's *bit-vector* results. That is docs/17 + W01/W03/W04.

## 10. Running the contract

```
cd cornerstone/Dynamo
g++ -std=c++20 -O1 -Wall -Wextra -I host/include \
    host/tests/exec_contract_test.cpp -o /tmp/exec_contract_test
/tmp/exec_contract_test
```

Output: one line per obligation (`CONFORM` / `DEFECT*` / `VIOLATE`), a
`DEFECT` section with the pinned signatures, a machine-readable JSON report
(`SuiteReport::to_json`, protocol-tagged) suitable for archival as evidence, and
a `CLEAN` / `NOT-CLEAN` verdict. Exit status is 0 only when the report is clean
— i.e. no unregistered violation and no registry inconsistency.

To check another engine (oracle, SMT-backed evaluator, native interpreter):

```cpp
auto rep = dynamo::exec_contract::run_contract_suite(
    dynamo::exec_contract::canonical_probes(),
    dynamo::exec_contract::canonical_known_defects(),
    my_evaluator, "my-engine");
if (!rep.clean()) { /* report unregistered violations as defects */ }
```

An engine that legitimately implements P4 (write log) will make the three D-1
probes conform while the canonical engine still violates them. That is the
intended outcome: the registry is a statement about *one* engine, and a
divergence between engines must be reported, not averaged.

## 11. Obligation index

| Group | Probes |
| --- | --- |
| Snapshot (P1–P3) | `parallel.snapshot.slot-read`, `parallel.snapshot.memory-read`, `parallel.order-independence`, `parallel.eval-once` |
| Conflict (P4–P7) | `parallel.conflict.slot`, `parallel.conflict.memory`, `parallel.conflict.identical-ok`, `parallel.conflict.identical-ok-preexisting`, `parallel.conflict.preexisting-equal-first`, `parallel.conflict.preexisting-equal-second`, `parallel.conflict.memory-preexisting`, `parallel.conflict.fail-closed` |
| Trapped child (P8) | `parallel.trap.suppresses-sibling-writes`, `parallel.trap.suppresses-own-writes`, `parallel.trap.order-independent`, `parallel.trap.div-zero-in-child` |
| Budget (P3, T2) | `parallel.budget.shared-cumulative`, `parallel.budget.exhaustion-suppresses-writes`, `budget.sticky` |
| Value rule (P10–P12) | `parallel.value.last-child`, `parallel.value.mixed-void` (I-2), `parallel.empty` |
| Undefinedness (§3) | `undef.arith-propagates`, `undef.unary`, `undef.compare`, `undef.select-condition`, `poison.is-undefined`, `poison.freeze-defines`, `undef.freeze-defines`, `parallel.undef.child-result` (I-1), `parallel.undef.poison-first` (I-1), `select.lazy` |
| Traps (T1–T3) | `trap.sticky` |
| Store of undefined (T4–T7) | `store.undef-value-no-commit`, `store.undef-value-no-create`, `store.undef-address-no-commit`, `statewrite.undef-no-commit`, `statewrite.undef-inside-parallel`, `store.defined-commits`, `load.zero-init` |

40 obligations: 37 normative, 3 documented interpretations. 3 pinned
nonconformances, all the D-1 capture defect.
