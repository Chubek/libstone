# YASS — Yet Another Synthesizer Synthesizer

YASS compiles a bounded synthesis-domain specification into an executable
specialized synthesizer. A generated synthesizer accepts subsequent problem
specifications, finds a candidate in its frozen grammar, independently
checks it with SMTLIB2, and admits it only after Henpeck/LibProof replay.

YASS currently provides two domains:

* **cli_word** — synthesize arithmetic and bitwise command-line utilities.
  CLIUtilGen compiles each selected candidate into standalone portable C11
  and builds and executes the resulting binary against its examples.
* **joint_sygus** — synthesize several mutually constrained scalar functions
  in one problem (Bool and bitvectors through 32 bits). ProtocolGen is an
  example. The output is a checked term bundle, suitable for building other
  code-generation backends. It does not claim to implement an RTOS.

## Build and run

The public driver is a Tilly program (`tilly/Pipeline.tly`), hosted by a C++
embedding executable. The algorithms and adapters are in a reusable C++
SDK, since Henpeck, LibSynth and SMTLIB2 expose native C++ APIs. Tilly calls
the SDK through Tourchstone Extens1bl's typed registry. Each phase has a
checked predecessor; a failed phase cannot publish a result.

The repository uses `tourchstone` (its actual spelling), `headstone/SMTLIB2`
(the implementation's actual location), and **Marble** (Tilly's project
manager, called Pebble in the design discussion). Build Extens1bl with Tilly
and KernCC enabled first. On Linux, install libyaml and libffi development
packages in addition to the C/C++ toolchain and CMake. A minimal embedding
build (without the full Tilly CLI) is:

```sh
# from libstone root; see the dependency README files for other prerequisites
cmake -S cornerstone/Shiba30 -B cornerstone/Shiba30/build \
  -DSHIBA30_BUILD_TESTS=OFF -DSHIBA30_BUILD_CLI=OFF \
  -DSHIBA30_ENABLE_LUA=OFF -DSHIBA30_ENABLE_TCL=OFF \
  -DSHIBA30_ENABLE_NATIVE_PLUGINS=OFF
cmake --build cornerstone/Shiba30/build --target shiba30 -j2
cmake -S tourchstone/dynload -B tourchstone/dynload/build \
  -DBUILD_SHARED_LIBS=ON -DDYNLOAD_BUILD_TOOLS=OFF \
  -DDYNLOAD_BUILD_TESTS=OFF -DQBFD_BUILD_TESTS=OFF
cmake --build tourchstone/dynload/build --target tdynload -j2
make -C millstone/kerncc -j2 \
  SHIBA_LIBDIR="$PWD/cornerstone/Shiba30/build" \
  DYNLOAD_LIBDIR="$PWD/tourchstone/dynload/build"
cmake -S tourchstone/extens1bl -B tourchstone/extens1bl/build \
  -DEXTENS1BL_WITH_TILLY=ON -DTILLY_BUILD_CLI=OFF \
  -DTILLY_WITH_KERNCC=ON -DEXTENS1BL_WITH_CCAMR=OFF \
  -DEXTENS1BL_WITH_LAZULI=OFF -DEXTENS1BL_WITH_XTL=OFF \
  -DEXTENS1BL_WITH_MULL=OFF -DEXTENS1BL_BUILD_TESTS=OFF
cmake --build tourchstone/extens1bl/build -j2

cd cornerstone/YASS
make
make check
build/yass generate profiles/CLIUtilGen.yass build/CLIUtilGen
build/CLIUtilGen/CLIUtilGen synthesize examples/xor8.util build/xor8
build/xor8/xor8 255 3
# 252
build/CLIUtilGen/CLIUtilGen replay examples/xor8.util build/xor8
```

With a full Tilly CLI including Marble (KernCC enabled), check and lock the
Tilly project with `make marble-check marble-install`. If you enabled
`TILLY_BUILD_CLI=ON` in the Extens1bl build above, pass
`TILLY=../../tourchstone/extens1bl/build/tilly/tilly` to those make targets.
The `Marble.toml`
entrypoint is `tilly/Project.tly`, which runs the checked-in CLIUtilGen
example through the full host. `make marble-demo` requires a fresh
`build/CLIUtilGen` output directory name. Marble's own CLI reports evaluated
process statuses; the make target checks that the expected executable has
actually been produced.

The explicit native bootstrap uses precisely the same SDK and performs the
same validation, without running the Tilly orchestration layer:

```sh
make native
make check-core
build/yass-native generate profiles/CLIUtilGen.yass build/CLIUtilGen
```

The native route requires C11/C++20 compilers, GNU Make, POSIX process
facilities, Perl for NeoTMG and Python 3 for ArchML/test scripts. It does not
require an external SMT solver. The bundle destination filesystem needs
atomic no-replace directory rename support. The Makefile embeds the source directory;
set `YASS_HOME` to an alternate full YASS checkout when relocating a binary.
`EX1_LIB`, `EX1_INCLUDE`, and `TILLY` can be overridden on the make command
line. Generated projects link `build/libyass.a` under `YASS_ROOT`.

The SDK uses an Amalgam8-generated phase transition header checked into
`amalgam8/`. Ordinary builds consume that snapshot. To check its provenance,
run `make check-amalgam8 AMALGAM8=/path/to/amalgam8` with an Amalgam8 binary
built from this checkout.

Profiles can declare SDK and Tourchstone interface versions for deployment.
A joint profile can optionally use CCAMR to expand its concrete grammar at
generation time. See [profile extensions](docs/extensions.md).

## KernCC and programmable Tilly pipelines

YASS can execute a trusted Tilly program that imports any supported kernel
from the actual Millstone catalog. It runs in Extens1bl's Tilly backend:
Tilly invokes KernCC to compile the catalogued C into KernIR, generates a
native shared object, and calls checked exports through DynLOAD. Integer
calls retain libffi; extended types use KernIR's C-compiler-checked frame
adapters, which preserve the actual aggregate calling convention. There is
no fallback to direct headers on this import path.

```sh
# from cornerstone/YASS
TILLY_ALLOW_NATIVE_KERNELS=1 build/yass kernel examples/popcount.tly
# 8

TILLY_ALLOW_NATIVE_KERNELS=1 build/yass generate \
  profiles/CLIUtilGen.yass build/kernel-CLIUtilGen \
  --pipeline tilly/KernelPipeline.tly
```

A custom pipeline may call kernel functions directly or as nested arguments
to native YASS callbacks. `yass.require_equal(i64,i64)->i64` permits
kernel-result assertions to gate generation. The pipeline must invoke
`yass.parse`, `yass.synthesize`, `yass.verify` and `yass.emit` exactly once
and in that order, and return i64 value 1. The last callback requests
publication; the SDK publishes only after Extens1bl has validated the
entire evaluation. The standalone `kernel` command defaults to an i64 final result and supports
`--result i64|f64|string|bool|nil`. It does not expose generation callbacks.

```text
G:ImportKernel(Bits){kernels.millstone.popcount};
Host:Call(name: "yass.require_equal")
{
  Bits:mulib_popcount_u64{255};
  Host:Value{8};
};
```

Native imports are **opt-in**: set `TILLY_ALLOW_NATIVE_KERNELS=1` for trusted
scripts and catalogs only. `TILLY_KERNCC_CATALOG` selects the Millstone
catalog directory; `TILLY_KERNCC_INCLUDE_PATH` overrides the C system header
search path. The import ABI accepts fixed-prototype functions with checked
integer, real, object-pointer, struct/union and supported array layouts.
Aggregate objects remain session-local; use `Kern:Record`, `Kern:Field`,
`Kern:Address` and `Kern:Deref` to construct and manipulate them. Buffer
operations are available through `Kern:Alloc`, `Kern:Buffer`, `Kern:Read`
and `Kern:Write`. See Tilly's README for the lifetime and native trust
model, ABI limits and the complete environment settings. The core SDK
still uses directly linked Millstone process, hash and artifact kernels.
Generated synthesizer binaries retain their native SDK execution path.

Real catalog examples:

```sh
TILLY_ALLOW_NATIVE_KERNELS=1 build/yass kernel examples/crc32.tly
# 3421780262 (CRC32 of "123456789")

TILLY_ALLOW_NATIVE_KERNELS=1 TILLY_KERNIR_LIBRARIES=m \
  build/yass kernel examples/geometry.tly --result f64
# 2.5 (two structs passed by value, double returned)
```

`make check-host` exercises the Extens1bl path independently of native
kernel permission; `make check-kerncc` tests the real kernel route. `make
check` runs both. To build just the core orchestrator without native kernel
support, configure Extens1bl with `-DTILLY_WITH_KERNCC=OFF` and run
`make check-host` rather than the full check.

## Example: CLIUtilGen.yass

```text
synthesizer CLIUtilGen
domain cli_word
width 8
arity 2
height 2
limit 1000
arch amd64
operator xor
operator add
operator sub
operator and
operator or
operator not
constant 0
constant 1
end
```

This input selects the typed grammar, word width, candidate-height bound,
candidate limit and architecture description. The search plan is
precomputed from these declarations using Henpeck's generalized synthesis
engine. Variables and constants form terminals with depth 1; each operator
application increases derivation height by one. YASS emits its executable
specialization, not merely a command alias.

A dynamic specification for the generated CLIUtilGen:

```text
utility xor8
example 7 3 4
example 255 1 254
example 1 1 0
contract x0 x1 xor
end
```

Examples give input words followed by the expected output. The optional
contract is a postfix expression over the formal parameters and permitted
word semantics. It is checked universally over the selected fixed-width
word domain. With examples only the proof concerns precisely those rows.
The generated C implements unsigned modular arithmetic after every node,
takes exactly the declared number of decimal arguments, rejects malformed
or out-of-range arguments, supports `--help`, and returns 2 on usage errors.

## Example: a general joint synthesizer

```sh
build/yass generate profiles/ProtocolGen.yass build/ProtocolGen
build/ProtocolGen/ProtocolGen synthesize examples/protocol.sl build/protocol
build/ProtocolGen/ProtocolGen replay examples/protocol.sl build/protocol
```

The .yass file embeds a typed Henpeck SyGuS problem as `sygus` lines. Its
explicit scalar function grammars define the domain. The seed constraints
are validated as a problem, but do not restrict future problems. The
generated executable accepts another joint SyGuS problem with exactly the
same grammar/signature and new constraints. Grammar substitution is
rejected. Bool/BV contracts and assumptions are supported within the
underlying solver and checker bounds; unknown and unsupported results fail
closed. There is intentionally no automatic C emitter for arbitrary joint
protocols or RTOS state machines.

[ChickenML](henpeck/README.md) can optionally guide proof tactics for joint
problems. The produced certificate is admitted and replayed by the same
Henpeck kernel path.

[SemaSynth](../../flintstone/SemaSynth/) is an end-to-end example using a
joint profile for formal-language and software-language semantics.

## Produced artifacts

Generator bundle:

| Artifact | Meaning |
|---|---|
| `profile.yass` | normalized generator specification with any expansion frozen |
| `plan.hgp` | canonical Henpeck HGP1 plan; deserialization rebuilds the frontier |
| `factory.hpp` | public Henpeck C++ plan factory |
| `generator.cpp` | specialized executable source embedding the profile and plan |
| `Makefile` and named executable | buildable generated synthesizer |
| `target.archdb.json` | compiled ArchML architecture description, if selected |
| `SHA256SUMS` | Millstone SHA-256 digests of the generated files |

Utility/proof bundle contains `candidate.txt`, `candidate.fsp` (checked
LibProof certificate), `evidence.hge` (Henpeck HGE1), `check.smt2`
(counterexample query), the original dynamic specification and plan digest.
For cli_word it also contains `utility.c`, the Makefile and compiled
utility. Replay reconstructs the original plan and goal, compares the
stored input to the supplied specification, checks the exact candidate and
proof, independently reruns SMTLIB2, and reconstructs and compares the
generated C source. The hash list is a reproducibility/integrity aid, not
a signature.

## Architecture and scope

See [architecture](docs/architecture.md) and [language reference](docs/language.md).

The design supports future domain backends such as RTOS scheduling, IPC and
device-driver synthesis, but those need explicit typed semantics,
candidate languages, verifiers and emission strategies. Current YASS does
not synthesize arbitrary Turing-complete programs, arbitrary POSIX utilities
or RTOS implementations. The proof covers the synthesized HOL semantics,
not compiler correctness, filesystem state, or all host OS behavior.

See [STATUS.md](STATUS.md) for observed test results and outstanding runtime verification.
