# Presburger arithmetic: bounded exact Cooper elimination

This C++17 SDK implements exact quantified linear integer arithmetic with
arbitrary-precision coefficients. It is an independent arithmetic calculus,
not an extension to the trusted HOL kernel.

* Linear terms use a sparse map of variable IDs to signed BigInt coefficients
  and a constant. Atoms are `t <= 0` and `d | t` for constant nonzero
  modulus. Equality is a pair of inequalities; strict inequalities use
  integer shifts. Arbitrary Boolean connectives are supported.
* `eliminate(body,var,universal,limits)` projects one integer quantifier by
  Cooper normalization. `eliminate_prefix` takes binders **inner to outer**,
  each `(variable, universal)`, and emits the quantifier-free projection and
  an exact trace. Variables are globally unique IDs; alpha-rename shadowed
  binders before building the prefix. There is no finite-domain assumption.
* The calculus scales nonzero coefficients to plus/minus one with
  `y = L*x`, retaining `L | y`. It enumerates the negative-infinity
  representatives and every inequality transition boundary plus a congruence
  residue. This covers all integer intervals and periodic congruence classes.
  A universal quantifier is eliminated by negated existential. Divisibility
  moduli are constant, never variable expressions.
* `verify(original,var,universal,step)` and `verify_prefix` reconstruct the
  scaling, period, boundaries, and exact projection from the original input.
  They reject modified traces or outputs. This deterministic arithmetic
  replay is separate from HOL FSP1; no new theorem constructor or unchecked
  axiom. With all free variables assigned, the projection can be evaluated.
* `witness(body,var,values)` uses the same finite complete candidate cover,
  chooses an actual integer in the negative tail when needed, and checks the
  returned value against the original formula. Exhausting a complete cover
  without a witness refutes the existential at those parameter values.
* `tactic()` integrates with existing LibProof's exact linear elimination
  and classical divisibility rule. It produces a signed original-row
  combination proving an integer gcd obstruction, including rationally
  feasible but integer-inconsistent systems. Every returned certificate is
  independently replayed by LibProof. The lightweight row-combination search
  is not complete integer-system solving; Cooper is the separate general
  linear-integer decision route.

The period and formula size can grow exponentially. Coefficient bits,
formula depth/fanout, residue counts, case counts and work are bounded.
Exceeded bounds produce Unknown (no partial equivalence or false unsat).
Nonlinear terms, products of variables, division by variables, and
quantifier-bearing input inside the quantifier-free formula AST are excluded.
The AST has no external serializer in this version. All replay interfaces use
the exact original in-memory model, and a checked arithmetic projection is not
a HOL theorem.

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone \
  cornerstone/Henpeck/Algorithms/Presburger/test.cpp -o /tmp/presburger-test
/tmp/presburger-test
```

Tests include alternating quantifiers, negative/integer residues, a witness
far beyond finite search, tampered traces, the rationally feasible
`x+y=0, x-y=1` contradiction, replay, period exhaustion, and fixed-seed
Boolean/linear differential examples with an exact brute-force guard.
