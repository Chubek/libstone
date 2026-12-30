# Building, testing and quality gates

CCAMR is a header-only C++17 library. Consumers need only `include/ccamr` and
the C++17 standard library; the installed CMake package exports the interface
target `Headstone::CCAMR`.

## Prerequisites

- CMake >= 3.20 and a C++17 compiler (GCC or Clang; strict mode is tested
  with both where available).
- Optional: Python 3 for the differential conformance runner.
- Optional: an independent `lua5.4` for differential testing. CCAMR does not
  link Lua and does not need it to build.
- Optional: clang for libFuzzer.
- No network access is required. The build does not invoke generators in the
  normal consumer path.

## Reproducible green build

From the component root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Strict acceptance command:

```sh
cmake -S . -B build -DCCAMR_STRICT=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

`CCAMR_STRICT=ON` adds `-Wall -Wextra -Wpedantic -Werror` to first-party
targets. It is intentionally not propagated through the interface target, so a
consumer never inherits CCAMR's warning policy.

The registration list for this snapshot is 36 tests and all of them pass under
`-DCCAMR_STRICT=ON`; `stdlib_test` now expects the 70 library names
`stdlib::register_library` registers.

Build artifacts belong in `build/` or `/tmp`, never in the source tree. The
configure step writes generated header-check translation units to
`build/header_checks/`; `file(GLOB ... CONFIGURE_DEPENDS)` refreshes the test
and header lists when files are added.

## What the gates check

- `ccamr_header_checks` (built with every normal build) includes each
  `include/ccamr/*.hpp` alone with the strict flags.
- `ccamr_tests` is the stable top-level API smoke suite and includes a second
  translation unit (`tests/other.cpp`).
- `ccamr_odr` is a dedicated multi-TU link/ODR check.
- `tests/*_test.cpp` is globbed automatically; each file gets one executable
  and one CTest entry. Workers must not edit `CMakeLists.txt` to add a test.
- `quality_test` exercises malformed/adversarial input (including malformed
  numerals, Lua patterns and `string.pack`/`unpack`/`packsize` formats), exact
  fit-and-one-below boundaries for every documented `Limits` field,
  deterministic repeats and a fixed-seed bounded byte-soup loop;
  `tests/tests.cpp` stays the stable API smoke suite.
- `ccamr_conformance` is the default-gate Lua 5.4 differential corpus (see
  below); `ccamr_lua_upstream` is an opt-in hook.
- `ccamr_install_consumer` installs this build to a temporary prefix, configures
  an unrelated external project with `find_package(CCAMR CONFIG REQUIRED)`,
  builds it, links `Headstone::CCAMR` and runs it.

Run a single test with:

```sh
ctest --test-dir build -R quality_test --output-on-failure
```

## Sanitizers

`CCAMR_SANITIZE` is a comma-separated sanitizer list applied to first-party
executables and header checks:

```sh
cmake -S . -B build-asan -DCCAMR_STRICT=ON \
  -DCCAMR_SANITIZE=address,undefined -DCMAKE_BUILD_TYPE=Debug
cmake --build build-asan -j
ctest --test-dir build-asan --output-on-failure
```

The consumer interface remains sanitizer-free; only the local test binaries are
instrumented.

## Fuzzing

libFuzzer requires clang (GCC has no libFuzzer). The checked-in seed corpus
lives in `tests/conformance/fuzz_seeds/` and the entry point uses a bounded but
realistic `Limits` budget (`source_bytes = 16384`, `tokens = 16384`,
`instructions = 16384`, `stack = 1024`, `locals = 512`, `nesting = 64`).

The committed seed corpus has 17 inputs across arithmetic, bit patterns,
closures, `goto`, iteration, metatables, numbers, patterns, `string.pack`,
`string.format`, tables, UTF-8, varargs and deliberately malformed bytes.

Bounded CTest smoke run in the default gate (registered only when the fuzzer is
built with clang):

```sh
cmake -S . -B build-fuzz -DCCAMR_BUILD_FUZZERS=ON \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Debug
cmake --build build-fuzz -j --target ccamr_fuzz_compile
ctest --test-dir build-fuzz -R fuzz --output-on-failure
```

The smoke budget defaults to `CCAMR_FUZZ_SMOKE_RUNS=5000` and runs the seed
directory with a fixed `-seed=1729`, so the gate is reproducible.

Opt-in bounded long-run mode, still registered as a single deterministic CTest
test (default 60 seconds, fixed seed, memory and per-input timeouts), writing
new units only under the build tree:

```sh
cmake -S . -B build-fuzz-long -DCCAMR_BUILD_FUZZERS=ON \
  -DCCAMR_FUZZ_LONG=ON -DCCAMR_FUZZ_LONG_SECONDS=60 \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Debug
cmake --build build-fuzz-long -j --target ccamr_fuzz_compile
ctest --test-dir build-fuzz-long -R fuzz_long --output-on-failure
```

Unbounded local campaigns write new coverage to a temporary corpus, never the
source tree:

```sh
mkdir -p /tmp/ccamr-corpus
build-fuzz/ccamr_fuzz_compile -max_total_time=30 \
  /tmp/ccamr-corpus tests/conformance/fuzz_seeds
```

`CCAMR_BUILD_FUZZERS` is `OFF` by default and the target is not installed.

## Sanitizer helper script

`CCAMR_SANITIZE` is a comma-separated sanitizer list applied to first-party
executables and header checks; the consumer interface remains sanitizer-free.
The convenience script runs the address+undefined gate end to end:

```sh
tools/run_sanitizers.sh              # build-asan, GCC or Clang
CXX=clang++ CCAMR_WITH_FUZZ=1 tools/run_sanitizers.sh build-asan-fuzz
```

Manual equivalent:

```sh
cmake -S . -B build-asan -DCCAMR_STRICT=ON \
  -DCCAMR_SANITIZE=address,undefined -DCMAKE_BUILD_TYPE=Debug
cmake --build build-asan -j
ASAN_OPTIONS=abort_on_error=1:halt_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ctest --test-dir build-asan --output-on-failure
```

When `CCAMR_SANITIZE` contains `address`, CMake builds `tools/sanitizer_check.cpp`
and registers `ccamr_sanitizer_presence`, which fails if the binary is not
actually instrumented, so a mis-typed flag cannot produce a silently
uninstrumented "sanitizer" gate. `CCAMR_SANITIZE` with a non-GCC/Clang compiler
is a configure-time error.


## Optional CLI and REPLs

These are development tools, `OFF` by default and outside the installed consumer
interface:

```sh
cmake -S . -B build-tools -DCCAMR_BUILD_CLI=ON -DCCAMR_BUILD_REPL=ON
cmake --build build-tools -j
build-tools/ccamr_cli -e '1 + 2 * 3'          # prints 7
build-tools/ccamr_cli --max-nesting 2 -e '1+2+3'
printf '1+1\n:quit\n' | build-tools/ccamr_repl
```

CLI exit codes are `0` success, `1` compile/runtime error, `2` usage error.
`-e` evaluates an expression; a positional file is executed as a chunk.

The REPL uses a small bounded `std::getline` loop rather than Firestone's
`libdsl/LibDSL.hpp`. LibDSL is MIT-licensed reference material, but it is
C++20-only (lambda template arguments, concepts, `std::remove_cvref_t`) and
does not compile under this project's required `-std=c++17`, so depending on it
would break the header-only/toolchain guarantee.

The separate [`iccamr`](../repl/README.md) console uses Amalgam8 REPLGen on
POSIX with private C++20 dependencies. Build it with
`-DCCAMR_BUILD_ICCAMR=ON` and `cmake --build build-tools --target iccamr`.

## Lua 5.4 differential conformance (default gate)

The runner is dependency-free Python 3. CTest always builds a dedicated
development driver (`tools/conformance_driver.cpp`) and registers
`ccamr_conformance` in the default test path when Python 3 is found:

```sh
cmake -S . -B build -DCCAMR_STRICT=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build -R conformance --output-on-failure
```

The runner is dependency-free Python 3 and the driver is a development-only
target (`tools/conformance_driver.cpp`), built from the checked-in headers.
Configure and run with and without a reference interpreter:

```sh
# with lua5.4 (or set LUA54=/path/to/lua5.4)
cmake -S . -B build -DCCAMR_STRICT=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build -R conformance --output-on-failure   # runs 86 programs

# without lua5.4: same command prints SKIP and CTest reports Skipped, never Passed
env -u LUA54 PATH=/usr/bin:/bin ctest --test-dir build -R conformance -V
```

The reference interpreter is auto-detected from the `LUA54` environment
variable (an executable path) and then from `lua5.4` on `PATH`. `LUA54` wins
when set:

```sh
LUA54=/opt/lua-5.4.9/bin/lua5.4 ctest --test-dir build -R conformance -V
```

* With a reference: every corpus program prints `PASS`/`FAIL`; the test fails
  on any stdout, exit-status or stderr-class difference.
* Without a reference: the runner prints `SKIP: no reference lua5.4 found ...`
  and exits 77. CTest reports the test as `Skipped` (it never reports it as
  passed), so a missing reference cannot hide behind a green run.
* An empty corpus or an unreadable corpus program is a hard failure, as is a
  missing CCAMR driver.

stdout is compared after normalizing pointer spellings (`table: 0x...`); stderr
is compared by class (`syntax`, `runtime`, `limit`, `io`, `unsupported`, `none`)
because exact host wording is not stable. A `-- ccamr-stderr: CLASS` directive
pins the expected class for a corpus program.

Add a corpus case by dropping a `.lua` file into `tests/conformance/corpus/`.
Use a script (`print(...)`) for statement/error coverage, or a single
`-- ccamr-eval: EXPR` line for expression coverage (the reference runs
`lua5.4 -e 'print(EXPR)'`). Expression directives must yield a single value; use
script mode for multi-result coverage. Keep each case inside the executable subset
documented in `docs/STATUS.md`; a case that needs a documented gap belongs in
the divergence table of `docs/spec/lua54.md`, not in the green corpus.

Corpus size is measured, not implied:

| Point | Programs | Runnable | Documented skips |
| --- | --- | --- | --- |
| wave-1 integration scaffold | 8 | 8 | 0 |
| wave-2 baseline | 26 | 26 | 0 |
| conformance task (round 3) | 56 | 49 | 7 |
| current tree (this snapshot) | 86 | 86 | 0 |

The added programs cover metatables/metamethods (`__index`, `__newindex`,
`__add`, `__eq`, `__lt`, `__le`, `__call`, `__len`, `__concat`, prototype
inheritance), `pairs`/`ipairs`, `string.gmatch` and `utf8.codes`, the string
library and patterns, `string.format`, `string.pack`/`unpack`/`packsize`, the
table library, closures/upvalues, varargs and multi-result adjustment,
`goto`/labels, integer wrap/floor-division/bitwise edges, float edges,
`tonumber`/`tostring`, the math library, numeric `for`, and syntax/runtime/
unsupported error classes.

Each program is self-contained and deterministic: fixed values only, no clock,
locale or host paths; table iteration is either sorted by the program or
compared with the `-- ccamr-sort-lines: 1` directive, which sorts output lines
before comparison because Lua permits any iteration order. Do not use that
directive to hide ordering that Lua actually fixes. Error programs pin the
expected class with `-- ccamr-stderr: syntax|runtime|limit|io|unsupported|none`.
The runner compares exact normalized stdout (pointer spellings and raw
addresses are the only normalizations), exact exit status and stderr class.

### Corpus skip policy

A program that reference Lua accepts but CCAMR deliberately refuses, or that
reproduces a reported divergence, lives in the corpus and is listed in
`tests/conformance/corpus/SKIP.txt` as:

```text
NAME.lua    non-empty reason
```

The runner prints `NAME.lua: SKIP (reason)` and counts skips separately from
passes. It is a configuration failure if a skip entry has no reason, names a
program that does not exist, or appears twice, so a typo cannot become a silent
pass. Every non-skipped program still runs against the reference; adding a new
corpus file therefore cannot hide a regression behind the skip file. Remove an
entry when its gap is fixed: the program then joins the gate unchanged. Each
skip also appears in the divergence table of `docs/spec/lua54.md` when it is an
implementation gap rather than a documented refusal.

The default-gate summary is machine-checkable, for example:

```text
conformance passed: 86 passed, 0 skipped, 0 failed (86 total) against /usr/bin/lua5.4
```

A failing run exits 1 and lists every failing program with the differing
stdout, exit status or stderr class. A missing reference exits 77 (`SKIP` in
CTest), never 0.

### Optional upstream Lua test suite hook

CCAMR never vendors the PUC-Rio official test suite. To run the promoted subset
against a copy you obtained legally:

```sh
cmake -S . -B build -DCCAMR_LUA_TESTS_DIR=/path/to/lua-5.4.9/test
cmake --build build -j
ctest --test-dir build -R upstream --output-on-failure
```

The hook registers `ccamr_lua_upstream` only when `CCAMR_LUA_TESTS_DIR` is set.
`tests/conformance/upstream_manifest.txt` lists the files opted into the gate;
nine files are listed today, and an empty manifest reports an explicit `SKIP`.
A user-supplied manifest
path can be selected without editing the checked-in file:

```sh
cmake -S . -B build -DCCAMR_LUA_TESTS_DIR=/path/to/lua-5.4.9/test \
  -DCCAMR_LUA_TESTS_MANIFEST=/tmp/my-promoted-files.txt
ctest --test-dir build -R upstream --output-on-failure
```

A listed file missing
from your suite copy is `SKIP`ped; a file whose CCAMR run reports an explicit
`unsupported` error is `SKIP`ped; any other difference is a failure. Licensing
and skip semantics are documented in `docs/spec/lua54.md`.

To run the official harness itself, from a disposable extracted suite directory:

```sh
lua5.4 -e '_U=true' all.lua
/absolute/path/to/build/ccamr_conformance_driver --suite-profile all.lua
```

`--suite-profile` selects the development host policy (clock, environment, I/O,
module loading, file reads/writes under the working directory), lends stdin,
and raises the instruction budget to 2²⁷. It sets `_U`, `_port`, and `_soft`
for portable user tests. This profile also supports running a single upstream
script directly. The optional manifest's `portable` marker applies these
flags to both executors; the normal corpus keeps its original limits and
host policy. Process execution and native modules remain unavailable.

The pin, numeric model, ABI assumptions and divergence table live in
`docs/spec/lua54.md`. The harness is a differential check, not a conformance
claim; `README.md` remains the authoritative capability list.

## Install and external consumers

```sh
cmake --install build --prefix /tmp/ccamr-prefix
```

Then in an unrelated project:

```cmake
find_package(CCAMR CONFIG REQUIRED)
target_link_libraries(app PRIVATE Headstone::CCAMR)
```

`pkg-config` metadata (`CCAMR.pc`) is installed too. The install-tree consumer
smoke test above performs this flow automatically. Builds are hermetic with
respect to Libstone: no build-time generator is required for normal builds, and
`CCAMR_AMALGAM8_EXECUTABLE`/`ccamr_verify_opcodes` remain opt-in development
checks for the checked-in opcode header.
