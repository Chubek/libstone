# LLX-A checked relocation arithmetic

The ArchLLD proof SDK exposes two concrete certificate profiles. An ordinary
relocation claim records `S`, `A`, `P`, signedness, field width (1–64 bits),
and its proposed unsigned field bit pattern. The mathematical value is
`S + A` or `S + A - P`, without native overflow. The certificate checks its
exact equality to the unsigned or two's-complement-decoded field value and
both representability bounds. Layout claims check `start = alignment * q`,
`end = start + size`, and `prior_end <= start`; alignment must be a positive
power of two. This does not prove unrelated ELF semantics, symbol resolution,
relocation kinds involving split or scaled instruction fields, allocation
optimality, executable behavior or complete linker correctness.

`prove_relocation` and `prove_layout` admit ground FSP1 arithmetic claims
using the Firestone LibProof finite decision rule. `verify_relocation` and
`verify_layout` independently deserialize the certificate, reconstruct the
exact judgment from the supplied data and replay it in the axiom-free kernel.
The caller must supply independently obtained, authoritative linker inputs.

The producer also replays each tactic certificate against its exact requested
judgment before returning it; callers verifying an untrusted certificate must
still invoke the corresponding verification API. Loader evidence additionally
checks region ordering and extents (using alignment 1), fixup bytes within
the region's declared size, and non-overlapping claimed fixup fields. It does
not authenticate the source image, prove all required relocations were
recorded, or validate the claimed symbol-resolution and relocation semantics.

## Symbolic pattern-action rules

`rewrite_expression` reads mathematical integer expressions and rewrite
banks using the vendored `sfsexp` parser. Expressions are identifiers, decimal
integers, `(+ x y)`, `(- x y)`, `(neg x)`, and `(* x y)` when linear (one
operand constant after affine normalization). Both sides of a rule may use
`?name` whole-expression variables. Repeated variables match equal syntax;
all action variables must be bound on the pattern side. Literal identifiers
are not accepted as rule variables: use `?S`, not `S`, in a rule bank.
Example:

```lisp
(rules
  (rule (+ ?x 0) ?x)
  (rule (+ 0 ?x) ?x)
  (rule (- ?x ?x) 0)
  (rule (+ ?x (neg ?x)) 0)
  (rule (* ?x 1) ?x))
```

Rules are not a trusted optimization authority. Each equation must be
proved for mathematical integers by Henpeck's Presburger tactic, and its
certificate is replayed by LibProof before the bank is admitted. Rules apply
bottom-up, in bank order, only if they strictly reduce syntax size. The
bounded pass returns the last proven expression and one FSP1 certificate
for the original/result symbolic equality. `verify_equivalence` accepts
that exact pair and replays its axiom-free proof independently. No arbitrary
callbacks or external code execution take place in the LLX-A profile.
The tactic is bounded and not a complete Presburger solver; rejection can mean
failure to find a certificate rather than falsity of the equation. Graph
policy pattern-actions are separately validated proposals, not certified
equivalences or proofs of link behavior.

The parser limits source to 64 KiB, depth to 64 and tree size to 4096
nodes; banks contain at most 128 rules. Rewriting is limited to 64 rounds,
100000 rule attempts and 4096 nodes per replacement. Nonlinear or malformed
terms, unbound variables, unproved equations, and exhausted budgets are
errors. These identities are valid over unbounded mathematical integers, not
machine overflow, pointer provenance, memory, or arbitrary target ISA
semantics. Run the relocation range checks separately before emitting bits.

## Dependency graph

Edges point from dependent to dependency; affected nodes include the queried
root. Strong components include endpoints not explicitly declared as vertices,
and their output is sorted. SCC discovery uses an iterative traversal, so deep
chains do not consume the C++ call stack. Existing limits are one million
explicit vertex entries and four million edge entries; implicit endpoints are
bounded by the edge count, not the explicit-vertex limit.

## Test integration

`tests/loader_proof_test.cpp` exercises internal evidence mutation and can be
built against the ArchLLD library with the ArchLLD and ArchBFO include paths.
It is not currently registered with CTest. The standard proof and graph tests
are registered by the project.
