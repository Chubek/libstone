# FactIR

FactIR is enabled by default. Disable it with `--no-factir` or in `Cephyr.toml`:

```toml
[factir]
enabled = false
```

`--factir` overrides the TOML setting. `--no-cache` controls the separate
Archon generated-source cache; it does not disable FactIR.

FactIR runs per C translation unit after QML, SDK rewrites, and Blackstone, before
`--emit-mir` or the built-in Archon backend. It does not run during preprocessing,
syntax checking, assembly-only inputs, or when invoking a custom SDK backend.

## What is proved

FactIR replaces a native MIR `i64` wrapping `add` with a known zero operand
with a `copy` of its other operand. It also replaces `eq(eq(x,0),0)` with
`copy x` when known bits prove `x` is either 0 or 1. Without that guard, a
nonzero input such as 2 would give the wrong result. Zero recognition is limited to
preceding same-block `const 0` instructions and chains of zero-preserving
copies and integer conversions of that constant. Satie checks the 64-bit
counterexample query for each applicable identity using a bit-blasted modular
adder or Boolean normalization circuit. The pass requires
`UNSAT`, not `SAT` or `UNKNOWN`, and verifies the edited MIR. It does not
change checked arithmetic, reorder instructions, or drop any producer,
load, store, call, terminator, or other potentially observable operation.

After normal target legality checking, Archon can use committed `known_bits_i64`
rows to lower a conversion to a copy or select an immediate shift for a wrapping
multiply. It independently replays SSA bit transfers and uses only the bits
confirmed by both analyses, so stale or inconsistent claims cannot authorize
a rewrite. The conversion retains the low bits and sets the rest to zero or the
sign bit; elision requires proof that all those bits already match. Multiplying
an `i64` by an exact `2^k` produces the same low 64 bits as shifting left by
`k` for `0 <= k < 64`. Checked multiplication is not a candidate. Both
optimizations preserve producers and run on the RV64 native path and on the
AMD64/AArch64 scalar GAS paths. They do not change `--emit-mir`.

## Facts and consumers

After the rewrite, novostone/Datalog computes transitive SSA `dependency`
and `observable_input` relations. The analysis follows operand and block
argument flow within each function and follows values back from terminators
and conservatively modeled effectful or unknown operations.
The dump also includes the base relations with rows, such as `flow`, `sink`,
`control_edge`, `direct_call`, and `function` (function ordinal and name).
This is not memory alias analysis or an interprocedural dependency closure.
Separately, bounded forward propagation computes i64 zero/one masks for
constants, bitwise operations, conversions, safe known shifts, unsigned
narrow load results and integer comparisons. Block parameters intersect masks
across all predecessor edges, including backedges. Unknown parts are not
guessed, and the analysis neither folds memory reads nor infers their effects.
`known_bits_i64` dump tuples are `(function ordinal, SSA value, zero mask,
one mask)`, with masks displayed as unsigned decimal integers.

FactIR stages each translation unit's facts in memory and publishes a single
result tied to the exact verified MIR and target identity. Budget exhaustion
discards partial hints. Neither the CLI nor the embedding API needs a scratch
database, and competing compilations share no fact state. The completed
relations feed several backend decisions:

| Stage | Supported backend paths | Use |
| --- | --- | --- |
| Legalization and instruction selection | RV64I/RV64IM native, AMD64/AArch64 scalar GAS | Independently confirmed `known_bits_i64` facts enable the conversion and multiply optimizations above. |
| Machine optimization and scheduling | AMD64/AArch64 scalar GAS, RV64 native | Scalar emission skips a reload when the immediately preceding same-block instruction already left the exact input in the required scratch register. RV64 uses an equal-depth scheduling preference without changing verified dependencies or effects. |
| Register allocation and frame layout | RV64I/RV64IM LP64 native | Demand facts guide spill choices and nominate block-local spill slots for reuse; the backend independently verifies register and slot contents. ABI and cross-block values keep private homes. |
| Final emission | AMD64, AArch64, RV64I/RV64IM GAS | A confirmed control edge can fall through to the adjacent emitted block without losing edge copies. On AMD64 and AArch64 an immediately produced `i64` return can avoid an epilogue reload. Raw encodings and physical records do not use the fallthrough optimization. |

If Datalog
exhausts its fact or work budget, no facts are exported or consumed, and the
independently proved MIR rewrite can still apply.

## Explicit outputs

```sh
cephyr --emit-mir -o output.mir input.c \
  --factir-smtlib=obligation.smt2 --factir-facts=relations.txt
```

These optional side files require enabled FactIR and exactly one C input.
They are published after the primary compilation succeeds, to distinct new
files (not stdout), with mode `0600`. Each file is published atomically without
replacing an existing destination; the side files and the primary output are
not a single publication transaction. A unit with no candidate produces an SMT-LIB file
with no query; a unit with candidates records one obligation and solver
result per applicable identity. Without these flags no FactIR files are published.

To inspect FactIR's add-zero proof in isolation, disable
[Blackstone](../README.md#blackstone-mir-optimization) and omit QML passes.
An earlier pass may already have simplified the addition, leaving no FactIR
candidate.

## Typed relations

`FactIR.hpp` also publishes typed relations over the verified Archon MIR. Each
row carries an explicit `ProofStatus`, and the three classes are never merged:

| Status | Meaning | May authorize a rewrite? |
| --- | --- | --- |
| `proven` | An exact structural consequence of the verified MIR. | Yes. |
| `conservative` | A sound over-approximation. | No. It may only be consumed in the direction where the over-approximation is safe. |
| `statistical` | Measured profile evidence, not a proof. | No. It may only influence a heuristic. |

`authorizes_rewrite(status)` is true only for `proven`. Rows are stored sorted
by status first and then by the relation's key fields, so an export can never
be read as one undifferentiated set. Every row also has a `stable_id()`: an
FNV-1a content hash over the relation name, the status and the row fields. It
depends only on content, never on insertion order.

`build_relations(const ArchonMIRModule &)` is the producer. It consumes the
same module struct that the verified MIR visitor (`cephyr_visit_mir`) hands out,
and `run()` stores the result in `Result::relations` and appends it to the
`--factir-facts` dump.

| Relation | Row | Meaning | Producer | Status | Consumers |
| --- | --- | --- | --- | --- | --- |
| `loop_header` | `LoopHeaderRow` | A block that dominates one of its predecessors and is the target of that back edge. `latches` is the number of back edges, `body_size` the size of the union of their natural loops, `depth` the nesting depth. | Exact iterative dominator fixed point over the function CFG. If the bounded fixed point does not converge, **no** loop rows are emitted for that function. | `proven` | Loop optimisation, LICM, unrolling, scheduling, QML pass requirements. |
| `induction_variable` | `InductionVariableRow` | A loop-header block parameter whose unique latch updates it with `add`/`sub` of a value. `step` is set only when `constant_step` holds. | The same loop analysis. `proven` requires one latch, one preheader and a same-block constant step; any other additive recurrence is `conservative`. | `proven` / `conservative` | Strength reduction, trip-count analysis, vectorisation legality, unrolling. |
| `call_target` | `CallTargetRow` | A call site. `callee` is non-empty only for a direct call. | Instruction scan of `ARCHON_MIR_CALL` / `ARCHON_MIR_CALL_INDIRECT`. | `proven` for a direct call, `conservative` for an indirect call (the target set is unknown, so no callee is claimed). | Interprocedural analysis, inlining, effect summaries, devirtualisation. |
| `function_effect` | `FunctionEffectRow` | Whole-function may-properties: reads/writes memory, may trap, direct/indirect calls, returns a value, and `pure`. | Instruction and terminator scan. `pure` requires every opcode to be in the known-pure set and no call or `trap` terminator. | `conservative` only. | Scheduling, motion and speculation legality, alias and memory analyses. |
| `escaping_value` | `EscapingValueRow` | An SSA value that leaves the function's local scope: returned, stored, or passed as a call argument. | Instruction and terminator scan. | `conservative` only (the value escapes, but no aliasing claim is made). | Escape analysis, stack promotion, register allocation, frame layout. |
| `branch_probability` | `BranchProbabilityRow` | A per-edge probability in `[0, 1]`. | **Unproduced.** FactIR has no profile input, so `build_relations` never emits this relation. Rows can only be attached from measured profile data through `RelationSetBuilder::add`. | `statistical` only; any other status, or a non-finite or out-of-range probability, throws `std::invalid_argument`. | Block layout, if-conversion, inlining heuristics. |

### Limitations that are reported, not hidden

* `induction_variable` matches block-parameter phis only. The native MIR
  lowering keeps most loop-carried values in locals, so ordinary C loops
  currently produce `loop_header` rows but no `induction_variable` rows. This is
  a real gap in the producer, not a claim that such loops have no induction
  variable.
* `branch_probability` is defined but unproduced. Nothing in FactIR populates it.
* `loop_header` and `induction_variable` are derived from the CFG only. They do
  not claim anything about trip counts, memory dependence or termination.

### Snapshot semantics

`RelationSet` is an immutable snapshot. Copies share one `const` payload, so an
iterator obtained from a snapshot stays valid for as long as any copy of that
snapshot is alive. Adding facts never mutates a snapshot:

* `RelationSetBuilder` is a mutable accumulator; its state is not a snapshot.
* `RelationSetBuilder::freeze()` returns a new immutable snapshot. Freezing
  twice yields equal snapshots.
* `RelationSet::extended(other)` returns a new snapshot and leaves both inputs,
  and every iterator into them, untouched.

`Relation` construction sorts by status and key fields and removes duplicates,
so the export order and the `stable_id` values are deterministic and independent
of insertion order.

### Tests

`tests/test_factir_relations.py` compiles a consumer against `FactIR.hpp` with
`-std=c++20 -I cornerstone/Cephyr` (plus the project's include directories) and
asserts status-first ordering, stable identifiers, proof-status separation,
rejection of non-statistical branch probabilities, and snapshot immutability.
