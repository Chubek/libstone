# 11 — Proof-producing synthesis

The synthesis subsystem should produce a candidate program p and evidence of spec(p), rather than claim correctness from sampling.

```text
Spec(input, output)
  → search grammar / types / cost model
  → candidate p
  → verification condition forall x. Pre(x) → Spec(x, eval(p,x))
  → checked derivation or counterexample or unknown
  → accept (p, theorem) only if admitted
```

## Existing LibSynth bridge
firestone/libsynth/ProofExtraction.hpp supports generic replay with caller-supplied steps and an apply callback. Treat its output as scoped evidence: it is not a universal proof checker. Add adapters that generate Henpecked terms and checked derivations for exactly supported claims. Candidate cost, search traces, pruning and CEGIS are not kernel inference rules.

For CEGIS, counterexamples refine candidate search only after validation. Termination or infeasibility cannot be inferred merely from a bounded search returning no solution. A verified program may be optimal only if its cost semantics and an exhaustive/lower-bound proof are checked.

## Lab
Synthesize a BV8 function equal to doubling input from a small grammar. Exhaustive finite evaluation can be formalized as a finite-check certificate, with checked enumeration coverage. Alternatively use a checked SAT bit-vector refutation. Change the spec at one input and verify the old certificate cannot be reused.
