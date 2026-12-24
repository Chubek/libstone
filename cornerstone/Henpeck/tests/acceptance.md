# Production acceptance matrix (not run)

Test IDs and requirements. The separate Python tests cover only the implicational miniature.

- K001: identity from empty context accepted.
- K002: composition from empty context accepted.
- K003: failed modus ponens (wrong premise) rejected.
- K004: bad binder index and ill-typed application rejected.
- K005: forged theorem claim, unjustified context discharge rejected.
- K006: invalid constant definition and recursive cycle rejected.
- K007: axiom dependency follows all imports and policy rejects extra axioms.
- K008: incompatible theory identity/rule version rejected.
- I001: canonical artifact roundtrip and deterministic digest.
- I002: malformed/oversize/cyclic/truncated artifact rejected.
- I003: altered root conclusion, assumption or premises rejected unless still a valid derivation of the exact claim.
- F001: precedence, qualified names, spans and explicit implicit args.
- F002: ambiguous elaboration or holes cannot export checked theorem.
- T001: tactics prove representative core theorem set.
- T002: runaway simplifier reports limit without admission.
- T003: malicious tactic or native plugin cannot manufacture checked theorem.
- S001: propositional refutation certificate replay.
- S002: valid bit-vector encoding + checked proof.
- S003: naked UNSAT, wrong encoding, incompatible proof or model not admitted.
- P001: exact PCC supported rewrite at both endpoints admitted.
- P002: modified endpoint, UB/trap mismatch, unsupported semantics not admitted.
- D001: DTT Pi intro/application and universe levels.
- D002: inconsistent universes, negative inductive and nonterminating recursion rejected.
- B001: pinned package build and deterministic replay under two schedules.
- B002: no implicit unsafe foreign code in kernel process.
- L001: stale editor revision never overwrites newer results.
