# 19. Corrective round: semantic and verification hardening

Status: **executed and evidenced**. This document records what the corrective
round changed, why, and what the evidence does and does not establish. It is
the authoritative account for this round; where an earlier document claimed
completion that the evidence did not support, this document supersedes it.

## 1. Why the round happened

The previous revision shipped a large feature surface with release text that
equated compiled interfaces, documented bindings and bounded tests with
completed semantics. Independent review found concrete defects in the
canonical evaluator and in the proof/authorization paths. Passing tests had
been obtained partly by changing a second evaluator to mirror the first, so the
suite was not independent evidence of correctness.

The round therefore prioritized **semantic correction and verification
hardening** over new features:

- an instruction/operation is a state transformation whose semantics is
  authoritative;
- no hash, self-reported verdict, trusted boolean, bounded run, random test, or
  solver timeout counts as an independently checked proof;
- unsupported semantics produce an explicit conservative outcome;
- every remaining limitation is stated.

## 2. Defects found and corrected

| # | Defect | Fix | Evidence |
| --- | --- | --- | --- |
| 1 | `eq_i32(2,4)` compared operands at the 1-bit predicate width and reported *equal* | compare at the operand width; signed compares sign-extend at that width | `semantic_vectors_test`, §3 tables, W04 SMT |
| 2 | `sext` was a reinterpretation | genuine sign extension from the source width | §4 tables; 2.29M cross-checks |
| 3 | shifts read the shift amount at the wrong width / relied on host shifts | saturating shift amount at the operation width (`s >= w`) | §5; z3 discharges; W01 §13 |
| 4 | `Parallel` derived write sets from a state **diff**, so a write of an unchanged value was invisible (D‑1) | explicit committed-write log; per-child slice; sequential collapse; nested commits logged | W02 59/59 obligations; dedicated regression |
| 5 | `Freeze` returned a defined value after a trap or budget exhaustion | propagate execution failure; `freeze(undef/poison)` still defines | W02 U7–U10; W03 probes |
| 6 | `Call` bounded **AST depth**, not recursion | bound `MachineState.call_depth` | W03 D1 probes; W02 call probes |
| 7 | legacy pipeline `execute` authorized a proof-required stage from `verified==true`, an id prefix, or a self-hashed certificate (F‑1) | legacy path refuses and directs to the strict executor; `certificate_ok` never authorizes | W06 67 checks; updated pipeline/forge/integration assertions |
| 8 | SMT encoding compared at the result width, reimplemented `sext`, relied on SMT shift semantics, encoded `Select` as `c == 1`, and treated division as total | faithful encoder: operand width, real sign extension, `ite` saturation, non-zero condition, explicit definedness guards; unsupported constructs rejected | W04 141 checks; 14 real z3 discharges incl. a `sat` counterexample and guarded division |
| 9 | `a06` canonicalization **narrowed** terms (`Add_32(x_8,0) -> x_8`), certifying a false equivalence in context | width-changing replacements insert `Zext`; narrowing is refused | narrowing pair is now `unknown`; same-width rule still `certified` |
| 10 | `solver_token` mapped a backend's typed `Certified` + prose to `unsat`, so an unvetted hook could fabricate a proof | only a literal `sat`/`unsat`/`unknown`/`timeout`/`error` token is accepted | prose `Certified` answer is now `unknown` |
| 11 | four independent, divergent canonicalizers (rewrite, synthesis, proof, lowering) with unsound rules | one shared `normalize.hpp` with per-rule preconditions and domains; engines delegate | W07 86 checks; false proof withdrawn; four dangerous-op sets unified |
| 12 | synthesis budget was per-verification, not global | one charged ledger per run | W07 |
| 13 | replay certificates were metadata hashes | separate integrity / structure / provenance / declared verdict / semantic replay; only replay can prove | W05 54 checks incl. forged, self-hashed, unrelated, tampered, malformed |
| 14 | the pipeline replay adapter validated artifact hashes but replayed witness terms from the same untrusted document, unbound to those hashes | the adapter requires the canonical witness terms to hash to exactly the obligation's source/target identities | W11 D1 reproduction now refused; positive control still authorizes |
| 15 | the declared domain width bound only the first occurrence of a variable, so a wider nested occurrence was evaluated on the narrower domain (a false rewrite was proved and authorized) | every variable occurrence must match the declared domain width, in both replay engines | W11 D2 reproduction refused, including end-to-end strict authorization |
| 16 | `freeze` of a void statement manufactured a defined width-0 pseudo-value, bypassing the value-less-child rule of `Parallel` | `freeze` is undefined for a void operand (effects still occur) | W11 D3 reproduction refused; contract and adversarial suites green |

## 3. Evidence

All commands run from `cornerstone/Dynamo`, C++20, `-Wall -Wextra`, with an
ASan+UBSan build for the corrective tests.

| Area | Result |
| --- | --- |
| CTest (Debug) | **71/71 passed** |
| `semantic_vectors_test` | 99 vectors; exhaustive widths 1–8 and boundary sets to 64; ~2.29M `sem::eval` vs independent reference cross-checks |
| `oracle_crosscheck_test` | 35,254 exhaustive/random cases, **0 mismatches**; 9/9 spec probes agree; **10 real z3 discharges** plus a `sat` negative control |
| `proof_backend_test` | 141 checks; **14 real z3 discharges**; mock/unknown/timeout/sat never prove |
| `certificate_replay_test` | 54 checks; forgery, self-hash, wrong obligation, tampered rule, malformed JSON all rejected |
| `exec_contract_test` | 136 checks, 59 obligations, 0 known defects, 3 mutants rejected |
| `pipeline_authorization_test` | 67 checks; strict acceptance and fail-closed refusal |
| `bridge_test` | 119 checks; unsupported constructs rejected explicitly |
| `normalize_test` | 86 checks; effectful subtrees not reordered; unsound mutant rejected |
| `program_lowering_test` | 75 checks; two certified hops + 8/8 bounded concrete correspondence per hop, and a corrupted lowering is refuted |
| `orchestration_test` | 65 checks; six Forge stages with honest per-stage verdicts |
| `adversarial_test` | 167 guards, 0 holes; SMT-vs-evaluator fuzz 1600/1600 definedness and 1457/1457 value agreement, z3-confirmed; write-log attacks, certificate forgery, strict pipeline refusals |
| `dynamo.execute-cli` | public driver runs the Forge project end to end; missing project fails closed |
| `dynamo check` | passes on examples/10, 11, 12 (contract validation only) |

`docs/17-bitvector-semantics.md` is the normative bit-vector/execution
specification (including exhaustive tables); `docs/18-execution-contract.md`
is the execution contract with its obligation index.

## 4. What the evidence establishes, and what it does not

**Established.** The canonical evaluator agrees with an independently written
oracle on the enumerated domains; the enumerated bit-vector identities are
discharged by a real SMT solver; replay genuinely re-executes its witness; the
strict pipeline refuses forged or unrelated authorization; proofs are no longer
produced from typed backend hints, self-hashes or narrowed canonical forms.

**Not established.** Universal equivalence of programs; correctness outside the
enumerated widths/domains; that an artifact's payload implements its declared
semantics (strict authorization binds the declared terms); whole-program
lifting; loops, calls, recursion or exceptions beyond `Trap`/`undefined` in the
lowering; native/binary decoding. Bounded differential execution remains
evidence and can only refute.

## 5. Reproducing

```
cmake -S host -B ../../build/dynamo-corrective -DCMAKE_BUILD_TYPE=Debug
cmake --build ../../build/dynamo-corrective -j4
ctest --test-dir ../../build/dynamo-corrective --output-on-failure

# public driver
../../build/dynamo-corrective/dynamo check examples/11-forge-facets
../../build/dynamo-corrective/dynamo execute examples/11-forge-facets \
    --aux examples/10-forge-ir --aux examples/12-forge-lowering \
    --primary forge --seed-op add --bind a=x --bind b=0
```

Mahak benchmarking is opt-in and was not run in this round.
