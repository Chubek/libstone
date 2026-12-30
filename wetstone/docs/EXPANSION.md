# Wetstone extended analysis infrastructure

The expansion preserves the original C++20 API and adds the following executable
components. A complete graph traversal is different from proof of a property.
Diagnostics and inferred facts are not certificates.

## Supported profiles

| Module | Executable capability | Boundary |
|---|---|---|
| semantic-ir | Typed SSA metadata, validation, WIR1 legacy SSA text codec, single-partition Memory SSA | Extended types are metadata; no general typed operational semantics or metadata serialization |
| sdk | Dependency-ordered passes, shared typed facts, per-invocation budget, C ABI | No dynamic plugin loader, parallel scheduling or persistent cache |
| abstract-interp | Linear template interval bounds, join/widen/forget, interval projection | No LP solver or general polyhedral, shape, string, floating-point, polynomial domains |
| heap-analysis | CFG fixpoint for allocation-site aliases and possible repeated releases | Weak updates, no pointer contents, field precision, separation logic, or ownership proof |
| interprocedural | Finite subset reachability with matched bounded call strings, client flow functions | Depth exhaustion is incomplete; no IDE or unbounded tabulation |
| symbolic-exec | Instruction-local assertion obligations, fresh dynamic input symbols, simultaneous phi operand reads | No symbolic heap, unsupported effects/results are approximate, no unbounded proof |
| invariant-synthesis | Houdini-style candidate elimination through solver entailment | Caller supplies initialization, transition and candidates; no automated candidate generator |
| termination | Size-change graph composition, finite closure and idempotent descent criterion | Requires sound, complete input size-change graphs over well-founded measures |
| resource-analysis | Maximum acyclic path cost, customizable per-instruction cost, overflow/cycle rejection | No automatic loop bounds, WCET, stack/heap recurrence inference |
| concurrency | Lock-order cycles, trace lockset possible race warnings | Explicit events, no C11 memory-model proof or happens-before analysis |
| contracts | Solver entailment and byte-region write frame checks | Caller-supplied logical model; no source-level contract parser |
| temporal | Finite protocol automata on CFG, CTL EX/AX/EU/AU/EF/AF/EG/AG | Protocol analysis abstracts CFG feasibility; no LTL/Buchi monitor generator |
| models | Expanded coarse C/POSIX external-call model registry | No argument-specific verified library semantics |
| proof | Finite-domain exhaustive expression checks, counterexample replay | Explicit finite domains only; no Henpeck proof exporter |
| relational | Finite-domain expression equivalence | No whole-program, memory, or unbounded equivalence proof |
| queries | Positive recursive Datalog rules and text parser | No negation, aggregates, deletion or incremental evaluation |
| integration | Typed adapter callback and explicit conversion assumptions | Consumer-specific adapters for Shiba30, Dynamo, MEMGraph, KernIR, Henpeck, etc. still need implementation |

## Build

From this directory, `make` builds the CLI and `make check` builds the regression
suite and the C ABI. CMake also registers the expansion test and installs the
CLI and ABI library. The C ABI is declared in `sdk/wetstone.h`.

`wetstone analyze input.wir` emits analysis completion and warning summaries.
`wetstone resources input.wir` returns the maximum acyclic instruction count or
an unknown outcome. `wetstone summarize input.wir` prints structural counts.
`wetstone query input.wql` evaluates positive Datalog rules through fixpoint.

WIR1 is a versioned legacy SSA codec. Use `semantic::write` to produce the input.
The file is validated structurally and for SSA dominance on import. The richer
semantic metadata is deliberately kept separate from WIR1; consumers must not
silently erase atomic, exceptional or fixed-width semantics.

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
