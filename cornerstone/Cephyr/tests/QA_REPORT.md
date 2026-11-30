# Cephyr QA Report — independent verification

Author: WorkerMary (independent QA). Repository: `/mnt/nvme/libstone`
(Cephyr at `cornerstone/Cephyr`), revision `de4e2401edde52450892424525fa23e0c65b2d9a`
plus uncommitted worker changes in the working tree.

Everything below was executed by this worker. Nothing is copied from another
worker's `Progress.md` without an independent command and observed result.

Reproduce the whole matrix with:

```sh
python3 cornerstone/Cephyr/tests/qa_matrix.py --build build/cephyr-profiles-make \
    --check-clean-configure --check-integration-rejection
```

---

## 1. Environment

| Item | Value |
| --- | --- |
| Host | Linux, x86_64 |
| CMake | 4.4.3 |
| Python | 3.14.7 |
| CTest build tree | `/mnt/nvme/libstone/build/cephyr-profiles-make` |
| `CMAKE_BUILD_TYPE` | `Release` |
| `CEPHYR_BUILD_TESTS` | `ON` |
| `CEPHYR_ENABLE_MOONSTONE` | `OFF` |
| `CEPHYR_PREBUILT_RUNTIME_ROOT` | `/mnt/nvme/libstone/build/cephyr-mir-runtime` (out-of-tree, pre-existing) |
| Registered CTest tests | 64 |

Environment gaps (verified with `shutil.which`, all absent):

| Missing dependency | Consequence |
| --- | --- |
| `aarch64-linux-gnu-gcc` | AArch64 libc packaging, AArch64 long-double/printf tests |
| `aarch64-linux-gnu-ld` | AArch64 shared-object / assembler cross cases |
| `riscv64-linux-gnu-gcc` | RV64 soft-fp, long-double, libc packaging |
| `riscv64-linux-gnu-ld` | RV64 shared-object / DSO cross cases |
| `qemu-aarch64`, `qemu-riscv64` | No cross-target *execution* is possible at all |

**Caveat on the moving target.** Other workers were editing product sources and
rebuilding the shared build tree *while* these runs were in progress
(`src/main.cpp` mtime 02:00:16, `cmake/NativeTools.cmake` 01:58:45,
`build/cephyr-profiles-make/cephyr` 02:01:03, while `cephyr-c-api-test` was
still the 01:36:50 binary). The baseline below is therefore "the shared build
tree as observed", not a hermetic build of a frozen revision. Two independent
runs (01:47 and 01:56) produced identical counts, so the numbers are stable,
but a clean-tree re-verification is still required after integration.

---

## 2. Baseline (re-run by QA, not taken from the manifest)

```sh
cd /mnt/nvme/libstone
ctest --test-dir build/cephyr-profiles-make --output-on-failure -j8
```

| Field | Value |
| --- | --- |
| Exit code | **8** |
| Tests | 64 |
| Passed | **57** |
| Failed | **7** |
| Skipped / Not Run | 0 |
| Wall time | ~21 s |
| Log | `/dev/shm/cephyr-work/WorkerMary/logs/baseline-ctest.log` |

This matches the manifest baseline (57/64) exactly. The manifest is therefore
**CONFIRMED** for the baseline counts.

### 2.1 Failure attribution (each failure re-run in isolation)

Each failing test was re-run alone (`ctest -R '^name$' --output-on-failure`) so
that the diagnostic is unambiguous; `ctest -j8` interleaves output and makes
naive attribution wrong (the first version of `qa_matrix.py` mis-attributed
`cephyr.c-api` to `riscv64-linux-gnu-ld` for exactly this reason).

| # | Test | Class | Evidence |
| --- | --- | --- | --- |
| 9 | `cephyr.c-api` | ENVIRONMENT | `tests/embedding.c:345` compiles `--target=aarch64-linux-gnu` assembler input with `-shared`; needs `aarch64-linux-gnu-ld` |
| 21 | `cephyr.driver` | ENVIRONMENT | `error[cephyr.tool]: cannot execute 'riscv64-linux-gnu-ld'` and `'aarch64-linux-gnu-ld'` (2 failures) |
| 45 | `cephyr.c11-rv64-soft-fp` | ENVIRONMENT | `FileNotFoundError: 'riscv64-linux-gnu-gcc'` |
| 46 | `cephyr.c11-rv64-long-double` | ENVIRONMENT | `FileNotFoundError: 'riscv64-linux-gnu-gcc'` |
| 48 | `cephyr.c11-aarch64-long-double` | ENVIRONMENT | `FileNotFoundError: 'aarch64-linux-gnu-gcc'` |
| 62 | `cephyr.libc` | ENVIRONMENT | `stdlib/build.sh: line 37: aarch64-linux-gnu-gcc: command not found` (x86_64 half passes) |
| 64 | `cephyr.installed-api` | **PRODUCT** | `file INSTALL cannot find .../CMakeFiles/CMakeRelink.dir/sandstone-as` |

Result: **6 environment failures, 1 product failure.** The product failure is
the only genuine regression in the baseline.

---

## 3. The real install defect

Reproduced directly, without CTest:

```sh
cmake --install build/cephyr-profiles-make \
    --prefix build/cephyr-profiles-make/qa-matrix/install-prefix --config Release
# exit 1
```

```
CMake Error at .../cmake_install.cmake:150 (file):
  file INSTALL cannot find
  "/mnt/nvme/libstone/build/cephyr-profiles-make/CMakeFiles/CMakeRelink.dir/sandstone-as":
  No such file or directory.
```

Cause: `install(TARGETS cephyr_sandas ...)` in `cmake/NativeTools.cmake` makes
CMake install the *relinked* artifact from `CMakeFiles/CMakeRelink.dir/`, which
only exists during `cmake --build`, never during `cmake --install`. Everything
else installs correctly (the log shows the Archon stdspec tree, `libcephyr`,
`native-packages/{AMD64,AArch64,RISCV64IM}`, and the SymAS banks all staged
successfully), so the defect is narrow: the packaged native tools.

Regression check: `tests/qa_matrix.py` row `amd64-release-install` fails with
exit 1 for this reason and is classified `PRODUCT`. When the fix lands, that
row must flip to PASS.

---

## 4. Second finding: a clean configure is not reproducible on this host

```sh
cmake -S cornerstone/Cephyr -B <scratch> -DCMAKE_BUILD_TYPE=Release -DCEPHYR_BUILD_TESTS=ON
# exit 1
```

```
CMake Error at cmake/NativePackages.cmake:42 (message):
  Packaging aarch64-linux-gnu libc requires aarch64-linux-gnu-gcc.  Set
  CEPHYR_PACKAGE_CC_AArch64 or supply CEPHYR_PREBUILT_RUNTIME_ROOT.
```

The recorded baseline build only configures because it passes
`-DCEPHYR_PREBUILT_RUNTIME_ROOT=/mnt/nvme/libstone/build/cephyr-mir-runtime`,
an out-of-tree directory produced by a different build. That is an
**environment** limitation, not a product defect, but it means:

* the documented build line in `README.md` (`cmake -S cornerstone/Cephyr -B build-cephyr`)
  does not work on a host without cross compilers;
* any CI or reviewer reproducing the baseline must be told the extra option.

WorkerKate independently reported the same behaviour; QA confirmed it with the
command above. Documenting the option in `README.md`/`docs/INCREMENTAL.md` is
recommended (owner: WorkerKate / principal).

---

## 5. Regression matrix

Produced by `python3 cornerstone/Cephyr/tests/qa_matrix.py`. Machine-readable
copy: `/dev/shm/cephyr-work/WorkerMary/logs/qa_matrix.json`
(schema `cephyr-qa-matrix/1`).

| Row | Configuration | Command | Exit | Pass | Fail | Skip | Status |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `amd64-release` | AMD64 / Release / Moonstone OFF | `ctest --test-dir build/cephyr-profiles-make --output-on-failure -j8 --output-junit …` | 8 | 57 | 7 | 0 | FAIL (ENVIRONMENT: 6 env + 1 product) |
| `amd64-release-install` | AMD64 / Release / install | `cmake --install build/cephyr-profiles-make --prefix … --config Release` | 1 | 0 | 1 | 0 | FAIL (PRODUCT) |
| `amd64-debug` | AMD64 / Debug | not run | – | – | – | – | **SKIPPED** — no Debug tree; full rebuild is opt-in (`--debug-build-dir` / `--configure-debug`) |
| `aarch64-cross-exec` | AArch64 cross | not run | – | – | – | – | **SKIPPED** — missing `aarch64-linux-gnu-gcc`, `aarch64-linux-gnu-ld`, `qemu-aarch64` |
| `riscv64-cross-exec` | RV64 cross | not run | – | – | – | – | **SKIPPED** — missing `riscv64-linux-gnu-gcc`, `riscv64-linux-gnu-ld`, `qemu-riscv64` |
| `standalone-configure-clean` | fresh configure, no prebuilt runtime | `cmake -S cornerstone/Cephyr -B <scratch> -DCMAKE_BUILD_TYPE=Release -DCEPHYR_BUILD_TESTS=ON` | 1 | 0 | 1 | 0 | FAIL (ENVIRONMENT: aarch64-linux-gnu-gcc) |
| `integrations-on-standalone` | `CEPHYR_ENABLE_MOONSTONE=ON`, standalone | `cmake … -DCEPHYR_ENABLE_MOONSTONE=ON -DCEPHYR_PREBUILT_RUNTIME_ROOT=…` | 1 | 1 | 0 | 0 | PASS — rejected with the documented `FATAL_ERROR` ("requires LIBSTONE_BUILD_MOONSTONE in a root build") |
| `integrations-on-root` | Moonstone via LibStone root build | not run | – | – | – | – | **SKIPPED** — needs a full root build with `-DLIBSTONE_BUILD_MOONSTONE=ON`; the pre-existing `build/cephyr-profiles-moonstone` registers 0 tests, so it is not evidence |

Matrix summary: 8 rows, 1 pass, 3 fail (2 product, 1 environment-only), 4 skipped.

`qa_matrix.py` exit status is 1 whenever any row is FAIL; that is the honest
current state. A row is only PASS if its command was executed here; anything
unavailable is SKIPPED with the missing dependency named. `--list` prints the
row ids; `--only id1,id2` runs a subset.

### 5.1 What the matrix does **not** cover

* No AArch64 or RV64 *execution*: no cross compiler, no linker, no emulator.
  Every cross-target row is SKIPPED, never PASS.
* No Debug build in this session (a full rebuild was outside the QA budget and
  would have raced with the other workers' rebuilds of the shared tree).
* No Moonstone-enabled test run (needs a LibStone root build).
* No sanitizer, no LTO, no `-O0`/`-O3` matrix: `-O` flags are rejected or inert
  in this driver (see `docs/PROFILING.md`), so such rows would be meaningless.

---

## 6. Audit of other workers' claims

Verdicts: **CONFIRMED** = I ran the command myself and saw the claimed result.
**UNVERIFIED** = no acceptance evidence delivered yet, or the claim cannot be
executed in this environment. **REJECTED** = I ran it and it did not hold.

| Worker | Claimed | Verified command (run by QA) | Observed | Verdict |
| --- | --- | --- | --- | --- |
| WorkerEdward | 22-assertion vectorisation-boundary test passes; `docs/VECTORIZATION.md` written | `python3 tests/test_vectorize_rejection.py` | `Ran 22 tests … OK`, exit 0 | **CONFIRMED** (test behaviour). Doc content not line-by-line reviewed. |
| WorkerIrene | Rewritten `tests/factir_proof.cpp`: new proved/disproved/unknown cases, UNKNOWN never counted as proved | `g++ -std=c++20 tests/factir_proof.cpp third_party/satie/src/SatieMemory.cpp -Iinclude -Icornerstone/Archon/archon/irgen/native -I. -Ithird_party/satie/include -Ithird_party/satie/third_party/memtkx/include` then run | compiles clean; `proof status: proved=18 disproved=4 unknown=2`, exit 0; starved-budget cases report `unknown`; `mul_four_is_shl_three_i64` disproved with counterexample x=UINT64_MAX | **CONFIRMED** |
| WorkerJack | `tests/test_profile_flags.py`: 15 tests OK; all PGO flags rejected with `error[cephyr.option]` | `python3 tests/test_profile_flags.py` | `Ran 15 tests … OK`, exit 0 | **CONFIRMED** (test passes). Its `Progress.md` still contains stale template text ("Current work: Mission defined", "Modified files: _None yet_") despite claiming COMPLETE — documentation inconsistency, not a functional defect. |
| WorkerKate | `tests/test_incremental_cache.py`: 13 tests OK; standalone configure needs `CEPHYR_PREBUILT_RUNTIME_ROOT` | `python3 tests/test_incremental_cache.py --cephyr build/cephyr-profiles-make/cephyr` | `Ran 13 tests … OK`, exit 0 | **CONFIRMED**, and its clean-configure finding independently reproduced by QA (§4). |
| WorkerFred | Clause-indexed C11 conformance suite under `tests/c11_conformance/` | `python3 tests/test_c11_conformance.py --cephyr build/cephyr-profiles-make/cephyr` | `63 cases: 62 passed, 0 failed, 1 unsupported`, exit 0 | **CONFIRMED** (suite delivered late in the audit window; the 1 unsupported case is declared, not silently skipped) |
| WorkerGeorge | MIR verifier contracts, `tests/test_mir_verify_contracts.py` | not run — `src/mir_verify.h` is modified but no test file or completion claim exists | partial artifact only | **UNVERIFIED** |
| WorkerAlice | Moonstone analysis check, `tests/test_moonstone_analysis_checks.py` | not run — `src/moonstone_analysis.cpp` modified, no test file, `Progress.md` `INITIALIZING` | partial artifact only | **UNVERIFIED** |
| WorkerBob | FactIR relations + `tests/test_factir_relations.py` | not run — `FactIR.hpp` unmodified at audit time, no test file | no deliverable | **UNVERIFIED** |
| WorkerCharlie | QML pass + `tests/test_qml_pipeline.py` | not run — no test file, `qml/` unmodified | no deliverable | **UNVERIFIED** |
| WorkerDiana | New `mir/*.mirpass` rule + `tests/test_mir_passes_new.py` | not run — test file exists but `Progress.md` is `INITIALIZING` and no acceptance result is recorded | unverified artifact | **UNVERIFIED** |
| WorkerFrank | ABI aggregate tests `tests/test_cephyr_abi_aggregates.py` | not run — file exists, no recorded result, `Progress.md` `INITIALIZING` | unverified artifact | **UNVERIFIED** |
| WorkerGrace | Install defect fixed in `cmake/NativeTools.cmake`; `tests/test_install_packaging.py` added | `python3 tests/test_install_packaging.py --build-dir build/cephyr-profiles-make` | `Ran 7 tests … FAILED (failures=3)`; `file INSTALL cannot find …/CMakeFiles/CMakeRelink.dir/cephyr` | **UNVERIFIED — still FAILING.** The regression test exists and is honest, but the shared build tree has not been re-configured after the `NativeTools.cmake` edit, so the fix is not yet demonstrated. Re-run after the principal's reconfigure+rebuild. |
| WorkerHenry | libc gap audit + implementations, `tests/test_cephyr_libc_gaps.py` | not run — `stdlib/src/stdlib.c` has a 1-line change, no test file | partial artifact only | **UNVERIFIED** |
| WorkerLouis | SDK addition + `tests/sdk.c` / `include/cephyr/Cephyr.h` | not run — files modified, `Progress.md` `INITIALIZING`, no acceptance result | unverified artifact | **UNVERIFIED** |
| Principal | Baseline 57/64 with the 7 failures listed in `MANIFEST.json` | `ctest --test-dir build/cephyr-profiles-make --output-on-failure -j8` | 57/64, exit 8, same 7 tests | **CONFIRMED** |

### 6.1 Claims QA could not verify, and why

1. **Any cross-target (AArch64 / RV64) behaviour.** No compiler, linker or
   emulator on this host. Every claim about AArch64/RV64 code generation,
   ABI conformance, or execution remains UNVERIFIED, including the manifest's
   own "preserve the working AArch64/RV64IM compilation paths" objective.
2. **WorkerGrace's install fix.** `cmake/NativeTools.cmake` is modified in the
   working tree, but `cmake --install` still fails at audit time. The shared
   build tree was being rebuilt concurrently, so this needs a re-run after the
   principal's integration build before it can be accepted or rejected.
3. **All `INITIALIZING` workers** (George, Alice, Bob, Charlie, Diana,
   Frank, Henry, Louis): no acceptance command has been recorded, so there is
   nothing to verify. Partial source edits are visible (`src/mir_verify.h`,
   `src/moonstone_analysis.cpp`, `include/cephyr/Cephyr.h`, `tests/sdk.c`,
   `src/embedding.cpp`, `src/main.cpp`, `stdlib/src/stdlib.c`,
   `docs/MIRModel.md`) but an unbuilt edit is not evidence.
4. **Documentation content claims** (e.g. "13 named failure modes" in
   `docs/INCREMENTAL.md`, "what is rejected" in `docs/VECTORIZATION.md`): the
   accompanying tests pass, but QA did not line-by-line audit the prose.

---

## 7. Recommendations

1. Fix the install defect (`install(PROGRAMS $<TARGET_FILE:…>)` instead of
   `install(TARGETS …)` for the relinked native tools) and re-run
   `python3 tests/qa_matrix.py --build build/cephyr-profiles-make`; the
   `amd64-release-install` row must become PASS.
2. Document `CEPHYR_PREBUILT_RUNTIME_ROOT` (or the cross-compiler requirement)
   in the README build section; a fresh configure currently fails on this host.
3. Install `aarch64-linux-gnu-{gcc,ld}`, `riscv64-linux-gnu-{gcc,ld}` and
   `qemu-{aarch64,riscv64}` if any cross-target claim is to be accepted; until
   then treat all cross-target results as UNVERIFIED, not as passing.
4. Register the new test files in `CMakeLists.txt` only after their acceptance
   commands have been run and recorded; `qa_matrix.py` needs no registration
   (see `CMAKE_HOOK.md` in the QA coordination directory).
5. Re-run the whole matrix on a clean, fully rebuilt tree once integration
   stops moving, and compare against the baseline in §2.
