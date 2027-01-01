# KernCC capability and evidence snapshot

This is a test snapshot, not a C11 conformance claim or a guarantee for other
hosts or inputs. `kernir verify` checks structure, not semantic equivalence,
memory safety, authenticity, or a proof. See `README.md` for design boundaries.

## Reproduce

From the repository root, with built KernCC, Shiba30, DynLOAD, NeoTMG, Python 3,
a C compiler, and Node.js (optional for Wasm execution):

```sh
python3 millstone/kerncc/tests/integration/regression.py \
  --kerncc millstone/kerncc/build/kerncc \
  --kernir millstone/kerncc/build/kernir \
  --neotmg cornerstone/NeoTMG/bin/neotmg
python3 millstone/kerncc/tests/integration/benchmark.py \
  --kerncc millstone/kerncc/build/kerncc \
  --kernir millstone/kerncc/build/kernir --repeats 10
python3 millstone/kerncc/tests/integration/headstone.py \
  --kerncc millstone/kerncc/build/kerncc \
  --kernir millstone/kerncc/build/kernir \
  --neotmg cornerstone/NeoTMG/bin/neotmg \
  --dynload /path/to/libtdynload.so
```

The regression reports unavailable optional compilers and Node as skips. A
missing required tool, unexpected exit code, or failed assertion is a failure.
It creates and removes a private temporary directory; `TMPDIR` selects its
parent. The pre-existing `make -C millstone/kerncc check` supplies additional
SDK, catalog, loader and error-path coverage.

## Evidence matrix

| Area | Observed on the host below | Boundary |
|---|---|---|
| Frontend and KernIR | Both JSON and binary compile `examples/arithmetic.h`; binary payload equals JSON, and both verify. Four truncated, extended, digest-corrupted and payload-corrupted frames are rejected. | One small input; digest is not authentication. |
| Native archive | An archive emitted from binary KernIR links and executes from independent `cc` and `clang` C11 consumers. Emitting without `--trusted-native` is rejected. | Linux host ABI only; not cross-compilation, not sandboxed. |
| Native shared metadata | The regression emits an ELF shared object and inspects KrnIDL/1. Existing `check.sh` exercises DynIDL calls and rejects a corrupted interface section. | Inspection is not authentication or an atomic inspect/load security boundary. |
| Wasm | Node independently instantiates the output and checks 3,969 `add` and 256 `sq` calls. Existing `check.sh` also runs 41,401 calls. | Only this i32 arithmetic example and defined inputs; not arbitrary C, memory, or a component runtime. Skipped if Node is missing. |
| AMIR, C11, reports | Existing `check.sh` emits AMIR, prepared C, analysis, Markdown and obligations; it rejects pointer-heavy ring AMIR. | Emission alone is not independent execution or semantic equivalence. |
| NeoTMG and Millstone | Existing `check.sh` generates WIT/proto from the arithmetic interface and exercises ring allocation, FIFO, full/empty and free through native calls. | Ring's four pointer-bearing functions are excluded from the portable interface. IDL generation is not RPC execution. |
| C/C++ SDK | Existing `check.sh` exercises C ABI ownership and filters and C++ presets, framing, rejection and 40,401 native calls. | Tests do not establish thread safety or complete ABI compatibility. |
| Headstone / proofs | The CCAMR bridge imports functions from KrnIDL using DynIDL and DynLOAD. The test compares 441 calls with an independent C oracle and checks trust, lifetime, ABI mismatch, and unsupported signatures. The obligations target emits pending items. | Four C-default signatures are supported. Each chunk needs the generated prelude and trusts the native library. No proof certificates or automatic discharge. |
| Other platforms and targets | AArch64 ELF objects were generated and inspected offline. Runtime tests used Linux x86_64. | No AArch64 runtime, non-Linux execution, or PE/Mach-O native build was verified. |

## Recorded run

On Linux x86_64, GCC 16.2.1, Clang 23.1.5, Node 26.13.1, the standalone
regression reported **13 checks passed**, including both C consumers and Node.
It also passed all 13 checks with the coordinator's separately built
`/tmp/opencode/kerncc-integrated/kerncc` and `kernir`, using the same command
above with those two paths substituted.
The existing `make check` passed with the real local dependencies. Its SDK
loop made 40,401 calls; its Wasm loop made 40,401 `add` and 1,000 `sq` calls.

The standalone Headstone test requires the CCAMR headers, a C++20 compiler,
a C compiler, a native shared-library linker and a built DynLOAD library.
The bridge supports `int(void)`, `int(int)`, `int(int,int)` and
`unsigned int(unsigned int)`. The test rejects pointer, floating-point and
three-argument signatures. See [the bridge documentation](../../tourchstone/dynidl/headstone.md)
for the lifetime and trust contracts.

For these runs Shiba30 was built with C23 enabled but Lua, Tcl and native
plugins disabled. The local DynLOAD CMake build produced `libtdynload.so`;
the KernCC Makefile's default `-ldynload` did not find it. The successful
build/check at that earlier revision used this explicit override (paths are
local examples). The integrated Makefile now defaults to `-ltdynload`;
`DYNLOAD_LIB` can select another installed name.

```sh
make -C millstone/kerncc check \
  SHIBA_LIBDIR=/tmp/opencode/kerncc-w6-shiba \
  DYNLOAD_LIBDIR=/tmp/opencode/kerncc-w6-dynload \
  'LINK=-L/tmp/opencode/kerncc-w6-shiba -lshiba30 -L/tmp/opencode/kerncc-w6-dynload -ltdynload -Wl,-rpath,/tmp/opencode/kerncc-w6-shiba -Wl,-rpath,/tmp/opencode/kerncc-w6-dynload'
```

The sparse checkout was expanded to include the actual Shiba30, DynLOAD and
Millstone dependencies before building; this override is not a portable build
recipe. Normal builds may use differently named installed libraries.

### Small-input timing

The benchmark runs one warmup, then ten fresh processes per operation, using
wall-clock `perf_counter`, the example header and the above build. It includes
process startup, filesystem output and verification; it is not kernel
execution throughput, a scalability test, or a stable comparison of presets.
The following are a single sequential run and will vary with load:

| Operation | Median | Min–max | Output bytes |
|---|---:|---:|---:|
| One-and-Done compile | 0.015192 s | 0.014534–0.015814 s | 15,076 |
| Ever-Lasting compile | 0.016580 s | 0.014919–0.017616 s | 15,507 |
| Verify Ever-Lasting JSON | 0.005124 s | 0.004495–0.005629 s | input 15,507 |

A separate sequential run against the coordinator's integrated binaries
(`--repeats 10`, same host and benchmark) gave, respectively: One-and-Done
0.018361 s median (0.017847–0.019351), Ever-Lasting 0.018252 s
(0.017945–0.020552), and verification 0.005899 s (0.005749–0.006415).
These are different runs and builds; the results do not establish a performance
difference between them.

## Outstanding completion criteria

* Full C11 preprocessing and semantic extraction are not established. Prove
  support with independently compiled configuration and include fixtures;
  diagnose unsupported constructs rather than approximating them.
  The provenance regression covers physical exports across `#line` and
  macro-only nested includes. It checks declaration spelling for nested
  qualifiers, which the structured type summary still cannot represent.
  Dependency digests are computed after preprocessing, not from an atomic
  snapshot of the bytes read.
* KernIR/1 remains a captured tree with structural checks. The separate
  `KernIR-CFG/1` verifier checks reachability, types, dominance and explicit
  loads and stores in a restricted subset. Frontend and backend integration,
  cross-module resolution, aliasing and a checked memory model remain open.
* AMIR and Wasm cover restricted scalar subsets. Pointer-heavy ring rejection
  is reproducible with `make -C millstone/kerncc check`; broader lowering needs
  executable differential tests for memory, calls, control flow and ABI.
* KernCC now retains supported Shiba C23 ABI layouts in KrnIDL function
  facts. The opt-in native frame adapters assert the actual compiler's
  scalar types, record sizes, alignment and offsets, enabling typed real,
  object-pointer and aggregate calls in Tilly. This does not establish a
  portable floating/aggregate representation, a general memory/ownership
  proof or unknown record layouts. Native replay is trusted code, not a
  sandbox.
* The opt-in CLI cache fingerprints source, options and tool contents for
  dependency-free inputs. Caching include-bearing inputs still needs complete
  dependency and include-resolution tracking.
* The cross-target replay fixture checks byte-identical AArch64 ELF objects
  from the same serialized IR and rejects ABI and dependency mismatches.
  AArch64 execution, broader ABI fixtures, cancellation and pass scheduling,
  and fuzz campaigns remain open.
* The build and tests run on Linux with GNU Make and BSD bmake (`-r`).
  Cross-host artifact replay and full dependency-instrumented ASan/UBSan runs
  remain to be demonstrated.
