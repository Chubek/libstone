# tools/evidence

Reproducible measurement helpers for Dynamo release evidence. These tools
measure; they do not test new behaviour and they change no engine code.

| File | Purpose |
| --- | --- |
| `baseline.sh` | Configure, build and test the standalone `host` project from a worktree root; print a machine-readable summary. |

## `baseline.sh`

```sh
# from a worktree root, or from cornerstone/Dynamo
cornerstone/Dynamo/tools/evidence/baseline.sh /path/to/build-dynamo [JOBS]
```

* `BUILD_DIR` (required) — scratch CMake build tree; created if absent. Logs go
  to `BUILD_DIR/evidence/{configure,build,ctest}.log`.
* `JOBS` (optional, default `6`) — value passed to `cmake --build --parallel`.
  It must be a positive integer.

It is POSIX `sh`, needs only `cmake`, `ctest`, `git`, `pkg-config` and a C/C++
toolchain, and performs no network access: the configure step passes
`-DFETCHCONTENT_FULLY_DISCONNECTED=ON`, and nothing in the Dynamo build graph
uses `FetchContent` or `ExternalProject`, so the flag changes no behaviour.

stdout is a `key=value` block (comments begin with `#`); progress goes to stderr,
so redirection works:

```sh
cornerstone/Dynamo/tools/evidence/baseline.sh /tmp/b > summary.env
grep -q '^result=PASS$' summary.env
```

Run the build-directory reuse regression test with
`sh cornerstone/Dynamo/tools/evidence/tests/run-tests.sh`.

### Output keys

```
revision branch root source build_dir
platform kernel cores
compiler.cc compiler.cxx cmake pkg_config jsoncpp python z3
configure_rc build_rc ctest_rc
tests.registered tests.total tests.passed tests.failed
tests.skipped tests.timeout tests.not_run tests.other
result
```

`tests.total` counts CTest result lines, `tests.registered` comes from
`ctest -N`; a disagreement forces `result=FAIL` so a test that never reported
cannot be silently dropped. `z3=absent` is reported rather than hidden.

### Exit status

`0` only when configure, build and every test succeeded, at least one test ran,
and the registered count equals the reported count. Any failure, timeout,
not-run, or a registered/reported mismatch exits `1`. A **skip is not a pass**:
skips are counted in `tests.skipped` and do not contribute to `tests.passed`.

## Recorded behaviour

Measured 2026-12-05 on the `completion/w01` worktree at
`4928da1ecca1a380e35afebb341e1c63a3ca69e4`, Linux x86-64, GCC 16.2.1,
CMake 4.4.3.

### Success case — real Dynamo tree

```
$ cornerstone/Dynamo/tools/evidence/baseline.sh /mnt/warble/tempdir/opencode/build-w01-script
...
tests.registered=75
tests.total=75
tests.passed=75
tests.failed=0
tests.skipped=0
tests.timeout=0
tests.not_run=0
tests.other=0
result=PASS
$ echo $?
0
```

### Refusal case 1 — configure failure

A fixture source whose `CMakeLists.txt` calls `message(FATAL_ERROR …)`:

```
$ DYNAMO_ROOT=<fixture> tools/evidence/baseline.sh <build> > out.env; echo $?
1
configure_rc=1
build_rc=1
ctest_rc=1
tests.total=0
result=FAIL
```

### Refusal case 2 — one failing test and one skipped test

A fixture project with three registered tests: one passing, one failing
(`cmake -E false`), one skipped (`exit 77` with `SKIP_RETURN_CODE 77`):

```
$ DYNAMO_ROOT=<fixture> tools/evidence/baseline.sh <build> > out.env; echo $?
1
tests.registered=3
tests.total=3
tests.passed=1
tests.failed=1
tests.skipped=1
result=FAIL
```

This is the important one: the skipped test is reported as a skip and the run
still fails, so a skip cannot inflate a pass count. The fixtures are throwaway
projects under the scratch directory; they are not part of this repository.

## Boundary

`baseline.sh` measures one build configuration on one machine. It does not run
sanitisers, alternate compilers, the aggregate libstone build, installed-header
consumption, or any Mahak measurement. Its output is evidence, not proof; see
[`docs/BASELINE_EVIDENCE.md`](../../docs/BASELINE_EVIDENCE.md) and
[`docs/RELEASE_EVIDENCE.md`](../../docs/RELEASE_EVIDENCE.md).
