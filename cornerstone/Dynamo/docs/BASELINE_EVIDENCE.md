# Baseline evidence — revision 4928da1e

Status: **measured**, not copied. Every number in this document comes from a
configure, build or `ctest` run performed in the W01 worktree
(`/mnt/nvme/wt-dynamo/w01`, branch `completion/w01`) on 2026-12-05. Where a
check could not be run it is marked **skipped** with the reason.

Purpose: this is the reproducible correctness baseline that every other
completion branch is measured against. It answers COMPLETION.md P0 item 1
("Run a clean standalone CMake build and the complete CTest suite on the current
revision. Record compiler, dependency versions, commands, passes, failures and
skips") and it re-runs the specific post-annotation-migration checks named in
that item.

The machine-readable form of this run is produced by
[`tools/evidence/baseline.sh`](../tools/evidence/baseline.sh).

## 1. Revision and tree identity

| Field | Value |
| --- | --- |
| Revision | `4928da1ecca1a380e35afebb341e1c63a3ca69e4` |
| Branch of the measured worktree | `completion/w01` (tracking `master` @ `4928da1e`) |
| Worktree root | `/mnt/nvme/wt-dynamo/w01` |
| Source directory | `<worktree>/cornerstone/Dynamo/host` |
| Sparse checkout | yes — paths listed in §8 |

## 2. Environment (obtained by running version commands)

Each value below was read from the tool in this session, not transcribed.

| Field | Value | Command |
| --- | --- | --- |
| OS | Linux `centprog` 6.18.52-1-lts, `x86_64` | `uname -a` |
| libc | GNU libc 2.44 | `ldd --version \| head -1` |
| CPU | 11th Gen Intel Core i7-11700K @ 3.60 GHz | `grep -m1 "model name" /proc/cpuinfo` |
| Logical cores | 16 | `nproc` |
| C compiler | `cc (GCC) 16.2.1 20260810` | `cc --version` |
| C++ compiler | `c++ (GCC) 16.2.1 20260810` | `c++ --version` |
| CMake | `4.4.3` | `cmake --version` |
| pkg-config | `3.0.7` | `pkg-config --version` |
| jsoncpp | `1.9.8` (pkg-config module) | `pkg-config --modversion jsoncpp` |
| Python | `Python 3.14.7` at `/usr/bin/python3.14` | `python3 --version` |
| z3 | `Z3 version 5.0.0 - 64 bit`, **present on PATH** | `z3 --version` |
| Mahak | not on PATH; a prebuilt 0.1.0 binary exists at `/mnt/nvme/libstone/build/libstone-root/moonstone/mahak/mahak` | `command -v mahak` |
| `CMAKE_BUILD_TYPE` | empty (no explicit optimisation flags) | `CMakeCache.txt` |
| `CMAKE_C_COMPILER` / `CMAKE_CXX_COMPILER` | `/usr/bin/cc` / `/usr/bin/c++` | `CMakeCache.txt` |

The empty `CMAKE_BUILD_TYPE` matters when reading timings: this is an
unoptimised default build, and the absolute suite wall time is not a
performance claim.

Compiler/dependency discovery during configure, verbatim:

```
-- The C compiler identification is GNU 16.2.1
-- The CXX compiler identification is GNU 16.2.1
-- Found PkgConfig: /usr/bin/pkg-config (found version "3.0.7")
-- Checking for module 'jsoncpp'
--   Found jsoncpp, version 1.9.8
-- Found Python3: /usr/bin/python3.14 (found version "3.14.7") found components: Interpreter
-- Configuring done (0.5s)
-- Generating done (0.1s)
```

## 3. Exact commands

Run from the worktree's Dynamo directory. `B=/mnt/warble/tempdir/opencode/build-w01`
is a scratch build directory outside the worktree.

```sh
cd /mnt/nvme/wt-dynamo/w01/cornerstone/Dynamo
rm -rf /mnt/warble/tempdir/opencode/build-w01
cmake -S host -B /mnt/warble/tempdir/opencode/build-w01 -DBUILD_TESTING=ON
cmake --build /mnt/warble/tempdir/opencode/build-w01 --parallel 6
ctest --test-dir /mnt/warble/tempdir/opencode/build-w01 --output-on-failure
```

No source file was modified before this run; `git status --short` was empty at
the measured revision.

## 4. Result

The full configure + build + test sequence ran three times to rule out a flake.
All three runs reported the same pass set.

| Run | What it was | Result line | Wall time |
| --- | --- | --- | --- |
| A | first configure+build+test | `100% tests passed out of 75` | `Total Test time (real) =  64.18 sec` |
| B | run captured for the per-test timing table in §5 | `100% tests passed out of 75` | `Total Test time (real) =  77.54 sec` |
| C | verbose run used to collect all test output for §6 | `100% tests passed out of 75` | `Total Test time (real) =  63.17 sec` |

Build wall time (run A, `--parallel 6`):

```
real	0m45.482s
user	3m0.498s
sys	0m12.409s
```

Registered test count, from `ctest -N`:

```
Total Tests: 75
```

**Confirmed: 75 registered tests, 75 passed, 0 failed, 0 skipped.** This agrees
with the `75 CTest targets, 75 pass, 0 fail` claim in `docs/STATUS.md` line 19
and `README.md` line 59. It does **not** agree with
`docs/IMPLEMENTATION_MATRIX.md` §"Current suite" line 175, which still says
`71 CTest targets: 71 pass, 0 fail`; that claim is stale by four targets at this
revision. `IMPLEMENTATION_MATRIX.md` is owned by W06 (claim reconciliation), so
it is reported here and in the W01 handoff rather than edited.

## 5. Per-test results

Timings are wall-clock seconds reported by CTest, from run B. Status is the
CTest verdict. `Passed` means the test binary or script exited 0 and, where it
prints a summary, that summary reported zero failures.

| # | Test | Status | Time (s) |
| --- | --- | --- | --- |
| 1 | `dynamo.embed` | Passed | 0.00 |
| 2 | `dynamo.e2e` | Passed | 0.05 |
| 3 | `dynamo.documentation` | Passed | 0.00 |
| 4 | `dynamo.ccamr-ingest` | Passed | 0.00 |
| 5 | `dynamo.model` | Passed | 0.01 |
| 6 | `dynamo.graph-model` | Passed | 0.00 |
| 7 | `dynamo.stack-vm` | Passed | 0.05 |
| 8 | `dynamo.stack-memory-calls` | Passed | 0.01 |
| 9 | `dynamo.stack-memory-calls-cli` | Passed | 3.68 |
| 10 | `dynamo.stack-bytecode` | Passed | 0.01 |
| 11 | `dynamo.stack-bytecode-cli` | Passed | 4.31 |
| 12 | `dynamo.register-vm` | Passed | 0.02 |
| 13 | `dynamo.register-memory-calls` | Passed | 0.02 |
| 14 | `dynamo.register-memory-calls-cli` | Passed | 3.46 |
| 15 | `dynamo.invariants` | Passed | 0.00 |
| 16 | `dynamo.invariants-cli` | Passed | 6.01 |
| 17 | `dynamo.lua-invariants` | Passed | 0.03 |
| 18 | `dynamo.lua-invariants-cli` | Passed | 4.78 |
| 19 | `dynamo.register-vm-lift` | Passed | 0.09 |
| 20 | `dynamo.register-bytecode` | Passed | 0.03 |
| 21 | `dynamo.register-bytecode-cli` | Passed | 8.74 |
| 22 | `dynamo.ssa` | Passed | 0.00 |
| 23 | `dynamo.ssa-compare` | Passed | 0.71 |
| 24 | `dynamo.ssa-rewrite` | Passed | 0.46 |
| 25 | `dynamo.ssa-loop-rewrite` | Passed | 0.36 |
| 26 | `dynamo.ssa-evaluate` | Passed | 0.02 |
| 27 | `dynamo.analysis` | Passed | 0.01 |
| 28 | `dynamo.proof` | Passed | 0.00 |
| 29 | `dynamo.synthesis` | Passed | 0.02 |
| 30 | `dynamo.integration` | Passed | 2.26 |
| 31 | `dynamo.builder` | Passed | 0.20 |
| 32 | `dynamo.program` | Passed | 0.27 |
| 33 | `dynamo.verify-cli` | Passed | 2.55 |
| 34 | `dynamo.workflow-cli` | Passed | 1.67 |
| 35 | `dynamo.bench-cli` | Passed | 1.01 |
| 36 | `dynamo.ssa-cli` | Passed | 1.20 |
| 37 | `dynamo.ssa-compare-cli` | Passed | 6.03 |
| 38 | `dynamo.vm-cli` | Passed | 12.86 |
| 39 | `dynamo.register-lift-cli` | Passed | 3.96 |
| 40 | `dynamo.agent.abstract_analysis_test` | Passed | 0.00 |
| 41 | `dynamo.agent.adversarial_test` | Passed | 3.53 |
| 42 | `dynamo.agent.bridge_test` | Passed | 0.01 |
| 43 | `dynamo.agent.ccamr_ext_test` | Passed | 0.00 |
| 44 | `dynamo.agent.ccamr_profile_test` | Passed | 0.01 |
| 45 | `dynamo.agent.certificate_replay_test` | Passed | 2.89 |
| 46 | `dynamo.agent.dialect_demo_test` | Passed | 0.00 |
| 47 | `dynamo.agent.effect_interp_test` | Passed | 0.00 |
| 48 | `dynamo.agent.exec_contract_test` | Passed | 0.01 |
| 49 | `dynamo.agent.forge_examples_test` | Passed | 0.03 |
| 50 | `dynamo.agent.integration_demo` | Passed | 0.01 |
| 51 | `dynamo.agent.ir_gen_test` | Passed | 0.02 |
| 52 | `dynamo.agent.lowering_ext_test` | Passed | 0.01 |
| 53 | `dynamo.agent.lowering_test` | Passed | 0.01 |
| 54 | `dynamo.agent.normalize_test` | Passed | 0.09 |
| 55 | `dynamo.agent.oracle_crosscheck_test` | Passed | 0.28 |
| 56 | `dynamo.agent.orchestration_test` | Passed | 0.07 |
| 57 | `dynamo.agent.payload_verification_test` | Passed | 0.00 |
| 58 | `dynamo.agent.pipeline_authorization_test` | Passed | 0.04 |
| 59 | `dynamo.agent.pipeline_test` | Passed | 0.00 |
| 60 | `dynamo.agent.program_lifting_test` | Passed | 0.00 |
| 61 | `dynamo.agent.program_lowering_test` | Passed | 0.04 |
| 62 | `dynamo.agent.proof_backend_test` | Passed | 0.13 |
| 63 | `dynamo.agent.proof_discharge_test` | Passed | 0.00 |
| 64 | `dynamo.agent.proof_engine_test` | Passed | 0.00 |
| 65 | `dynamo.agent.rewrite_engine_test` | Passed | 0.00 |
| 66 | `dynamo.agent.semantic_host_test` | Passed | 0.00 |
| 67 | `dynamo.agent.semantic_model_test` | Passed | 0.01 |
| 68 | `dynamo.agent.semantic_vectors_test` | Passed | 3.83 |
| 69 | `dynamo.agent.strict_example_test` | Passed | 0.00 |
| 70 | `dynamo.agent.synthesis_discharge_test` | Passed | 0.00 |
| 71 | `dynamo.agent.synthesis_engine_test` | Passed | 0.03 |
| 72 | `dynamo.agent.testing_test` | Passed | 0.07 |
| 73 | `dynamo.execute-cli` | Passed | 0.23 |
| 74 | `dynamo.semantic-cli` | Passed | 0.21 |
| 75 | `dynamo.forge-examples-cli` | Passed | 0.27 |

There is no `Skipped` row, because there was no skip. See §6.

## 6. Skips and environment-dependent checks

**CTest-level skips: none.** A verbose full-suite run
(`ctest -V --output-on-failure`) was searched case-insensitively for `SKIP`; the
only two matches are unrelated substrings — `undefined-skipped=143` (a counter of
undefined-input cases inside `dynamo.agent.adversarial_test`) and a sentence
about counterexample reuse in `dynamo.agent.synthesis_engine_test`. No test
reported `***Skipped` or `***Not Run`.

Because no test is skipped, `75 pass` here is a real 75-of-75, not a pass count
that hides a skip. A skip is not a pass, and none is being counted as one.

### z3 / SMT: present, and the solver sections were executed

`z3` **is** on `PATH` (`Z3 version 5.0.0 - 64 bit`). Three test binaries gate
work on solver availability. All three ran their real-solver paths, so these are
not skips in this environment:

| Test | Gate | Observed in this run |
| --- | --- | --- |
| `dynamo.agent.oracle_crosscheck_test` | `z3` or `cvc5` on PATH | `solver: z3 [Z3 version 5.0.0 - 64 bit]`, `SMT summary: discharged=10 refuted=0 unknown=0 controls_ok=1 errors=0 (solver=z3)` |
| `dynamo.agent.proof_backend_test` | `z3` or `cvc5` on PATH | `REAL BACKEND: z3 (Z3 version 5.0.0 - 64 bit)`; `z3 (x+0 == x)` → `unsat` / `proved`; `z3 (x+1 == x)` → `sat` / `counterexample` |
| `dynamo.agent.certificate_replay_test` | `command -v z3` | `PASS: 64-bit add-zero checked by explicitly trusted Z3`, `PASS: 64-bit two-variable commutativity checked by Z3` |

On a machine without `z3`, `certificate_replay_test.cpp` prints
`SKIP: Z3 not found; wide solver integration checks`,
`proof_backend_test.cpp` increments its skipped-section counter, and
`oracle_crosscheck_test.cpp` prints `[SKIPPED] neither z3 nor cvc5 is on PATH`.
Those branches were **not** taken here. SMT discharge is opt-in and explicitly
*trusted*: a discharged obligation is not a proof of the whole IR.

### Mahak measurement: opt-in, and skipped

Benchmark measurement is opt-in (`AGENTS.md` §7.7). It was **not** performed and
was **not** requested for this baseline. `mahak` is not on `PATH`; a prebuilt
`0.1.0` binary exists outside the worktree at
`/mnt/nvme/libstone/build/libstone-root/moonstone/mahak/mahak`, which this run
did not execute.

`dynamo.bench-cli` is **not** a measurement. It substitutes a fake Mahak stub
(`host/tests/bench_cli.py` line 14), checks the `bench --plan` and `bench`
argument handoff, and replays the suite's fixture commands. It passed here
(exit 0). See §9 for the with/without-suite result.

### `dynamo.ccamr-ingest` and other silent targets

Several targets report only through their exit status and print nothing on
success. That is not a skip; it is a silent pass. §7 names which are silent so
that a later reader does not mistake an empty log for a missing run.

## 7. Focused reruns after the annotation migration

COMPLETION.md P0 item 1 also asks to "Re-run CCAMR ingestion, generated
consumers, adapter integration and benchmark-profile checks after the annotation
migration." Each named target was run **individually**, from the build directory,
and its own output recorded. Counts are what the binary actually printed in this
run — not the historical `112`.

| Target | Command (from build dir) | Printed result | Verdict |
| --- | --- | --- | --- |
| `dynamo.ccamr-ingest` | `./dynamo-ccamr-ingest-test <examples>/01-linear-3ac/facets` | *no output*; exit 0 (silent pass; 31 `check()` sites in `ccamr_ingest_test.cpp`, source-inspected) | Passed |
| `dynamo.agent.ccamr_profile_test` | `./ccamr_profile_test` | `ALL PASS (66 checks) — A02 ccamr_profile` | Passed |
| `dynamo.agent.ccamr_ext_test` | `./ccamr_ext_test <examples>/09-wave-dialect` | `SUMMARY: ALL PASS (0 failed)` over 22 `PASS:` lines | Passed |
| `dynamo.integration` | `python3 host/tests/integration.py <build>/dynamo /usr/bin/cc <examples>/01-linear-3ac <build>` | *no output*; exit 0 (silent pass; 20 `assert` sites, source-inspected) | Passed |
| `dynamo.builder` | `python3 host/tests/builder_compile.py <build>/dynamo /usr/bin/cc <examples>/01-linear-3ac` | prints generated header path; exit 0 | Passed |
| `dynamo.program` | `python3 host/tests/program_compile.py <build>/dynamo /usr/bin/cc <examples>/01-linear-3ac` | prints generated header path; exit 0 | Passed |
| `dynamo.agent.pipeline_authorization_test` | `./pipeline_authorization_test` | `PIPELINE AUTHORIZATION: PASS=112 FAIL=0` | Passed |
| `dynamo.bench-cli` | `python3 host/tests/bench_cli.py <build>/dynamo` | *no output*; exit 0 (silent pass; 9 `assert` sites, source-inspected) | Passed |
| `dynamo.execute-cli` | `python3 host/tests/execute_cli.py <build>/dynamo <build>/dynamo-execute-project <examples>` | 11 `PASS:` lines then `ALL PASS` | Passed |
| `dynamo.semantic-cli` | `python3 host/tests/semantic_cli.py <build>/dynamo <build>/dynamo-semantic <examples>/09-wave-dialect` | 4 `PASS:` lines then `ALL PASS` | Passed |
| `dynamo.forge-examples-cli` | `python3 host/tests/forge_examples_cli.py <build>/dynamo <build>/dynamo-semantic <examples>` | 18 `PASS:` lines then `ALL PASS` | Passed |

### The historical `112` authorization assertions

The historical figure **still matches exactly**. `pipeline_authorization_test`
printed:

```
==== PIPELINE AUTHORIZATION: PASS=112 FAIL=0 ====
```

So the claim in COMPLETION.md — "The last focused run covered 112 authorization
assertions plus CLI and Sprout checks" — is still true for the authorization
count at revision `4928da1e`. It is not a stale number.

Selected neighbouring counts, for completeness (verbatim from the run):

```
ALL 22 CHECKS PASSED                     # dynamo.stack-vm
== summary: guards=167 holes=0 failures=0 ==   # dynamo.agent.adversarial_test
bridge_test: 119 checks passed           # dynamo.agent.bridge_test
ALL PASS (66 checks) — A02 ccamr_profile  # dynamo.agent.ccamr_profile_test
---- 63/63 checks passed ----            # dynamo.agent.certificate_replay_test
==== EXEC CONTRACT: PASS=136 FAIL=0 ====  # dynamo.agent.exec_contract_test
==== FORGE EXAMPLES: PASS=30 FAIL=0 ==== # dynamo.agent.forge_examples_test
==== INTEGRATION DEMO: PASS=40 FAIL=0 ==== # dynamo.agent.integration_demo
==== W09 ORCHESTRATION: PASS=65 FAIL=0 ==== # dynamo.agent.orchestration_test
==== A01 RESULT: PASS=67 FAIL=0 ====     # dynamo.agent.payload_verification_test
==== SEMANTIC VECTORS: PASS=99 FAIL=0 ==== # dynamo.agent.semantic_vectors_test
probe summary: total=9 diverged=0 agree=9  # dynamo.agent.proof_backend_test oracle probes
```

`integration_demo` at `PASS=40 FAIL=0` matches the `40/40 checks` claim in
`docs/STATUS.md` line 73.

## 8. Sparse-checkout requirements

The measured worktree is sparse. `git sparse-checkout list` in
`/mnt/nvme/wt-dynamo/w01`:

```
blackstone
cmake
cornerstone/Dynamo
firestone
headstone/CCAMR
headstone/SMTLIB2
moonstone/mahak
third_party/lua
third_party/valijson
wetstone
```

Where each requirement comes from, verified against `host/CMakeLists.txt` at this
revision:

| Path | Why it is needed |
| --- | --- |
| `cornerstone/Dynamo` | the project itself (`-S host`) |
| `cmake` | `blackstone/CMakeLists.txt:3` does `include(../cmake/LibstoneBuild.cmake)`, so the repository root `cmake/` is on the configure path; without it configure fails |
| `headstone/CCAMR` | `host/CMakeLists.txt:16` `add_subdirectory(../../../headstone/CCAMR …)`; provides `Headstone::CCAMR` |
| `blackstone` | `host/CMakeLists.txt:27` `add_subdirectory(../../../blackstone …)`; include dir at line 71 |
| `wetstone` | include dir at `host/CMakeLists.txt:68` |
| `firestone` | include dir at `host/CMakeLists.txt:69` |
| `headstone/SMTLIB2` | include dir at `host/CMakeLists.txt:70` |
| `third_party/lua` | include dir at `host/CMakeLists.txt:72`; Lua runtime for CCAMR/Blackstone |
| `third_party/valijson` | `host/CMakeLists.txt:99` builds `dynamo-validate` against `valijson/include` |
| `moonstone/mahak` | needed **only** by `dynamo.bench-cli`, which reads `moonstone/mahak/suites/dynamo-ir.json` relative to the resolved driver path (`host/tests/bench_cli.py:80`). Omitting it fails that one test — see §9. |

A checkout that omits any of the first nine paths does not configure. A checkout
that omits only `moonstone/mahak` configures and passes 74 of 75.

## 9. `dynamo.bench-cli` with and without the Mahak suite (O-10)

O-10 in `docs/IMPLEMENTATION_MATRIX.md` records that `dynamo.bench-cli` cannot
pass in a sparse checkout because `moonstone/mahak/suites/dynamo-ir.json` is
absent. Both sides of that were exercised here.

**With the suite (this worktree):** passed, exit 0, silent. The suite is present
at `/mnt/nvme/wt-dynamo/w01/moonstone/mahak/suites/dynamo-ir.json` and lists four
benchmarks: `linear-3ac-constprop`, `graphical-ssa-equivalence`,
`stack-vm-execution`, `smt-superopt-candidate`.

**Without the suite (scratch copy, executed):** `host/tests/bench_cli.py` finds
the suite with no environment variable and no working-directory search. It
derives the path from the *resolved* driver binary:

```python
driver = Path(sys.argv[1]).absolute()                              # line 79
suite = driver.resolve().parents[3] / "moonstone/mahak/suites/dynamo-ir.json"  # line 80
```

In a normal build `build/dynamo` is a symlink into the source tree, so
`resolve()` lands at `<worktree>/cornerstone/Dynamo/driver/dynamo`, `parents[3]`
is the worktree root, and the suite resolves under it. A scratch tree was built
with that layout minus `moonstone/`:

```sh
O10=/mnt/warble/tempdir/opencode/w01-o10
mkdir -p "$O10/cornerstone/Dynamo/driver"
cp <worktree>/cornerstone/Dynamo/driver/dynamo "$O10/cornerstone/Dynamo/driver/dynamo"
python3 <worktree>/cornerstone/Dynamo/host/tests/bench_cli.py \
  "$O10/cornerstone/Dynamo/driver/dynamo"
```

Result: exit 1, and `check_handoff` (which only passes the absent path as a
string to the fake Mahak) passed first, then the case replay failed:

```
FileNotFoundError: [Errno 2] No such file or directory:
  '/mnt/warble/tempdir/opencode/w01-o10/moonstone/mahak/suites/dynamo-ir.json'
  File "<worktree>/cornerstone/Dynamo/host/tests/bench_cli.py", line 84, in <module>
    check_cases(driver, suite, scratch)
  File "<worktree>/cornerstone/Dynamo/host/tests/bench_cli.py", line 46, in check_cases
    manifest = json.loads(suite.read_text(encoding="utf-8"))
```

So the failure is a missing-file error raised while replaying suite cases, not a
graceful "prerequisite missing" diagnostic. That is the mechanism, executed, not
inferred. It is an environment failure: nothing about the Dynamo code is being
tested by a missing fixture tree, and the test is not weakened here.

## 10. Repro

A fresh checkout of `4928da1ecca1a380e35afebb341e1c63a3ca69e4` reproduces §3–§5:

```sh
# 1. Materialise the paths the standalone build needs (sparse-checkout form).
git sparse-checkout init --cone
git sparse-checkout set \
  cmake blackstone firestone wetstone \
  headstone/CCAMR headstone/SMTLIB2 \
  third_party/lua third_party/valijson \
  cornerstone/Dynamo moonstone/mahak

# 2. Configure, build, test.
cd cornerstone/Dynamo
cmake -S host -B /path/to/build-dynamo -DBUILD_TESTING=ON
cmake --build /path/to/build-dynamo --parallel 6
ctest --test-dir /path/to/build-dynamo --output-on-failure
```

Or, in one step, using the helper:

```sh
cornerstone/Dynamo/tools/evidence/baseline.sh /path/to/build-dynamo
```

`tools/evidence/baseline.sh` prints a `key=value` summary (revision, compiler
versions, total/pass/fail/skip) and exits non-zero on any failure. Its recorded
success and refusal cases are in
[`tools/evidence/README.md`](../tools/evidence/README.md): a real run reports
`tests.passed=75 result=PASS` and exits 0, a configure failure exits 1 with
`configure_rc=1`, and a fixture with one failing plus one skipped test exits 1
with `tests.passed=1 tests.failed=1 tests.skipped=1 result=FAIL` — the skip is
counted as a skip, not a pass.

Requirements to expect: CMake ≥ 3.20, a C and C++20 compiler, `pkg-config` with
`jsoncpp`, and Python 3 for the CLI tests. `z3` is optional — its absence makes
three tests print a skip for their solver sections while still exiting 0. A real
`mahak` is never required by the test suite.

## 11. Boundaries of this evidence

- This is evidence about **one revision on one machine**, not a proof of
  correctness. The suite is a test suite; passing it shows the pinned behaviours
  hold, not that the toolkit is correct for all inputs (O-12).
- Timings are for an unoptimised default build on a shared 16-core machine with
  seven other worktrees running; they are not performance measurements.
- No Mahak measurement was taken. Nothing here upgrades a benchmark claim.
- The `112` figure is an assertion count printed by one test, not a coverage
  proof of the authorization design.
- Skip detection relies on the presence of `z3` and the absence of any CTest
  `***Skipped` marker; both were checked explicitly.
