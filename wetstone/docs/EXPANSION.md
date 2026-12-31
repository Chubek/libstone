# Wetstone extended analysis infrastructure

The expansion preserves the original C++20 API and adds the following executable
components. A complete graph traversal is different from proof of a property.
Diagnostics and inferred facts are not certificates.

## Supported profiles

| Module | Executable capability | Boundary |
|---|---|---|
| semantic-ir | Legacy WIR1/WIR2 plus strict typed modules, target layouts, exceptional SSA, liveness/effects, partitioned memory SSA, concrete 1–64-bit integer execution, transactional rewrites and WIR3 | Strict module profile is opt-in; memory/pointer, floating and atomic execution are not supplied by the integer interpreter |
| sdk | Dependency-ordered passes, shared typed facts, budgets, C ABI, native plugins, parallel function scheduling, persistent incremental products | Native plugins are trusted code; cache products are not proofs |
| abstract-interp | Linear template bounds and exact rational polyhedra, projection, hull, affine assignment, widening and CFG fixpoint | Fourier-Motzkin can be expensive; nonlinear, shape, string and floating-point domains are separate work |
| heap-analysis | CFG fixpoint for allocation-site aliases and possible repeated releases | Weak updates, no pointer contents, field precision, separation logic, or ownership proof |
| interprocedural | Bounded call strings plus unbounded matched-call IFDS and finite-value IDE tabulation | Explicit finite facts/values, budget exhaustion is incomplete |
| symbolic-exec | Instruction-local assertion obligations, fresh dynamic inputs, parallel phis, symbolic object heap, pointer contents and fault paths | Sparse symbolic extents and direct procedure calls; path budgets, unknown operations and native byte ABI remain limits |
| invariant-synthesis | Houdini-style candidate elimination through solver entailment | Caller supplies initialization, transition and candidates; no automated candidate generator |
| termination | Size-change graph composition, finite closure and idempotent descent criterion | Requires sound, complete input size-change graphs over well-founded measures |
| resource-analysis | Maximum acyclic path cost, customizable per-instruction cost, overflow/cycle rejection | No automatic loop bounds, WCET, stack/heap recurrence inference |
| concurrency | Lock-order warnings, all C11 memory orders, C11 SC load/fence rules, consume dependencies, guarded and data-dependent atomic events, aliases, RMW/CAS, mutex/thread lifecycle, race and unsequenced witnesses | Finite event graphs, constructive no-thin-air policy, frontend-resolved language/object semantics; budget exhaustion is incomplete |
| contracts | Solver entailment and byte-region write frame checks | Caller-supplied logical model; no source-level contract parser |
| temporal | Finite protocol automata on CFG, CTL EX/AX/EU/AU/EF/AF/EG/AG | Protocol analysis abstracts CFG feasibility; no LTL/Buchi monitor generator |
| models | Expanded coarse C/POSIX external-call model registry | No argument-specific verified library semantics |
| proof | Finite-domain checks, counterexample replay, Henpeck HOL certificates for Int/Bool obligations and polyhedral integer bounds | Kernel-accepted supported claims only; no general proof synthesis |
| relational | Finite-domain expression equivalence | No whole-program, memory, or unbounded equivalence proof |
| queries | Positive recursive Datalog rules and text parser | No negation, aggregates, deletion or incremental evaluation |
| integration | Typed adapter callback, Shiba30 CFG/SSA native passes, Dynamo native modular analysis, KernIR dependency facts, SequentIR CFG, Henpeck proof replay | CFG and AST imports are structural where semantic information is insufficient; MEMGraph is absent from the examined repository |

## Build

From this directory, `make` builds the CLI and `make check` builds the regression
suite and the C ABI. CMake also registers the expansion test and installs the
CLI and ABI library. The C ABI is declared in `sdk/wetstone.h`.

`wetstone analyze input.wir` emits analysis completion and warning summaries.
`wetstone resources input.wir` returns the maximum acyclic instruction count or
an unknown outcome. `wetstone summarize input.wir` prints structural counts.
`wetstone query input.wql` evaluates positive Datalog rules through fixpoint.

WIR1 is a versioned legacy SSA codec. WIR2 preserves types and metadata; use
`semantic::typed_wire` to serialize and `semantic::read_any` to read either format.
For the stronger module profile and WIR3, see [SEMANTIC-IR.md](SEMANTIC-IR.md).
Inputs are validated structurally and for SSA dominance. Consumers must not
silently erase atomic, exceptional or fixed-width semantics. See [ADVANCED.md](ADVANCED.md)
for the additional profiles, APIs, build dependencies and tests.

Example query:

```
edge(a,b).
edge(b,c).
reach(?x,?y) :- edge(?x,?y).
reach(?x,?z) :- reach(?x,?y), edge(?y,?z).
```

All finite-domain proofs state their domain via the input API. The size-change
checker establishes termination conditional on the supplied relations and
coverage of all calls. Model-checking solver results are specific to their
expression semantics. Solver Unknown and execution truncation propagate to
inconclusive. Do not treat absence of a diagnostic as an unconditional proof.

## Assertion regression

The old bounded checker gathered assertions from completed paths and
evaluated them in final states. This missed an earlier assertion if a later
assumption made the path infeasible and confused loop iterations. The new
executor stores each violation's prefix constraints and symbolic expression
at the exact assertion. The checker inspects these obligations even if the
path later terminates, becomes infeasible or exceeds its exploration budget.
