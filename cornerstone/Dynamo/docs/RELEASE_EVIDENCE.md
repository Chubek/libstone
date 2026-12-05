# Release evidence table

Status: **living document**. One row per measured revision. A row is filled only
from a run that was actually performed on the platform named in the row; a
configuration that was not run stays in §3 as *deferred*, never as a pass.

This answers COMPLETION.md P6 item 5: "Maintain a release evidence table by
revision, platform, command, result and proof scope. Record known limits, skipped
configurations and deferred target profiles."

## 0. How to read "proof scope"

The toolkit keeps four Archon verdicts (`AGENTS.md` §2): **proved**,
**disproved**, **unknown**, **trusted assumption**. Those apply to individual
obligations. For a *whole release row* this table instead classifies the scope of
the evidence:

| Scope label | Means |
| --- | --- |
| **proved** | A discharged proof obligation, machine-checked, with no trusted step left open. Rare; only single obligations qualify. |
| **trusted** | Discharged through an explicitly trusted solver (`z3`) or a documented assumption. Valid, but not independently re-checked. |
| **bounded** | Exhaustive only inside a declared finite domain (bit width, input bits, instruction count). Outside it: `unknown`. |
| **sampled** | A finite sample of a larger space; no completeness claim. |
| **structural** | A structural or syntactic check (verifier, CFG/certificate shape) that is not a semantic equivalence proof. |
| **refused** | The implementation was demonstrated to reject the input, with a reason. Evidence that the boundary holds. |
| **skipped / deferred** | Not run in this configuration. Not a pass. |

A green test suite is **bounded + structural + sampled** evidence for the
behaviours it pins. It is not a proof of the toolkit, and no row below claims one.

## 1. Evidence by revision

### `4928da1e` — the completion baseline

| Field | Value |
| --- | --- |
| Revision | `4928da1ecca1a380e35afebb341e1c63a3ca69e4` |
| Parent baseline named in COMPLETION.md | `bc077f6bd` |
| Date measured | 2026-12-05 (UTC) |
| Platform | Linux `x86-64`, kernel `6.18.52-1-lts`, glibc 2.44, 11th Gen Intel Core i7-11700K, 16 logical cores |
| Toolchain | GCC 16.2.1 20260810 (`/usr/bin/cc`, `/usr/bin/c++`), CMake 4.4.3, pkg-config 3.0.7, jsoncpp 1.9.8, Python 3.14.7 |
| Build type | unoptimised default (`CMAKE_BUILD_TYPE` empty) |
| Optional solver | z3 5.0.0 present on `PATH` |
| Command — configure | `cmake -S host -B <build> -DBUILD_TESTING=ON` |
| Command — build | `cmake --build <build> --parallel 6` |
| Command — test | `ctest --test-dir <build> --output-on-failure` |
| Result | `100% tests passed out of 75`; `Total Test time (real) = 77.54 sec` (repeat runs: 64.18 s, 63.17 s); build 45.5 s |
| Test count | 75 registered, 75 passed, 0 failed, **0 skipped** |
| z3-gated sections | executed, not skipped: `oracle_crosscheck` discharged 10 / refuted 0 / unknown 0; `proof_backend` ran real `z3` (`unsat`⇒proved, `sat`⇒counterexample); `certificate_replay` ran its two wide Z3 checks |
| Authorization assertions | `pipeline_authorization_test` printed `PASS=112 FAIL=0` — the historical 112 still matches |
| Proof scope | **bounded** (finite test domains) + **structural** (verifiers, certificates) + **trusted** (z3 discharges, opt-in) + **sampled** (randomised/parameter sweeps carry fixed seeds) |
| Not covered by this row | Mahak measurement (**skipped**: opt-in, not requested); native/object decoding (**deferred**, O-11); any 64-bit rule soundness beyond the bounded domain (**unknown**, O-6) |

Full detail, including the per-test table and the exact environment commands, is
in [`BASELINE_EVIDENCE.md`](BASELINE_EVIDENCE.md).

### Additional revision-specific results

Each result applies to the revision and configuration named in its row.

| Revision | Platform | Command | Result | Proof scope |
| --- | --- | --- | --- | --- |
| `618d0d3d8` | Linux x86-64, GCC 16.2.1, Clang 22.1.8, z3 5.0.0 | Standalone CMake builds and `ctest --output-on-failure --parallel 2 --no-tests=error` | GCC: 89/89 in 43.52 s; Clang: 89/89 in 40.82 s | Includes linked ELF execution and mutation refusals, generated C11 consumers, strict driver and bundle replay, bounded SSA synthesis, and publication retry checks |
| `77928e90f` | Linux x86-64, Clang 22.1.8, z3 5.0.0 | `CC=clang CXX=clang++ cmake -S host -B <build> -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS_DEBUG=-g1 -DCMAKE_CXX_FLAGS_DEBUG=-g1 -DBUILD_TESTING=ON`, then build and `ctest --output-on-failure --parallel 2` | 83/83 passed in 55.83 s | Standalone compatibility and correctness regression evidence |
| `fb4dfb074` | Linux x86-64, GCC 16.2.1, z3 5.0.0 | Standalone configure/build, `ctest --output-on-failure --parallel 2`, and [strict replay fuzz run](23-randomized-testing.md#31-targets) | 83/83 passed in 56.71 s; valid report replayed; 132/132 report mutations refused in both normal and ASan/UBSan builds | Regression checks and sampled mutation evidence |
| `38c27fcf4` (Mahak session) | Linux x86-64, i7-11700K | `driver bench --benchmark stack-vm-execution …` | one case completed, `value == 42` oracle passed, five `wall` observations | **sampled** — one session, one case, no repetition controls; see [`20-benchmark-evidence.md`](20-benchmark-evidence.md) |
| `b0f586630` (completion round 1) | Linux x86-64, GCC 16.2.1, z3 5.0.0 | `cmake -S host -B build -DBUILD_TESTING=ON && cmake --build build --parallel 8 && ctest --test-dir build --output-on-failure` | `100% tests passed out of 83`, 75.83 s, 0 fail, 0 skip | **evidence, not proof** — 7 new targets add refusal cases and differentials; bounded replay and sampled fuzzing remain bounded and sampled |
| `bc077f6bd` (parent baseline) | — | — | counts in older documents; **not reproduced by W01** | **unverified at this row** |

## 2. Known limits (open register)

Drawn from `docs/IMPLEMENTATION_MATRIX.md` O-1…O-12. "Class" is the evidence
class that applies if the limit is stated honestly.

| Id | Severity | Limit | Class if claimed | Visible at `4928da1e` |
| --- | --- | --- | --- | --- |
| O-1 | closed | Mixed-width narrowing `Add_32(x_8,0_32)` is `Zext` or declined, never a silent truncation | — | fixed (A00/W07) |
| O-2 | closed | `semantic_hash` no longer sorts effectful commutative operands | — | fixed (W07) |
| O-3 | closed | `normalize.hpp` shipped with `normalize_test.cpp` | — | fixed (A00) |
| O-4 | closed | `facet_executor.hpp` merged; public `dynamo execute` wired | — | fixed (A00) |
| O-5 | closed | `adversarial_test.cpp` merged and its D1–D3 fixed | — | fixed (A00) |
| O-6 | medium | Replay domain bounded: metavariable product ≤ 2^16; strict pipelines cap at 20 domain bits / 4 vars. 64-bit rule soundness is `machine_checked == false` or refused (`domain_too_large`) | bounded / unknown outside domain | yes |
| O-7 | **closed** | `dynamo execute --schedule` runs a user-authored `dynamo.pipeline-strict/v1` document and `--replay` re-derives it in a fresh process; example 14 ships one, example 13 already did; legacy pipelines keep the legacy path | — | fixed (W07) |
| O-8 | low | Widths 9–63 are boundary-tested, not exhaustive; 8/16/32/64 use boundary sets and fixed-seed sweeps | sampled | yes |
| O-9 | low | Two oracle divergences on hand-built ill-formed nodes (`Shl 8` by a 16-bit amount: 1 vs 0; `AShr 16` of an 8-bit `0x80`: 0x40 vs 0xc0); `e_bin` never builds them | unknown on that padding | yes |
| O-10 | low | `dynamo.bench-cli` fails in a sparse checkout without `moonstone/mahak/suites/dynamo-ir.json` | refused / environment | yes — both sides reproduced (see [`BASELINE_EVIDENCE.md`](BASELINE_EVIDENCE.md) §9) |
| O-11 | — | No native, machine-code or object decoding; DRVM v1 / DSVM v1 are toy wire formats | deferred by design | yes |
| O-12 | — | Bounded evidence is not proof: 8 sampled inputs/hop, 35 254 oracle cases, ~2.29 M reference cross-checks, finite z3 identities | sampled / bounded | yes |

## 3. Skipped configurations and deferred target profiles

None of the following is a pass. Each is a configuration this evidence does not
cover.

| Configuration | State | Why / what would close it |
| --- | --- | --- |
| Mahak measurement (all four suite cases) | **skipped** | Benchmarking is opt-in (`AGENTS.md` §7.7); not requested for this baseline. `mahak` is not on `PATH`. The test suite uses a stub, never a real Mahak. |
| `dynamo.bench-cli` without `moonstone/mahak` | **refused, reproduced** | Missing `dynamo-ir.json` raises `FileNotFoundError` during suite-case replay; exit 1. Executed in a scratch tree, not inferred. |
| z3/cvc5 absent | **not exercised** | Would make three tests print a solver *skip* and still exit 0. This run had z3 5.0.0, so the skip branches were not taken. |
| Sanitiser builds (ASan/UBSan/TSan) | **deferred** | Not configured; no sanitiser run was performed. P6 item 3 (CI with sanitisers) is not closed by this row. |
| Clang / MSVC / non-GCC toolchains | **deferred** | Only GCC 16.2.1 was measured. Supported-compiler breadth is P6 item 3. |
| 32-bit / big-endian / non-x86 hosts | **deferred** | Not attempted. |
| Repository (aggregate libstone) build | **deferred** | Only the standalone `-S host` build was measured. |
| Installed-headers / exported-CMake-target consumption outside the source tree | **deferred** | P6 item 3; not exercised. |
| Offline execution in a network-namespaced sandbox | **deferred** | The build performs no network access (no `FetchContent`/`ExternalProject` in the build graph), but no sandbox-isolated offline run was made. |
| Native/object ingestion, object emission, native backend | **deferred by design** | O-11 / COMPLETION P4. |
| Strict-schedule driver path with a shipped strict example | **now provided** (was deferred) | O-7 closed at `b0f586630`: `examples/14-strict-schedule` is a user-authored `dynamo.pipeline-strict/v1` document run through `dynamo execute --schedule`, with `--replay` in a fresh process. Analysis/synthesis/lowering stage adapters remain deferred. |
| 64-bit / multi-variable rule soundness | **unknown** | Refused or `machine_checked == false` outside the bounded domain (O-6). |
| GPU / VLIW / tensor / float / vector control planes | **deferred** | Outside the implemented control planes in `docs/STATUS.md`. |

## 4. Unresolved STATUS open decisions

From `docs/STATUS.md` §"Open decisions". These bound what a release can claim.

| # | Decision | State | Effect on this table |
| --- | --- | --- | --- |
| 1 | TOML schema version | resolved (`dynamo.ir/v1`) | pinned |
| 2 | Facet ABI / backend callbacks | **open** | callbacks remain illustrative; no executable-facet claim |
| 3 | Contract schema URI policy | **open** | schemas addressed by repository-relative path today |
| 4 | Normalised control-plane model | **partly open** | richer graph semantics and executable tree semantics deferred |
| 5 | Driver CLI verbs | resolved (`init/check/build/facet/verify/bench/doc`) | pinned |
| 6 | Adapter trust levels | **open** | no `external`→`checked` promotion is claimed |
| 7 | Measurement integration / cost-contract versioning | **open** | Mahak timings are recorded, workload metrics and cost contracts are not |

## 5. Adding a row

1. Run `tools/evidence/baseline.sh <build>` (or the four commands in §1) on the
   revision and platform you are recording.
2. Paste its real result line; do not paraphrase.
3. Classify the proof scope with the labels in §0, and say which behaviours the
   run does *not* cover.
4. Move anything you did not run into §3, with the reason. A skip is not a pass.
5. Never reuse a count from another revision's row.
