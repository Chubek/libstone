# 12 — Libstone integration contracts

Repository paths below were inspected or identified in the preceding design discussion; verify current master and actual interfaces before implementation. This workbook does not mutate other subsystems.

| Existing component | Integration contract | Acceptance |
|---|---|---|
| firestone/libtype/SystemF.hpp | Adapt type operations and terminology; don't assume System F is HOL or DTT | scope/type substitution regression, clear distinct IRs |
| firestone/libfront, liblr, libdsl | Optional frontend/parser support | source spans, grammar acceptance and error recovery |
| firestone/libmeta | Syntax extension and hygienic macros before elaboration | expansion provenance, no trusted theorem creation |
| firestone/librewrite, libtrs | Produce explicit rewrite traces | replay rule instantiation and side conditions |
| firestone/libeqsat | Explanation path, congruence and extraction | invalid e-class equation rejected |
| firestone/libsynth | Candidate generation and replay evidence | exact semantic claim admitted only by kernel |
| firestone/libbignum | Exact arithmetic where checked | no rounding and no silent overflow |
| headstone/SMTLIB2 | Typed query encoding and certificate conduit | unsupported/missing proofs remain unknown |
| headstone/CCAMR | Tactic DSL and scripting bindings | sandbox or isolate native code, no theorem constructor |
| headstone/Xtl | Package/build metadata, theory lockfiles | pinned inputs, dependency cycles rejected |
| wetstone/verification | Translate proof obligations and assumptions | admit only checked obligations, retain legacy solver status separately |
| wetstone/symbolic-exec | Symbolic state/path condition bridge | check paths, traps and definedness |
| novostone/PCC | Attach kernel proof to precise replay artifact | endpoint and semantic ID binding |
| novostone/MLVM | IR semantics and pass verification | explicit dialect and version semantics |
| novostone/Datalog | Finite fact indexing and rule search | derived fact includes validated derivation |
| cornerstone/Dynamo | Verified rewrite search and superoptimization | each accepted transformation independently checked |
| sandstone/archml | Architecture theories | scope encodings, aliases, machine semantics |
| millstone/kernels | C11 verification targets | subset, assumptions and UB coverage |

## Suggested shared library boundaries
If authorized, factor kernel-only headers into firestone/libproof: Core, Symbol, Term, Binder, Substitution, DeBruijn, Context, Judgment, Inference, Theorem, Kernel, Theory, TheoryEnvironment, HOL, FOL, ProofTerm, Certificate, CertificateChecker, Serialization and Diagnostics. Other headers (Elaborator, Metavariable, Unification, ProofState, Tactic, Tacticals, ProofSearch, Simplifier, Congruence, Resolution, Paramodulation, Induction, Reflection, TheoremIndex, DependencyGraph) belong outside the trusted subset unless audit establishes otherwise. DTT heads: Universe, DependentType, Inductive, Positivity, Termination, Normalization, DefinitionalEquality, TypeChecker.

## C / Lua boundary (proposed)
Opaque checker, theory and theorem handles; checked provenance query; structured diagnostic and release functions. Never accept pointer arithmetic, unsafe byte casts or deserialized handles as admission. For CCAMR/Lua, pass a serialized goal and return only candidate IR, with limits. Untrusted native modules run out of process. For typed APIs, reject stale handles across snapshots.

### Lab
Implement one adapter against the current PCC API before attempting all others. Record interfaces, commit, supported fragments, ownership rules and failure paths in an adapter README. Test with absent solver and deliberately mismatched artifact.
