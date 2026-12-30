# 08 — SMT, SAT, arithmetic and equality saturation

## SMT contract
For supported assumptions Γ and goal P, encode Γ ∧ ¬P. Preserve the semantics of each operator and type, including signed/unsigned bit-vector meaning. If the SMT problem is unsatisfiable and the unsatisfiability proof is checked with a sound encoding, conclude Γ ⊢ P in the named model. A satisfiable result only refutes the claim when its model is validated against the original semantics.

```text
goal → fragment identification → typed encoding + map → solver
solver output → certificate parser → certificate replay
checked proof of encoding + justified encoding → kernel admission
```

Never grant checked status to a raw solver string, an unchecked translation, a boolean returned by an FFI, or a status enum. Distinguish:
- CHECKED: full derivation replayed in the named foundation
- AXIOM_DEPENDENT: checked relative to declared user axioms
- COUNTEREXAMPLE: model validated against original goal semantics
- UNKNOWN: proof unavailable, unsupported theory or inconclusive result
- INCOMPLETE: open goals/holes
- RESOURCE_LIMIT / ERROR: no proof admission

## Certificate roadmap
1. Propositional proof replay; resolution checker.
2. LRAT first (explicit hints), DRAT optional through a checked conversion or checker. Verify correct variable declarations, CNF construction, clause addition/deletion and final empty clause.
3. Bit-vector proof bridge: bit-blast with checked semantic equivalence, then SAT refutation replay. Respect width and modular semantics.
4. Equality/congruence closure: replay actual equality edges, substitutions and congruence steps.
5. Arithmetic: rational linear inequality certificates with exact coefficients; integer-specific steps need separate justification. Never use floating-point approximation as a proof.
6. SMT Alethe/LFSC subset: version rule sets, reject unsupported inference rules. Prove/check translation to kernel logic.
7. Equality saturation: capture explanations from firestone/libeqsat or add an explanation-producing adapter, then reconstruct transitivity and congruence derivations.

## Existing component
Headstone SMTLIB2 is the default SAT search backend for Henpeck's SAT-backed
algorithms. For HOL proofs, Henpeck submits the CNF that LibProof will reconstruct
during replay. The backend supplies candidate assignments or RUP additions; the
LibProof encoding, RUP checker, and logic and policy checks remain the theorem
authority. DPLL(T) adds only theory lemmas with checked derivations. This
integration does not extend the supported HOL fragments or certify SMT-LIB
session results as HOL theorems.

### Lab
Solve examples/bitvector.smt2 with an appropriate solver if available; independently check a generated certificate. A naked UNSAT must remain unknown for proof admission. Change modular multiplication to signed overflow semantics and verify the translation refuses the mismatch.
