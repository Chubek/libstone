# 14 — Assurance, testing and threat model

Property-based tests support, but do not replace, rule soundness arguments.

| Area | Positive | Adversarial |
|---|---|---|
| Terms | nested binders and type-preserving beta | dangling indices, capture, huge term |
| Kernel | identity, composition, equality | mismatched premise, forged conclusion, foreign theory |
| Definitions | fresh closed constant | self recursion and undeclared variables |
| Dialect | proved derived rule | unchecked rule, hidden axiom |
| Artifact | deterministic round-trip | cyclic DAG, wrong root, bad tag, duplicate keys |
| Tactics | split/refine/solve | malicious constructor, stale goal, loop |
| SMT | replayable UNSAT certificate | solver-only UNSAT, wrong encoding, forged certificate |
| DTT | Pi/application and inductive recursion | inconsistent universes, negative inductives |
| PCC | exact supported IR pair | semantic mismatch and modified endpoint |
| Tooling | clean locked build | source hash mismatch, partial write, stale cache |

Fuzz binary/JSON readers under sanitizers, cap recursion and allocations, and process-isolate untrusted solver and plugin inputs. Use differential checks against an independent prover for small generated statements; differences require investigation, not automatic trust in either prover. Exhaustively enumerate small propositional truth tables as an independent test oracle.

CI proposed lanes: unit tests; negative tests; deterministic replay; sanitizer and fuzz smoke; integration tests against pinned Libstone; reproducible proof corpus. Record compiler, flags, kernel rule version and test logs. Fail closed on missing optional checker for a required checked result.

### Lab
Write a mutation generator changing one rule tag, premise, root statement, assumption or digest. Confirm no mutation can turn an unproved claim into an admitted theorem. Document any equivalent mutations that still produce a valid derivation rather than treating all changes as necessarily invalid.
