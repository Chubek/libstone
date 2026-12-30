# Lazy DPLL(T) SMT with checked theory lemmas

`henpeck::algorithms::smt::Solver(options).solve(theory, judgment, policy, limits)`
runs a lazy Boolean abstraction over the Headstone SMTLIB2 CDCL backend. The active Boolean assignment selects signed
atoms. A theory-conflict provider must return a certificate of False from a subset
of those exact signed atoms. Its certificate is independently replayed through
LibProof; the assumptions are discharged into a closed blocking lemma, and the next
CDCL query includes it as a new Boolean constraint. The final Boolean refutation
is replayed with every theory lemma discharged via implication introduction and
elimination. Every exported certificate proves the original goal under exactly
its original assumptions. There is no new trusted kernel inference or raw
external solver success flag.

Built-ins:

- Ground congruence closure, equality/disequality clashes, and predicate
  congruence using the existing checked LibProof equality proofs.
- Exact signed affine integer contradiction, order and equality entailment via
  Fourier–Motzkin certificates and integer strictness. Unused rows in
  single-combination conflicts are removed; equality uses two checked combinations. Congruent affine symbols are exchanged as
  independently proven integer equalities.
- Bit-vector theory consistency via the CDCL BitBlastRUP path, including
  fixed-width arithmetic and bitwise operators covered by LibProof.
- Optional explicit array read-over-write laws. `ArraySignature` represents
  arrays at fixed index/element sorts as HOL functions, with typed curried
  store. `extend(theory)` adds the named store constant and two *closed
  named axioms*: read(store(a,i,v),j)=v when i=j, and read(store(a,i,v),j)
  =read(a,j) when i differs from j. Register the signature in
  `Options.arrays` and explicitly allow those names in the proof policy.
  The provider matches actual ground read/update applications, checks the
  exact schema, proves the guard and derives the equation by ordinary
  Axiom/ForallElim/ImpElim. Resulting theorems retain AxiomDependent status.
- Optional explicit integer order schemas from `IntegerOrderSignature`
  (negative ≤ and < complements, antisymmetry). As with array laws they
  must be separately extended and allowed by name, and are *not* implicit
  axioms. With them the reasoner transfers negative affine rows to positive
  rows and proves equality from two opposite linear bounds, communicating
  it back to EUF/arrays. This explicit-axiom compatibility path preserves
  prior provenance; omitting it uses the built-in signed linear checker.
- A bounded, certificate-only `add_provider(name, callback)` extension
  seam; untrusted or defective proposals must match the current signed
  atoms and pass the kernel. Native C++ callbacks themselves are not sandboxed.

`smt::tactic(options)` returns a LibProof tactic. The result status distinguishes
Checked/AxiomDependent, Counterexample, Unknown, ResourceLimit and Error.
Abstract Boolean assignments are separately exposed as diagnostic data,
**not** a concrete theory model. The exact existing finite reflective
evaluator is required for a claimed counterexample. Every logical authority
remains in existing LibProof replay.

This is actual model-driven theory lemma learning, but it restarts the
Boolean CDCL engine between rounds instead of retaining a mutable integrated
CDCL(T) trail. It is not complete general Nelson–Oppen combination, QF_LIA,
QF_AUFBV or quantifier handling; there is no array extensionality solver,
arbitrary array models, mixed-theory Nelson–Oppen arrangement enumeration,
or complete unbounded arithmetic SAT/model construction. Unsupported,
budget-exhausted and non-refuted abstractions produce explicit Unknown or
ResourceLimit, never an admitted theorem. Default axiom policy remains
deny-by-default; extended integer/array schemas are separate explicit theory
assumptions, with provenance preserved.

The tests exercise multi-round Boolean refinement, affine/EUF/BV/array
interactions, both directions of equality exchange when the order schemas
are allowed, exact claim/policy replay, adversarial provider rejection,
resource failure and concrete BV witnesses.

## Built-in signed Int order and equality

Default DPLL(T) now includes signed Int order facts directly in the checked
linear certificate and exchanges equalities established by two independent
linear combinations. This discharges multiple negative inequalities and
arithmetic-to-EUF equalities without adding any named order axioms.
The explicit `IntegerOrderSignature` path remains available for compatibility
and retains its original named-axiom policy and provenance. Array store
semantics are still explicit named assumptions. This is not a complete
unbounded integer solver or a proof of Nelson–Oppen completeness.
