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

The parser limits source to 64 KiB, depth to 64 and tree size to 4096
nodes; banks contain at most 128 rules. Rewriting is limited to 64 rounds,
100000 rule attempts and 4096 nodes per replacement. Nonlinear or malformed
terms, unbound variables, unproved equations, and exhausted budgets are
errors. These identities are valid over unbounded mathematical integers, not
machine overflow, pointer provenance, memory, or arbitrary target ISA
semantics. Run the relocation range checks separately before emitting bits.
