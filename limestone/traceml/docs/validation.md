# TraceML validation and measurement

## Correctness

From the repository root, with the normal Limestone dependencies available:

```sh
cmake -S limestone -B build/traceml-test -DCMAKE_BUILD_TYPE=Release \
  -DLIMESTONE_BUILD_TESTS=ON -DLIMESTONE_BUILD_TOOLS=ON
cmake --build build/traceml-test --parallel --target traceml-w6-tape traceml-w6-c99
ctest --test-dir build/traceml-test -R '^traceml-w6-(tape|source|c99)' --output-on-failure
```

When the structured trace IR implementation is linked, also build
`traceml-w6-trace-ir` and run `ctest --test-dir build/traceml-test -R
'^traceml-w6-(optimized|amd64)' --output-on-failure`. On a full Limestone
build, `ctest --test-dir build/traceml-test -R traceml --output-on-failure`
runs these and the other TraceML suites. The test programs use fixed
`std::mt19937_64` seeds, draw inputs directly from the engine, and report
the seed and zero-based case index on failure.

| Test | Comparison and checks |
| --- | --- |
| `traceml-w6-source-properties` | MetaKrivine closed-source and host-argument executions against an integer oracle for 8 boundary inputs and 256 seeded inputs (`0xb98c2f4d592a10e3`). Exercises lazy argument discard, branch selection, and checked signed overflow. |
| `traceml-w6-c99-differential` | The same inputs through an emitted C99 translation unit and a C99 driver, linked by the C compiler with `libtraceml`. Compares values to the MetaKrivine fixture and checks overflow status, byte offset, line, column, and preservation of the caller's result on error. The build runs the host fixture generator, so this target is enabled only when building for the host. |
| `traceml-w6-tape-differential` | 128 seeded CESK-Theta tapes (`0x56f2846cb50a7d41`) with varying update chains, signed bit patterns, iteration counts, hot thresholds, and step budgets. Compares the full machine state and guest-step count with tracing disabled and enabled, checks arithmetic independently, and requires actual portable trace execution and a branch side exit. |
| `traceml-w6-optimized-trace-differential` | Structured trace IR before and after optimization on 128 seeded states (`0xfc8a1b5ed2ab4709`). Compares result, step accounting, all state, and guard recovery against unoptimized portable execution, with an independent wrapping arithmetic check. |
| `traceml-w6-amd64-differential` | Generated AMD64 System V trace against the portable structured trace IR interpreter on the same inputs. Checks return value, prior and skipped writes, sparse guard ID, resume PC, recovery state, bounds errors, and explicit `Unsupported` for a trace that can be run with the portable foreign dispatcher. CTest reports a skip when the native backend is built but unavailable on the host. |

To instrument the C and C++ code with Clang ASan and UBSan, use a separate
build directory. The C99 fixture and runtime inherit the C flags, and both
the fixture generator and tests link with the sanitizer runtime. The UBSan
ignorelist covers only the vendored DParser: its host parser generator
otherwise stops on pointer arithmetic or indirect-call checks before
TraceML is built.

```sh
mkdir -p build/traceml-sanitize
printf '%s\n' '[undefined]' 'src:*/third_party/dparser/*' > build/traceml-sanitize/dparser.ignore
CC=clang CXX=clang++ cmake -S limestone -B build/traceml-sanitize \
  -DCMAKE_BUILD_TYPE=Debug -DLIMESTONE_BUILD_TESTS=ON \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fsanitize-ignorelist=$PWD/build/traceml-sanitize/dparser.ignore -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/traceml-sanitize --parallel --target traceml-w6-tape traceml-w6-c99
ctest --test-dir build/traceml-sanitize -R '^traceml-w6-(tape|source|c99)' --output-on-failure
```

## Opt-in CESK-Theta benchmark

```sh
cmake -S limestone -B build/traceml-bench -DCMAKE_BUILD_TYPE=Release \
  -DLIMESTONE_BUILD_TESTS=OFF -DLIMESTONE_BUILD_TRACEML_BENCHMARK=ON
cmake --build build/traceml-bench --parallel --target traceml-w6-bench
./build/traceml-bench/traceml-w6-bench
```

The program runs a single 10,000-iteration countdown tape (70,005 guest
instructions per invocation). It measures `cesk_theta::execute` with hot
thresholds 0 (interpreter) and 1 (portable loop tracing), holding other
options and inputs fixed. Each tier gets 3 untimed warmup invocations and 9
timed samples of 20 fresh invocations. The tier that runs first alternates
between paired samples. Each sample uses `std::chrono::steady_clock` and is
divided by the number of guest instructions executed. The output contains
all samples in execution order and their median in ns/guest instruction.

The timed interval includes tape verification, state setup and destruction,
trace recording and installation, the final guard exit, and a result check.
The trace cache is per invocation. This is an end-to-end timing of one tape;
it does not isolate steady-state trace throughput or measure the source,
C99, or native code tiers. Save the raw output with the commit, build type,
compiler versions and flags, OS, CPU model, and CPU affinity if set. For
comparisons, keep those settings fixed and repeat the entire process on an idle
machine. Timings are not CTest pass criteria.
