# Cephyr implementation report

Session: `ses_ddbcf28efffeiT35XuxwZx4BJr`
Repository: `/mnt/nvme/libstone`, revision `de4e2401edde52450892424525fa23e0c65b2d9a`
Target of work: `cornerstone/Cephyr` (the Cephyr C11 compiler driver)

This report records what was actually changed, how it was verified, and what
remains unimplemented. Every command below was run in this session; exit
statuses are the observed ones. Nothing in this document is a plan or a
promise.

---

## 1. Method

Fifteen worker agents with disjoint source ownership were run against a shared
coordination tree at `/dev/shm/cephyr-work`. The tree holds `MANIFEST.json`
(session id, revision, baseline, objectives, integration milestones M1–M8,
agreed interfaces, and one record per worker with `name`, `directory`,
`mission`, `goals`, `approach`, `owned_paths`, `dependencies`, `mailbox`,
`acceptance_tests`, `status`), one directory per worker containing
`Mission.md`, `Progress.md` and `Mailbox.md`, and a `flock`-guarded message
protocol (`mailbox.py`). Only the principal agent ever edited
`MANIFEST.json`, `CMakeLists.txt`, `src/main.cpp` and `src/config.cpp`.

The host restarted once during the session, which cleared `/dev/shm` (tmpfs).
The coordination tree was rebuilt from the principal's records; repository work
was unaffected. This is recorded because it is visible in the artefact history.

Every worker was required to exercise the real driver
(`build/cephyr-profiles-make/cephyr` or its own build tree) rather than an
isolated demonstration, and to report unsupported cases as unsupported.

## 2. Baseline (measured before any change)

| step | command | result |
| --- | --- | --- |
| configure | `cmake -S cornerstone/Cephyr -B build/cephyr-profiles-make -DCMAKE_BUILD_TYPE=Release -DLIBSTONE_BUILD_TESTS=ON` | success |
| build | `cmake --build build/cephyr-profiles-make -j16` | success |
| test | `ctest --test-dir build/cephyr-profiles-make --output-on-failure -j16` | **57 / 64 pass, 7 fail** |

Baseline failures, attributed independently by the QA worker:

| test | class | cause |
| --- | --- | --- |
| `cephyr.c-api` | environment | cross-target `-shared` case needs `aarch64-linux-gnu-ld` (not installed) |
| `cephyr.driver` | environment | cross DSO cases need aarch64/riscv64 `ld` (not installed) |
| `cephyr.c11-rv64-soft-fp` | environment | needs `riscv64-linux-gnu-gcc` |
| `cephyr.c11-rv64-long-double` | environment | needs `riscv64-linux-gnu-gcc` |
| `cephyr.c11-aarch64-long-double` | environment | needs `aarch64-linux-gnu-gcc` |
| `cephyr.libc` | environment | `stdlib/build.sh` needs `aarch64-linux-gnu-gcc` |
| `cephyr.installed-api` | **product defect** | `cmake --install` cannot find `CMakeFiles/CMakeRelink.dir/sandstone-as` |

## 3. Result (measured after integration)

`build/cephyr-session` (same configure, plus the restored generator; see §5.1):

```
ctest --test-dir build/cephyr-session --output-on-failure -j6
92% tests passed, 6 tests failed out of 76
```

| item | baseline | final (Cephyr-only) | final (aggregate root build) |
| --- | --- | --- | --- |
| tests defined | 64 | 76 | 77 |
| passing | 57 | 70 | 71 |
| failing | 7 | 6 | 6 |
| failing for product reasons | 1 | **0** | **0** |
| failing for environment reasons | 6 | 6 | 6 (unchanged: no cross toolchains) |

The aggregate configuration is the Libstone root build with
`-DLIBSTONE_BUILD_CEPHYR=ON -DCEPHYR_ENABLE_MOONSTONE=ON
-DLIBSTONE_BUILD_LIMESTONE=OFF`; it compiles and its Cephyr subset passes with
only the six environment failures. That configuration is what exercises the
Moonstone-dependent analysis path, including the new
`cephyr.moonstone.null-deref` check.

The single product defect in the baseline (`cephyr.installed-api`) now passes.
Twelve new regression suites were added and all pass in the default
configuration. No pre-existing passing test regressed.

## 4. Implemented functionality

### 4.1 Optimization levels (principal)

`-O1`, `-O2`, `-O3`, `-Os`, `-Oz` and `-Overify` were previously rejected as
`unrecognized option`; only `-O0` was accepted and inert. `src/main.cpp` now
parses all documented levels and maps them onto the pass bundles that actually
exist:

| level | MIR | Blackstone | SandSLAB | FactIR |
| --- | --- | --- | --- | --- |
| `-O0` | off | off | off | default |
| `-O1` | on | on | off | default |
| `-O2`, `-O3` | on | on | on | default |
| `-Os`, `-Oz` | on | on | off | default |
| `-Overify` | on | on | off | forced on |

Explicit `--mir-opt`, `--[no-]blackstone`, `--[no-]sandslab`, `--[no-]factir`
still override the level. `-Olearn`, `-Osuper` and `-Ocustom` are now rejected
with a specific `cephyr.option` diagnostic instead of being silently
downgraded, because the machinery they imply does not exist. `-Overify` enables
the Moonstone analysis only in builds that contain it (compile-time guard), so
it stays valid in the default configuration.

Verified by `cephyr.optimization-levels` (8 assertions, exit 0), including that
`x & -1` and `x << 0` keep their MIR nodes at `-O0` and are folded at every
higher level, and independently by two workers.

### 4.2 Install / packaging (WorkerGrace)

`cmake --install` failed because `install(TARGETS cephyr_sandas cephyr_qobjld
RUNTIME ...)` requires a relink artefact (`CMakeFiles/CMakeRelink.dir/...`)
that `cmake --install` never produces when CMake does not know the executable
format. Fixed by installing the built files directly
(`install(PROGRAMS "$<TARGET_FILE:...>")`), preserving destination and mode.
`cephyr.installed-api` passes; a new `cephyr.install-packaging` suite verifies
the installed tree.

A related hardening was added in `CMakeLists.txt`: a warning when
`CMAKE_EXECUTABLE_FORMAT` is `Unknown` (stale cache), which is the confusing
precondition of this failure.

### 4.3 Repository build repair (principal)

`scripts/aurocks.pl` was a dangling symlink to
`cornerstone/Aurocks/scripts/aurocks.pl`, which had been deleted in commit
`8daf9748e` ("Removed: Old aurocks"). This broke every fresh configure of
yellowstone's linker frontend and Moonstone's ExoML parser. The generator was
restored from git history (`8daf9748e^`); the restored file is byte-identical
to the working copy previously used to work around the breakage.

### 4.4 MIR verification contracts (WorkerGeorge)

`src/mir_verify.{c,h}` gained an additive contract checker
(`cephyr_mir_check_contracts`, `cephyr::mir::verify_contracts`, stable
`mir.contract.*` codes) enforcing: exactly one known terminator per block,
terminator input arity (`br`=0, `cbr`=1, `ret`≤1, `trap`=0), block-parameter
structure, and successor argument arity. It runs before the SSA verifier in
`archon_backend_compile_ex`, so the driver and rewrite paths enforce it.
Contracts that are inexpressible in the wire model are listed as such rather
than pretended.

### 4.5 FactIR typed relations (WorkerBob)

`FactIR.hpp` gained six additive typed relations (`loop_header`,
`induction_variable`, `call_target`, `function_effect`, `escaping_value`,
`branch_probability`) with:
- a `ProofStatus` tag (`proven` / `conservative` / `statistical`) where only
  `proven` authorises a rewrite;
- deterministic, content-derived (status-first) export ordering and
  content-hash stable identifiers;
- immutable snapshots with a documented iterator-stability contract.

Two relations are documented as currently unproduced or partial
(`branch_probability` has no profile input; `induction_variable` only matches
block-parameter phis). Existing declarations were not modified.

### 4.6 Sound static analysis check (WorkerAlice)

`src/moonstone_analysis.cpp` gained `cephyr.moonstone.null-deref`: a definite
null-pointer dereference warning for memory accesses whose address operand is
an SSA value defined as `int_to_ptr` of a literal zero (possibly through
`copy`/`sext`/`zext`/`trunc`). It is single-assignment based, so it is sound on
the modelled subset; it never reports a "maybe" and it does not follow null
through frame slots, pointer arithmetic or block parameters. Budget:
65536 instruction visits and 16 fixpoint rounds per function, with budget
exhaustion reported as a note, never as a finding.

### 4.7 QML pass and pass orchestration (WorkerCharlie)

A new data-driven QML pass `qml/NativeGuardedReduce.qpass` plus the `guarded`
orchestration profile (`canonicalize → strength_reduce → guarded_reduce →
guarded_check`) with a module fuel budget and per-phase caps. `guarded_check`
restates the analysis requirement as `reject` rules, so running it without
its producer fails with `cephyr.qml.reject` on exactly the sites the analysis
proved. Verified through the real binary, including fuel exhaustion as a hard
error.

### 4.8 MIR rewrite pass reachability (WorkerDiana)

No new `.mirpass` rule was added: every candidate already existed, and the
generator's identity allowlist is closed and fully consumed. Instead the
worker measured which existing rules actually fire on C input and found that
the whole `SameOperands` family (`sub-self`, `and-self`, …) is **dead on C
input** because the frontend emits a distinct `load` per textual use and no
CSE runs before the rewrite pass. That is recorded here as a pipeline gap, not
a catalog bug. `tests/test_mir_passes_new.py` locks in which rules fire and
which do not, and `docs/MIRModel.md` gained the previously missing rewrite
pass catalogue.

### 4.9 C11 conformance suite (WorkerFred)

`tests/c11_conformance/` with 63 clause-indexed cases (positive and negative)
across declaration specifiers, integer conversions, qualifiers, storage and
linkage, sequencing, pointer compatibility, composite types and
initialization, plus a runner with `--cephyr`, `--filter`, `--list`.
Result: 62 pass, 1 explicitly `UNSUPPORTED`, 0 fail. The unsupported case is
`_Thread_local` (rejected with `cephyr.parse`), reported as unsupported rather
than counted as a pass.

### 4.10 ABI conformance (WorkerFrank)

`tests/test_cephyr_abi_aggregates.py` (29 tests) executes real ABI paths on
AMD64 against a GCC-compiled oracle translation unit: scalar and double
arguments across the register/stack boundary, variadic send and receive of
doubles, aggregate by pointer, mixed float/int aggregates, bit-field
aggregates, and a 48-byte aggregate returned via out-parameter. It skips
cleanly (with printed reasons) where no cross toolchain or emulator exists,
and verifies RV64 aggregate classification from emitted MIR. Two genuine
findings are documented: by-value aggregates are gated to RV64 only
(GAP-1), and `#pragma pack` is silently ignored on AMD64 (DEFECT-1, pinned as
an `expectedFailure`).

### 4.11 libc gap closure (WorkerHenry)

`stdlib/README.md` gained a full §7.2–§7.31 clause inventory. A new exact
`<math.h>` (`stdlib/include/math.h`) implements the IEEE-754 exactly-rounded
subset (classification, `fabs`/`copysign`/`fmax`/`fmin`/`fdim`, rounding
family, `frexp`/`ldexp`/`scalbn`/`ilogb`/`logb`, `fmod`/`modf`/`nextafter`)
for `float` and `double`, and `strerror` now covers every `<errno.h>` value.
Missing clauses are documented as absent, not stubbed: `<complex.h>`,
`<tgmath.h>`, `<threads.h>`, all transcendental/inexactly-rounded math, every
`long double` entry point, and `#pragma STDC FENV_ACCESS`. Verified by
`tests/test_cephyr_libc_gaps.py` (114 checks against a Python oracle, exit 0).

### 4.12 SDK addition (WorkerLouis)

An additive, ABI-safe `profile` field on `cephyr_context_options` lets an
embedded context select a compilation profile by name; it is validated on
create and appended as `--profile=NAME`, taking precedence over an earlier
`--profile` in `argv`. Version-prefix size checking keeps v1 callers working,
no symbol was added and `cephyr_abi_version()` stays at 1. Covered by new
assertions in `tests/sdk.c`.

### 4.13 Proof-status contract (WorkerIrene)

`tests/factir_proof.cpp` now reports **18 proved / 4 disproved / 2 unknown**
identities at widths 8/16/32/64, including four new proved identities
(`(x&M)|(x&~M)==x`, `(x^y)^y==x`, `(x<<1)==(x+x)`, `(x*4)==(x<<2)`), two
disproved identities with extracted counterexamples, and two genuinely
unknown results. `classify()` fails closed: only UNSAT is `proved`, only SAT
is `disproved`, everything else is `unknown`, and every case asserts the two
agree. `docs/PROOFS.md` documents the contract and its boundary.

### 4.14 Honest boundaries documented (Workers Edward, Jack, Kate)

Three workers were assigned audits and delivered documented refusal rather
than scaffolding:
- `docs/VECTORIZATION.md` and `tests/test_vectorize_rejection.py` (25 tests):
  there is no vectoriser, no SIMD codegen and no parallelism analysis; SIMD
  flags, attributes, intrinsics and pragmas are rejected; vectorisation
  pragmas are **silently dropped** (recorded defect, pinned by the test).
- `docs/PROFILING.md` and `tests/test_profile_flags.py` (20 tests): there is no
  PGO and no cost model; every `-fprofile-*`, coverage, `-pg` and cost flag is
  rejected. The `--profile=UNKNOWN` silent-accept case is recorded as a defect.
- `docs/INCREMENTAL.md` and `tests/test_incremental_cache.py` (13 tests): the
  incremental cache is a library with no driver call site; `--cache` and
  `[paths] cache_path` are inert. Properties that are not observable at the
  driver level are stated as not observable instead of being claimed.

## 5. Files changed

### 5.1 Principal

| file | change |
| --- | --- |
| `cornerstone/Cephyr/src/main.cpp` | `-O` level parsing and pass-bundle mapping; help text |
| `cornerstone/Cephyr/CMakeLists.txt` | stale-cache `CMAKE_EXECUTABLE_FORMAT` warning; registration of 12 worker test suites (each guarded by `EXISTS`; the Moonstone suite is conditional on the analysis being built) |
| `cornerstone/Cephyr/README.md` | documented the optimization levels |
| `cornerstone/Cephyr/tests/test_optimization_levels.py` | new driver-level `-O` contract test |
| `cornerstone/Aurocks/scripts/aurocks.pl` | restored (repairs the dangling `scripts/aurocks.pl` symlink) |
| `cornerstone/Cephyr/IMPLEMENTATION_REPORT.md` | this report |

### 5.2 Workers (all changes are inside their owned paths)

Modified: `src/mir_verify.c`, `src/mir_verify.h`, `src/moonstone_analysis.cpp`,
`src/embedding.cpp`, `include/cephyr/Cephyr.h`, `FactIR.hpp`,
`cmake/NativeTools.cmake`, `stdlib/src/stdlib.c`, `stdlib/src/string.c`,
`stdlib/README.md`, `qml/README.md`, `docs/FactIR.md`, `docs/MIRModel.md`,
`SDK.md`, `tests/factir_proof.cpp`, `tests/sdk.c`.

Added: `stdlib/include/math.h`, `qml/NativeGuardedReduce.qpass`,
`qml/profiles/guarded.toml`, `docs/{ABI,C11_CONFORMANCE,INCREMENTAL,OPTIMIZATION,PROFILING,PROOFS,VECTORIZATION}.md`,
`tests/c11_conformance/**`, `tests/{test_c11_conformance,test_cephyr_abi_aggregates,test_cephyr_libc_gaps,test_factir_relations,test_incremental_cache,test_install_packaging,test_mir_passes_new,test_mir_verify_contracts,test_moonstone_analysis_checks,test_profile_flags,test_qml_pipeline,test_vectorize_rejection,qa_matrix}.py`,
`tests/QA_REPORT.md`.

## 6. Verification

| suite | command | result |
| --- | --- | --- |
| full (default config) | `ctest --test-dir build/cephyr-session --output-on-failure -j6` | 70/76, 6 failures all environment |
| aggregate root build | `ctest --test-dir build/libstone-root -R '^cephyr' --output-on-failure -j8` | 71/77, 6 failures all environment |
| Moonstone analysis check | `ctest --test-dir build/libstone-root -R cephyr.moonstone-checks` | exit 0 |
| same, baseline build tree | `ctest --test-dir build/cephyr-profiles-make -j8` | 57/64 before changes (QA re-run), no regression after |
| optimization levels | `python3 tests/test_optimization_levels.py --cephyr ...` | exit 0, 8 tests |
| C11 conformance | `python3 tests/test_c11_conformance.py --cephyr ...` | exit 0, 62 pass / 1 unsupported / 0 fail |
| ABI aggregates | `python3 tests/test_cephyr_abi_aggregates.py --cephyr ...` | exit 0, 29 tests, 2 skips |
| libc gaps | `python3 tests/test_cephyr_libc_gaps.py --cephyr ...` | exit 0, 114 checks |
| proofs | `./cephyr-factir-proof-test` | exit 0, 18 proved / 4 disproved / 2 unknown |
| install packaging | `python3 tests/test_install_packaging.py --build-dir ...` | exit 0 |
| FactIR relations | `python3 tests/test_factir_relations.py` | exit 0 |
| vectorisation boundary | `python3 tests/test_vectorize_rejection.py` | exit 0, 25 tests |
| profiling boundary | `python3 tests/test_profile_flags.py` | exit 0, 20 tests |
| incremental cache | `python3 tests/test_incremental_cache.py --cephyr ...` | exit 0, 13 tests |
| QML pipeline | `python3 tests/test_qml_pipeline.py --cephyr ...` | exit 0 |
| MIR contracts | `python3 tests/test_mir_verify_contracts.py` | exit 0 |
| MIR pass reachability | `python3 tests/test_mir_passes_new.py --cephyr ...` | exit 0 |

## 7. Known defects and unfinished work

Recorded honestly; none is presented as complete.

1. **No cross-target execution.** `aarch64-linux-gnu-*`, `riscv64-linux-gnu-*`
   and qemu are absent, so AArch64 and RV64 behaviour is *constructed and
   MIR-classified* but not executed. All cross rows are recorded as
   environment SKIPs.
2. **`cephyr.install-packaging` requires an ELF-aware configure.** In the
   baseline tree's stale cache (`CMAKE_EXECUTABLE_FORMAT=Unknown`) CMake
   relinks `bin/cephyr` and `cmake --install` fails; reconfiguring with
   `-DCMAKE_EXECUTABLE_FORMAT=ELF` (or a fresh tree) fixes it. A warning now
   names the condition. Root cause is CMake cache staleness, not Cephyr code.
3. **`#pragma pack` is silently ignored** on AMD64 (WorkerFrank DEFECT-1);
   `sizeof`/`offsetof` disagree with GCC. Pinned as an expected failure.
4. **By-value aggregates are gated to RV64** (WorkerFrank GAP-1);
   AMD64/AArch64 reject them with a diagnostic.
5. **Vectorisation pragmas are silently dropped** (WorkerEdward DEFECT-1).
6. **`--profile=UNKNOWN`** is silently accepted on QML-only frontend-only
   invocations (WorkerJack defect).
7. **`SameOperands` MIR rewrites never fire on C input** because no CSE runs
   before the rewrite pass (WorkerDiana finding).
8. **The incremental cache has no driver call site**; `--cache` is inert
   (WorkerKate finding).
9. **Unimplemented language/environment features** remain: `_Thread_local`,
   `<threads.h>`, `<complex.h>`, `<tgmath.h>`, transcendental math, `long
   double` math entry points, `#pragma STDC FENV_ACCESS`, and no CSE/inliner/
   loop optimizer/vectorizer/PGO/cost model.
10. **Modified `tests/embedding.c` contract nuance** (WorkerLouis note): a
    descriptor truncated inside the new optional `profile` field is now
    accepted under the v1-prefix rule; a stricter assertion would use
    `offsetof(cephyr_coatext_options, profile) - 1`.
11. **Aggregate Libstone build.** The root build with `-DLIBSTONE_BUILD_CEPHYR=ON`
    additionally requires `-DLIBSTONE_BUILD_LIMESTONE=OFF` on this revision
    because `limestone/tunah` does not compile against the current `equinoxng`
    API (`set_observers`, `set_interrupt`, `add_node` are gone). This is
    unrelated to Cephyr and was not modified. With that option the root build
    completes (`build_exit=0`).
12. **Three worker suites needed a cross-configuration fix.** In the
    Moonstone-enabled build `-Overify` legitimately emits advisory
    `note[cephyr.moonstone.*]` diagnostics, and `--moonstone-profile` is
    accepted because Prolific is present. `test_optimization_levels.py`,
    `test_vectorize_rejection.py` and `test_profile_flags.py` were made
    configuration-aware (notes allowed but never `error[`/`warning[`; the
    profiling rows probe the build) and now pass in both configurations.

## 8. Reproduce

```sh
cmake -S cornerstone/Cephyr -B build/cephyr-session \
  -DCMAKE_BUILD_TYPE=Release -DLIBSTONE_BUILD_TESTS=ON \
  -DCEPHYR_PREBUILT_RUNTIME_ROOT=$PWD/build/cephyr-profiles-make/native-packages
cmake --build build/cephyr-session -j12
ctest --test-dir build/cephyr-session --output-on-failure -j8
```

`CEPHYR_PREBUILT_RUNTIME_ROOT` is needed only because no cross `gcc` is
installed to package the AArch64/RV64 runtime from source.
