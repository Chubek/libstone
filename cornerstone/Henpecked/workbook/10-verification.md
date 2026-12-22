# 10 — Program, compiler and machine verification

Start with a pure, total, finite-width expression evaluator and then widen to realistic semantics. Formalize a language syntax and interpretation; proving rewriting correctness requires stating observational equivalence, not simply equality of syntax.

## Novostone PCC
Current PCC documentation describes deterministic optimization artifacts and local SMT-LIB2 proof obligations for supported i32 rewrites with explicit modulo-2^32 semantics and structural replay. Integrate first:
1. Read and verify exact IR snapshots and corresponding transformation metadata.
2. Translate the semantics of supported operations and side conditions into a versioned Henpecked theory.
3. Prove each allowed rewrite preserves the chosen observable outcomes.
4. Check proof certificates bound to source and target hashes and exact encoding.
5. Compose adjacent transformations transitively with matching endpoints.
6. Return checked only for this model and coverage; do not extend local evidence to native code or unsupported memory models.

Example claim: for any BV32 x, x * 2 = x << 1 under wrapping bit-vector semantics. For C signed arithmetic, overflow, evaluation order, traps and definedness may require different obligations.

## Hoare logic

```text
{P} C {Q}
```

Partial correctness means if C terminates from a P-state without disallowed behaviors, Q holds; model exceptions and faults explicitly. Total correctness additionally proves termination. For a while loop, supply invariant I, prove initialization, preservation and I ∧ ¬guard implies Q; add a well-founded variant for total correctness.

Separation logic requires an explicit heap/resource model; frame rules rely on locality and noninterference. C11 verification must handle provenance, lifetimes, alignment, aliasing, arithmetic, volatile/atomic operations and undefined behavior. Start with a defined subset.

## Hardware and concurrency
Architecture models: instruction encodings, register state, memory, flags, exceptions, privilege effects and nondeterminism. Verify encoder/decoder round trips on well-formed instructions; decoding aliases require normalization. For concurrency define labeled transitions, fairness assumptions and memory model. Invariants prove safety; liveness requires appropriate fairness and progress reasoning, not unconstrained bounded tests.

## Exercise
Build a proof obligation for constant folding on pure BV32 expressions; compose two checked rewrites. Include SAT counterexample, unsupported instruction, changed endpoint, and an effectful operation with missing side conditions. Next formalize a loop invariant and verify that weak invariants fail to establish the postcondition.
