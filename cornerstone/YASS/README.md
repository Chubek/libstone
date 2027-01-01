# YASS — Yet Another Synthesizer Synthesizer

YASS compiles a bounded synthesis-domain specification into an executable
specialized synthesizer. A generated synthesizer accepts subsequent problem
specifications, finds a candidate in its frozen grammar, independently
checks it with SMTLIB2, and admits it only after Henpeck/LibProof replay.

This initial implementation has two real domains:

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
enabled first. A minimal embedding build is:

```sh
# from libstone root; see Extens1bl and Tilly documentation for prerequisites
cmake -S tourchstone/extens1bl -B tourchstone/extens1bl/build \
  -DEXTENS1BL_WITH_TILLY=ON -DTILLY_BUILD_CLI=OFF \
  -DTILLY_WITH_KERNCC=OFF -DEXTENS1BL_WITH_CCAMR=OFF \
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
Tilly project with `make marble-check marble-install`. The `Marble.toml`
entrypoint is `tilly/Project.tly`, which runs the checked-in CLIUtilGen
example through the full host. `make marble-demo` requires a fresh
`build/CLIUtilGen` output directory name. Marble's own CLI reports evaluated
process statuses; inspect the child result and generated artifact rather
than interpreting a successful Marble evaluation as a successful build.

The explicit native bootstrap uses precisely the same SDK and performs the
same validation, without running the Tilly orchestration layer:

```sh
make native
make check-core
build/yass-native generate profiles/CLIUtilGen.yass build/CLIUtilGen
```

The native route requires C11/C++20 compilers, GNU Make, POSIX process
facilities, Perl for NeoTMG and Python 3 for ArchML/test scripts. It does not
require an external SMT solver. The Makefile embeds the source directory;
set `YASS_HOME` to an alternate full YASS checkout when relocating a binary.
`EX1_LIB`, `EX1_INCLUDE`, and `TILLY` can be overridden on the make command
line. Generated projects link `build/libyass.a` under `YASS_ROOT`.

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

## Produced artifacts

Generator bundle:

| Artifact | Meaning |
|---|---|
| `profile.yass` | normalized original generator specification |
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
utility. Replay reconstructs the original plan and goal, checks the exact
candidate and proof, independently reruns SMTLIB2, and reconstructs and
compares the generated C source. The hash list is a reproducibility/integrity
aid, not a signature.

## Architecture and scope

See [architecture](docs/architecture.md) and [language reference](docs/language.md).

The design supports future domain backends such as RTOS scheduling, IPC and
device-driver synthesis, but those need explicit typed semantics,
candidate languages, verifiers and emission strategies. Current YASS does
not synthesize arbitrary Turing-complete programs, arbitrary POSIX utilities
or RTOS implementations. The proof covers the synthesized HOL semantics,
not compiler correctness, filesystem state, or all host OS behavior.

See [STATUS.md](STATUS.md) for observed test results and outstanding runtime verification.
