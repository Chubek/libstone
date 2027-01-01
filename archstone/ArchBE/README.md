# ArchBE 0.1: Architecture Backend Engineering

**ArchML describes architectures; ArchBE builds backends from those
descriptions.** The original implementation of ArchML's IR generator has
moved here, to archbe/irgen. Its native C backend, C99 representation
generators, target facts, translators, analysis and optimization stages,
assembler and linker providers, SMT proof tooling, and TargetIR catalogues
are not duplicated. The old archml.irgen module paths are compatibility
forwarders to the canonical ArchBE modules. The existing ArchML CLI and
C++ embedding API remain usable. All 18 shipped target descriptions are
still accepted by the ordinary generators.

## Core engine and public SDK

The canonical engine lives in `archbe/core.py`, artifact validation and
atomic publication in `archbe/artifacts.py`, and the public Python SDK in
`archbe/sdk.py`. The engine gets architecture sources, validated databases,
instruction descriptors, codecs and state semantics through `archml.api`.
An immutable session holds an architecture snapshot, options, transitive
source digests and a deterministic fingerprint. Generator extensions
register against the same session and safely publish validated text artifacts.

| Family | Implementation and responsibility |
| --- | --- |
| IRGen | Existing representation registry; standalone C99 IR, optionally the complete legacy pipeline. |
| BEGen | Full pipeline and supported native backend, with ABI/target selection and existing IRSynth hook. |
| ISELGen | Standalone C99 e-graph instruction selector, target patterns and facts. |
| ISCHEDGen | Standalone C99 SAT/modulo scheduler and target facts. |
| RTLGen | Register-transfer catalogue from typed ArchSem, with optional executable C99 transactional state transitions. |

All five are registered in `archbe/generators/`. Independent ISELGen and
ISCHEDGen use the same implementations as the IRGen pipeline.
RTLGen reports absent semantics and unavailable C99 lowering explicitly;
its output is architectural RTL, not clocked Verilog/VHDL.
Native BEGen supports the existing reviewed target/ABI providers, not all
ArchML architectures. Select `profile="legacy"` for non-native generation.

From the ArchBE directory:

```sh
tools/archbe families
tools/archbe gen IRGen ../ArchML/stdspec/riscv/rv64im.arch --ir typed-tac -o /tmp/ir
tools/archbe begen ../ArchML/stdspec/riscv/rv64im.arch -o /tmp/backend
tools/archbe iselgen ../ArchML/stdspec/riscv/rv64im.arch -o /tmp/isel
tools/archbe ischedgen ../ArchML/stdspec/riscv/rv64im.arch -o /tmp/isched
tools/archbe rtlgen ../ArchML/stdspec/riscv/rv64im.arch -o /tmp/rtl
```

```python
from archbe.sdk import Engine, Generator

engine = Engine()
session = engine.session(["../ArchML/stdspec/riscv/rv64im.arch"],
                         options={"oracle": False})
files = engine.generate("ISELGen", session)
engine.register(Generator("MyGen", "Example extension",
                          lambda s: {"target.txt": s.architectures[0]["architecture"]}))
engine.write("MyGen", session, "/tmp/custom-target")
```

The canonical legacy IRGen CLI implementation, target-IR lift/emit and native
object/link commands live in `archbe/cli.py`. `archbe-llsynth` and the
LLSynth standard library also use the ArchBE SDK. Old ArchML command and
module names are forwarding compatibility entry points. Install ArchBE for
backend generation; ArchML's standalone CMake install no longer installs
ArchBE by default (`ARCHML_INSTALL_ARCHBE_COMPAT=ON` opts into the old
combined Python installation).

### Proof-based synthesis

* **[IRSynth](IRSynth)/BESynth**: synthesizes low-level, code-generating selector
  rules and instruction fragments from typed word-semantic goals.
  Uses the actual Henpeck general HOL synthesis plan, grammar-frontier
  enumeration, counterexample search, proof tactics and kernel replay.
  This is not a second proof calculus or a pattern renamed as synthesis.

## Source layout

- `IRSynth/`: native proof-producing synthesis engine and public SDK.
- `IRSynth/python/archbe/irsynth/`: canonical Python synthesis, allocation, scheduling,
  selector-bank, profile and extension APIs.
- `archbe/irgen/`: deterministic generator and traditional backend stages.
- `tools/irsynth`: dedicated high-level synthesis CLI; `tools/archbe` also
  accepts all synthesis commands.

## Pipeline

    ArchML source -> validated ArchDB -> ArchBE target inventory
                                    -> legacy IRGen (all existing IRs)
                                    -> IRSynth semantic goal and PGO policy
                                        -> BESynth (Henpeck grammar search)
                                        -> proof-bearing candidate
                                        -> pure SSA/DAG, common subexpressions
                                        -> critical-path instruction scheduling
                                        -> last-use physical register allocation
                                        -> ArchML exact encode/decode
                                        -> Selector.c/.h, Fragment.bin/.s
                                        -> proof + plans + reproducible manifest

BESynth accepts pure total word expressions and a bounded grammar derived
from the actual ArchSem descriptions. Henpeck proves the candidate against
the original goal with no assumptions or axioms. The selected instruction
inventory is derived only from reviewed, single-result, register-only
ArchSem patterns. Proof replay reconstructs the grammar from the supplied
architecture, checks the exact candidate and certificate, independently
reconstructs scheduled/allotted register expressions, checks every selected
encoding, and compares every delivered file byte-for-byte.

The proof is about the modeled ArchSem word operation; it is not a claim
of a mechanized correspondence between an ArchML architecture specification
and a real processor. A fragment has explicit live-in registers and a result
register, not a function ABI. The original generated backend still provides
its classical full pipeline and native ABI facilities.

## Build and use

    make check
    # From Archstone/ArchBE:
    ../ArchML/tools/archmlc ../ArchML/stdspec/riscv/rv64im.arch -o /tmp/rv64im.archdb
    tools/archbe inventory /tmp/rv64im.archdb
    tools/archbe synthesize /tmp/rv64im.archdb examples/double.json -o /tmp/double
    tools/archbe verify /tmp/rv64im.archdb /tmp/double
    tools/archbe synthesize-bank /tmp/rv64im.archdb examples/bank.json -o /tmp/bank
    tools/archbe verify-bank /tmp/rv64im.archdb /tmp/bank

Use the actual ArchML CLI executable or python -m archml if the checkout
does not provide an archml wrapper. The compile target is
stdspec/riscv/rv64im.arch. Supply --engine explicitly to select a separately
built BESynth executable; the installed archbe command finds the adjacent
engine. Ordinary generation retains the original arguments:

    tools/archbe generate target-ir /tmp/rv64im.archdb -o /tmp/target-ir

CMake: configure ArchBE itself or enable LIBSTONE_BUILD_ARCHBE at the
Archstone/Libstone level. CMake install provides the executable and Python
SDK, as well as a relocated C++20 header SDK (ArchBE::IRSynth;
ArchBE::BESynth remains compatible), using the
exact bundled Henpeck, Firestone, Headstone, EquinoxNG and sfsexp headers
from the source revision. The sfsexp archive is built from its actual C
sources; its license is included. No second external parser or theorem
prover is silently substituted.

The Python SDK is accessible from archbe.irsynth (or the legacy archbe):

    from archbe.irsynth import IRSynth, ProfileCollector, ExtensionPolicy
    from archml import database
    db = database.load("/tmp/rv64im.archdb")
    sdk = IRSynth("build/besynth")
    bundle = sdk.synthesize(db, ["x"], ["mul", "x", 2], constants=[2],
        rules=[["proof", ["mul", "?x", 2], ["add", "?x", "?x"]]])
    assert sdk.verify(db, bundle)
    bundle.write("/tmp/double")

To integrate with ordinary generation, pass
options={"irsynth":{"engine":"/path/to/besynth","inputs":["x"],
"goal":["mul","x",2],"constants":[2]}} to archbe.irgen.generate_ir.
Specify target if there is more than one architecture. IRSynth appears
under the IRSynth/ prefix (legacy option besynth uses BESynth/); the text-only legacy generator transports
Fragment.bin as Fragment.bin.hex. IRSynth.from_generated recovers the
exact binary bundle and IRSynth.verify replays it.

For C++ embedders, include <archbe/IRSynth.hpp> (the original
<archbe/BESynth.hpp> remains available). The public namespace provides
request, context, synthesize, rewrite, verify, read_artifact and write_artifact.
A source-level request is a bounded s-expression, parsed by sfsexp:
see examples/request.sexp. The native CLI accepts synthesize or verify,
the request filename and an artifact directory.

## Rule synthesis and proof

A query specifies inputs (up to four), unsigned constants (up to four),
a goal expression, a derivation height (1–3), optional admitted operation
subset and optional rewrite rules. Operations supported in semantic goals
are add, sub, mul, and, or, xor, not, neg, shl, lshr. Values are modular
bitvectors, 1–64 bits, with total logical shifts. A particular target may
admit fewer selectable operations; arithmetic operators are obtained from
the validated target descriptions. Other semantics fail closed.

The resulting proof bundle contains:

| file | meaning |
| --- | --- |
| Query.sexp | exact typed grammar inputs, goal, height, weights and rules |
| plan.hgp | Henpeck HGP1 serialized grammar plan |
| evidence.hge | Henpeck general-synthesis evidence |
| proof.fsp | FSP1 kernel proof of the selected expression against the original goal |
| rules.proofs | length-framed FSP1 proofs of individually admitted proof rules |
| rewritten.sexp, rewrite.fsp | EquinoxNG extraction and actual checked equivalence |
| candidate.sexp | synthesized expression, not a trusted wire claim |
| Selection.json | target SHA-256, requested specification, PGO weights, typed SSA IDs, scheduled cycles, live-ins, allocated registers, exact decoded operands and code |
| Fragment.bin, Fragment.s | native straight-line bytes and assembly, with explicit live-in contract |
| Selector.h, Selector.c | standalone C99 pattern-matcher, encoded fragment, live-in/result register metadata, portable evaluator |
| Manifest.json | hashes of every emitted artifact |

Verification does not trust a checksum alone. It uses Henpeck's own
replay routines, checks the exact proof claim, derives the candidate,
reconstructs the generated code and compares all artifacts. Supply
expected_request if verification must additionally check the intended
query and recorded policy. A bank is an ordered collection of independent
rules; its C99 Bank.c/Bank.h dispatcher selects the first matching pattern
and returns the native fragment, live-in bindings and result-register
contract. Each individual rule has a separately replayable proof directory.
Bank verification reconstructs the dispatcher too.

## Rewriting, scheduling, register allocation and PGO

* Rules have the form ["proof", pattern, replacement] or
  ["pattern", pattern, replacement]. Patterns use ?variable names.
  sfsexp parses the portable rule language; EquinoxNG performs bounded
  matching, e-class merging, rebuild and cost-based extraction.
  Proof rules require a universal Henpeck equality proof before admission.
  Pattern-only rules are untrusted proposals. Even if a pattern merges
  unequal expressions, the extracted expression must acquire a separate
  universal proof against the original goal, otherwise it is discarded.
  The original goal remains Henpeck's synthesis target. A checked
  Equinox extraction breaks equal-cost ties in the grammar frontier.
  The older IRGen peephole and pattern rewrite pipeline remains intact.
* New synthesis scheduling is dependency-aware single-issue list
  scheduling by critical-path height and sampled latency. CSE shares
  identical pure SSA subexpressions. Register allocation validates the
  actual encoded register ranges, excludes zero/reserved/stack/return
  registers and reuses registers after the last read. A fragment cannot
  silently spill into unmodeled memory. In the legacy profile, constants not
  eliminated by synthesis are explicit caller-supplied live-ins. In the
  opt-in native literal profile, exact ArchSem immediate forms and verified
  materialization eliminate literal live-ins; fixed-count shifts and actual
  clobber metadata are available. See [compiler-client literal lowering](IRSynth/README.md#native-literals-and-constant-count-shifts-compiler-clients).
  The generated evaluator and ArchML's decode/execute model are checked
  against independent RISC-V arithmetic and machine-code decoding tests.
* ProfileCollector.observe records externally measured instruction
  executions and aggregate cycles, and merges observations. The profile
  is bound to the exact ArchDB fingerprint. IRSynth computes an additive
  code-size/sampled-cycle objective, using a unit-latency heuristic
  explicitly when there is no measurement. A profile changes which legal
  instruction and expression the synthesis search prefers, and the
  estimated scheduling cycles. Neither sample maxima nor default costs
  are hardware timing proofs. No global optimum is asserted.

For example, examples/measurements.json is **synthetic test data**, not
a hardware benchmark. With that file:

    tools/archbe profile /tmp/rv64im.archdb examples/measurements.json --hot-count 100 -o /tmp/pgo.json
    tools/archbe synthesize /tmp/rv64im.archdb examples/double.json --profile /tmp/pgo.json -o /tmp/hot

The default unit-cost search picks ADD x,x for 2*x. The deliberately
different sample model prefers MUL x,2; both candidates carry a checked
proof for all word inputs. The constant 2 is a declared live-in when
required.

## Extens1bl extension languages

The Python SDK loads the explicitly supplied real Extens1bl shared
library using its versioned C ABI. CCAMR, Lazuli and Xtl share the same
extension query names: archbe.weight, archbe.count, archbe.cycles,
archbe.operation and archbe.instruction. A policy script returns one
positive bounded integer cost. For example:

    tools/archbe synthesize /tmp/rv64im.archdb examples/double.json \
      --extension-language ccamr --extension-library /path/to/libextens1bl.so \
      --extension-script examples/cost.lua -o /tmp/custom

Lazuli and Xtl examples are supplied too. ExtensionPolicy.propose_rules
also lets a script query archbe.target, archbe.width and archbe.goal, and
return a JSON string containing proposed rules. Pass those proposals
into IRSynth's rules argument; they go through precisely the same proof
admission and final equivalence replay. Hooks are trusted scripts, not
an OS sandbox. Their costs are recorded as frozen data (language and
script digest recorded), so verification never executes the script.
A cost or rewrite proposal cannot bypass Henpeck. Host applications
must separately authorize the shared library and scripts.

## Supported scope and limits

Ordinary IRGen covers the existing 18 architecture profiles, including
SPIR-V, SYCL, DXIL, DEX, JVM, CIL, NVPTX and native architectures. Full
SSA-to-native compilation for all of those targets is **not** implied.
The new synthesized native fragment profile admits pure modular register
operations with one output, explicit operands, exact ArchSem effects and
fixed encodings; its opt-in native literal mode also admits exact immediate
operations, constant materialization and bounded constant-count shifts.
It excludes memory, flag writes, traps, variable shifts
with target-dependent masking, register classes with unknown overlap,
calls, control flow, vector operations and unmodeled hardware effects.
The verified grammar has bounded height and candidate budgets, and failure
to prove/tile/schedule/allocate a candidate reports failure rather than
emitting speculative instructions. It is not a general CFG superoptimizer
or complete synthesizer of register allocators from arbitrary ABI axioms.
Profile input is externally collected, not an instrumented whole-program
runtime. Native byte emission is a fragment, not a linker or a callable
function with a fabricated ABI. Legacy scheduling/RA/peephole support is
unchanged. Script providers and the extension SDK do not grant capabilities
to the generated machine program.

Regression scope: the existing 204 IRGen tests were run on both the
pre-move checkout and ArchBE checkout. The result was identical (153
passes, 32 skips, 18 failures and one error), including pre-existing
Oracle socket restrictions and sidecar issues; no new legacy failures.
The new tests exercise the real engines, native round trips, differential
execution, PGO, adversarial proof/manifest mutation, C99 selector banks,
and the actual three Extens1bl languages when configured.

### LLSynth and Henpeck CCLog

LLSynth's `std.ArchIRGen` library exposes the canonical IRGen artifacts
through the ArchBE engine and ArchML public API. CCLog emits a sorted LLSynth frontend
and a typed lowering manifest for the closed-expression typed TAC adapter.
See [integration guide](../../cornerstone/LLSynth/docs/archirgen.md) for
the generator block, CLI, embedding API and assurance boundaries.

## C scalar native profile

The generated `typed-tac` native backend now provides an additive,
C-facing scalar adapter alongside the legacy word-only Typed TAC entry
points. The C99 embedding function is
`archml_typed_tac_backend_compile_c_scalar` in `TypedTACBackend.h`. It
accepts a frontend-constructed, verified `IR_Program` and an
`ArchMLTACEnvironment` of exact external signatures, frame storage and global
declarations. It lowers into the existing generic MachineIR verifier,
legalizer, register allocation and target-specific lowerers, not a second
compiler or external C compiler fallback.

| Feature | C scalar native contract |
| --- | --- |
| Internal integers | Modular bitpatterns of 1–64 bits; result normalization, signed/unsigned comparison, division, remainder, shifts and conversions |
| Scalar ABI | `_Bool`, 8/16/32/64-bit integers, LP64 data pointers; IEEE binary32/binary64 on supporting native providers |
| Address operations | Explicit byte-offset pointer addition and integer/pointer casts; native frame/global declarations |
| Memory | Width-aware loads/stores of 8/16/32/64-bit integers, byte booleans, pointers and supported floats |
| Control flow | Blocks, conditionals, loops and simultaneous value-phi transfers |
| Effects | Single domain-zero effect chain; entry start, exactly one effect phi per non-entry block, exact predecessor and final token validation |
| Calls | Fixed-arity direct calls with exact frontend-supplied result and parameter types, including recursion; undeclared callees and inconsistent signatures rejected |

Narrow values are canonical low-bit patterns in MachineIR, converted to
signed values only for signed operations; entry parameters and call results
are normalized, and RV64 LP64's special sign extension for 32-bit outgoing
integers is applied. Explicit conversions and binary operations are appended to
the Typed TAC operation/type enums, preserving old serialized values. Memory
and calls remain ordered by the native backend; dropping effect tokens is
allowed only after a separate chain/phi verifier checks the whole function.
`ir_verify` and the existing native verifier still enforce their structural
and SSA/dominance contracts. The original word-only adapter remains
source- and behavior-compatible.

Generate once for each reviewed native target, for example:

```sh
archstone/ArchML/tools/archmlc archstone/ArchML/stdspec/amd64/root.arch -o /tmp/amd64.archdb
archstone/ArchBE/tools/archbe generate typed-tac /tmp/amd64.archdb --profile native -o /tmp/cephyr-backend
cmake -S /tmp/cephyr-backend -B /tmp/cephyr-backend/build
cmake --build /tmp/cephyr-backend/build
cc -std=c99 -I/tmp/cephyr-backend archstone/ArchBE/examples/c_scalar_native.c \
  /tmp/cephyr-backend/build/libarchml_typed_tac_backend.a \
  /tmp/cephyr-backend/build/libarchml_typed_tac_ir.a \
  /tmp/cephyr-backend/build/libarchml_backend.a -o /tmp/c-scalar-demo
/tmp/c-scalar-demo > /tmp/compile_store_call.s
```

The example emits a genuine function calling a declared `increment(int32_t)`
and writing its converted result through a pointer. The generated library can
be installed and consumed via `find_package(ArchMLBackend CONFIG REQUIRED)`
and `ArchML::TypedTACBackend`.

### Base RV64 native arithmetic

Both RV64I and RV64IM native providers now lower every existing integer
MachineIR opcode. RV64I uses base-I shift-and-add and a bounded 64-round
restoring divider (including total zero-divisor semantics and signed quotient
and remainder signs). Signed checked multiplication verifies the quotient of
the wrapped product, with zero and minus-one cases; checked division guards
zero and `INT64_MIN/-1`. The emitted sequences contain no M instructions, use
no external arithmetic helpers, and work in GAS, physical inspection and raw
code sinks. Live operands remain safe in native allocator homes.

### C scalar boundaries

This admits only scalar LP64 data and reviewed ABIs on AMD64 SysV, AArch64
AAPCS64, RV64I and RV64IM. Both RV64I and RV64IM transport and compare IEEE floating scalars with base-I
instructions. Arithmetic and floating format/integer conversions in the C scalar
profile require exact declarations of the corresponding standard runtime helpers
(`__adddf3`, `__floatdidf`, `__extendsfdf2`, etc.); the linker must resolve them
against a soft LP64 runtime supplied by the compiler client. No runtime is
implicitly linked. The helper is trusted to implement the declared scalar
operation; the profile does not model FP environment effects. Native MachineIR
also supplies the same base-I variadic prologue on both RV64 profiles. Aggregate
ABI classification, C varargs, function pointers and atomics are not added
to this Typed TAC adapter (some are available directly in MachineIR).
Invalid C shift counts, division by zero and signed division overflow are
outside the C scalar contract; the frontend must enforce its language
semantics before lowering. Modular arithmetic is not proof of absence of C
signed overflow. The caller must provide valid, aligned pointers and typed
external function and storage definitions. An ArchML profile still needs a
reviewed native instruction selection and ABI provider before it can lower
arbitrary SSA; existing TargetIR coverage for other architectures is unchanged.

Regression tests (`tests/test_c_scalar_native.py`) generate native provider
SDKs as strict C99, reject bad call/effect/type inputs, execute an independent
AMD64 C harness, and optionally assemble/link/run freestanding AArch64 and
RV64I/RV64IM tests through QEMU. `ArchML/tests/test_native_rv64i.py` independently
checks total/checked arithmetic, raw-code equality of behavior, and traps under
an emulator with M disabled.

The [Cephyr backend integration guide](CEPHYR-BACKEND.md) describes the direct
ArchBE → ArchASM → ArchLLD path, generated SDK assembly, and cross-target
execution fixture.
